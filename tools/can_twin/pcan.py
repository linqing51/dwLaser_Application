# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
"""PCAN-USB 后端：ctypes 直调 PEAK 官方 PCANBasic.dll（零第三方依赖）。

为什么不用 python-can：本机只装了 PEAK 官方驱动，没有 python-can/cantools；
PCANBasic.dll 在 System32(x64)/SysWOW64(x86) 下即可直接 ctypes 调用，
少一层依赖，也少一层"通道号/波特率映射"的隐藏语义。

踩过的坑（都实测确认过，别再猜）：
  * CAN_GetValue 的参数号（本机 PCANBasic 4.9.0.942 实测有效）：
    CHANNEL_CONDITION=0x0D、HARDWARE_NAME=0x0E、API_VERSION=0x05、CHANNEL_VERSION=0x06、
    LISTEN_ONLY=0x08、BITRATE_INFO=0x18(返回 BTR0BTR1，500k=0x1C)、BUSSPEED_NOMINAL=0x1A(bps)。
    0x0F 是 RECEIVE_STATUS、0x11 是 TRACE_LOCATION(会返回一个路径字符串)、0x03 是 RECEIVE_EVENT。
  * 字符串类参数缓冲区给小了（1..8 B）会返回 PCAN_ERROR_ILLPARAMVAL(0x8000)，给 64 B 才对；
    数值类返回小端字节，按文本解码只会得到乱码。
  * 通道未初始化时对 USB 通道调 GetValue 返回 PCAN_ERROR_INITIALIZE(0x4000000)，
    这表示"还没打开"，不是"设备不存在"。CONDITION 的 bit1 表示"已被应用占用"。
  * CAN_Read 在队列空时返回 PCAN_ERROR_QRCVEMPTY(0x20)，不是错误。
  * 500 kbps 用 PCAN_BAUD_500K=0x001C；PCAN-USB 单通道句柄 PCAN_USBBUS1=0x51。
  * 扩展帧必须置 PCAN_MESSAGE_EXTENDED(0x02)；本协议一律 29 位扩展帧。
"""
from __future__ import annotations

import ctypes
import time
from ctypes import wintypes
from dataclasses import dataclass

PCAN_NONEBUS = 0x00
PCAN_USBBUS1 = 0x51

PCAN_BAUD_500K = 0x001C

PCAN_MESSAGE_STANDARD = 0x00
PCAN_MESSAGE_RTR = 0x01
PCAN_MESSAGE_EXTENDED = 0x02
PCAN_MESSAGE_ERRFRAME = 0x40
PCAN_MESSAGE_STATUS = 0x80

PCAN_CHANNEL_CONDITION = 0x0D
PCAN_HARDWARE_NAME = 0x0E
PCAN_API_VERSION = 0x05
PCAN_CHANNEL_VERSION = 0x06
PCAN_LISTEN_ONLY = 0x08
PCAN_BITRATE_INFO = 0x18          # 返回 BTR0BTR1(500k = 0x001C)
PCAN_BUSSPEED_NOMINAL = 0x1A      # 返回实际标称位速(bps)

# CONDITION 位域
CONDITION_TEXT = "available={avail} occupied={occupied} pcan_custom={pcan}"

PCAN_ERROR_OK = 0x00000
PCAN_ERROR_QRCVEMPTY = 0x00020
PCAN_ERROR_INITIALIZE = 0x4000000
PCAN_ERROR_ILLPARAMVAL = 0x80000
PCAN_ERROR_ILLHW = 0x1400
PCAN_ERROR_ILLOPERATION = 0x20000
PCAN_ERROR_BUSOFF = 0x00001
PCAN_ERROR_BUSHEAVY = 0x00008
PCAN_ERROR_BUSLIGHT = 0x00004

ERROR_NAME = {
    PCAN_ERROR_OK: "OK",
    PCAN_ERROR_QRCVEMPTY: "QRCVEMPTY(队列空)",
    PCAN_ERROR_INITIALIZE: "INITIALIZE(通道未打开)",
    PCAN_ERROR_ILLPARAMVAL: "ILLPARAMVAL(参数值非法)",
    PCAN_ERROR_ILLHW: "ILLHW(硬件句柄非法/被占用)",
    PCAN_ERROR_ILLOPERATION: "ILLOPERATION(操作不允许)",
    PCAN_ERROR_BUSOFF: "BUSOFF",
    PCAN_ERROR_BUSHEAVY: "BUSHEAVY",
    PCAN_ERROR_BUSLIGHT: "BUSLIGHT",
}


def err_name(code: int) -> str:
    return ERROR_NAME.get(code, f"0x{code:08X}")


class TPCANMsg(ctypes.Structure):
    _fields_ = [
        ("ID", wintypes.DWORD),
        ("MSGTYPE", ctypes.c_ubyte),
        ("LEN", ctypes.c_ubyte),
        ("DATA", ctypes.c_ubyte * 8),
    ]


class TPCANTimestamp(ctypes.Structure):
    _fields_ = [
        ("millis", wintypes.DWORD),
        ("millis_overflow", ctypes.c_ushort),
        ("micros", ctypes.c_ushort),
    ]


class PcanError(RuntimeError):
    def __init__(self, what: str, code: int) -> None:
        super().__init__(f"{what} 失败: {err_name(code)}")
        self.code = code


@dataclass
class PcanFrame:
    raw_id: int
    data: bytes
    t: float               # 相对打开时刻的秒
    extended: bool
    ms: int = 0            # 设备时间戳 ms


def _load_dll() -> ctypes.WinDLL:
    last: Exception | None = None
    for name in ("PCANBasic.dll", r"C:\Windows\System32\PCANBasic.dll"):
        try:
            return ctypes.WinDLL(name)
        except OSError as exc:      # pragma: no cover - 取决于本机安装
            last = exc
    raise PcanError("加载 PCANBasic.dll", 0) from last


class PcanChannel:
    """单通道 PCAN-USB。用法：with PcanChannel() as ch: ch.send(...); ch.recv()"""

    def __init__(self, channel: int = PCAN_USBBUS1, baud: int = PCAN_BAUD_500K,
                 listen_only: bool = False) -> None:
        self.channel = channel
        self.baud = baud
        self.listen_only = listen_only
        self._dll: ctypes.WinDLL | None = None
        self._t0 = 0.0
        self._open = False
        self._bind()

    # ---- 生命周期 ----
    def _bind(self) -> None:
        dll = _load_dll()
        dll.CAN_Initialize.argtypes = [wintypes.WORD, wintypes.WORD, ctypes.c_ubyte,
                                       wintypes.DWORD, wintypes.WORD]
        dll.CAN_Initialize.restype = wintypes.DWORD
        dll.CAN_Uninitialize.argtypes = [wintypes.WORD]
        dll.CAN_Uninitialize.restype = wintypes.DWORD
        dll.CAN_Reset.argtypes = [wintypes.WORD]
        dll.CAN_Reset.restype = wintypes.DWORD
        dll.CAN_GetStatus.argtypes = [wintypes.WORD]
        dll.CAN_GetStatus.restype = wintypes.DWORD
        dll.CAN_Read.argtypes = [wintypes.WORD, ctypes.POINTER(TPCANMsg),
                                 ctypes.POINTER(TPCANTimestamp)]
        dll.CAN_Read.restype = wintypes.DWORD
        dll.CAN_Write.argtypes = [wintypes.WORD, ctypes.POINTER(TPCANMsg)]
        dll.CAN_Write.restype = wintypes.DWORD
        dll.CAN_GetValue.argtypes = [wintypes.WORD, ctypes.c_ubyte, ctypes.c_void_p,
                                     wintypes.DWORD]
        dll.CAN_GetValue.restype = wintypes.DWORD
        dll.CAN_SetValue.argtypes = [wintypes.WORD, ctypes.c_ubyte, ctypes.c_void_p,
                                     wintypes.DWORD]
        dll.CAN_SetValue.restype = wintypes.DWORD
        self._dll = dll

    @property
    def dll(self) -> ctypes.WinDLL:
        assert self._dll is not None
        return self._dll

    def open(self) -> None:
        if self._open:
            return
        code = self.dll.CAN_Initialize(self.channel, self.baud, 0, 0, 0)
        if code != PCAN_ERROR_OK:
            raise PcanError("CAN_Initialize(500k)", code)
        self._open = True
        self._t0 = time.monotonic()
        if self.listen_only:
            val = ctypes.c_ubyte(1)
            code = self.dll.CAN_SetValue(self.channel, PCAN_LISTEN_ONLY,
                                         ctypes.byref(val), 1)
            if code != PCAN_ERROR_OK:
                self.close()
                raise PcanError("CAN_SetValue(LISTEN_ONLY)", code)

    def close(self) -> None:
        if self._open and self._dll is not None:
            self.dll.CAN_Uninitialize(self.channel)
        self._open = False

    def __enter__(self) -> "PcanChannel":
        self.open()
        return self

    def __exit__(self, *exc: object) -> None:
        self.close()

    # ---- 信息 ----
    def get_value(self, param: int, kind: str = "u32"):
        """kind: "u8" | "u32" | "str"。

        实测要点（2026-12-25 本机 PCANBasic 4.9.0.942）：
          * 字符串类参数必须给足够长的缓冲，给 1..8 B 会返回 ILLPARAMVAL(0x8000)；
          * 数值类返回小端 DWORD/BYTE，按文本解码只会得到乱码；
          * BITRATE_INFO 是 0x18(返回 BTR0BTR1，500k = 0x1C)，0x11 是 TRACE_LOCATION(会返回一个路径)。
        """
        size = {"u8": 1, "u32": 4, "str": 64}[kind]
        buf = ctypes.create_string_buffer(size)
        code = self.dll.CAN_GetValue(self.channel, param, buf, size)
        if code != PCAN_ERROR_OK:
            raise PcanError(f"CAN_GetValue(0x{param:02X})", code)
        raw = buf.raw[:size]
        if kind == "str":
            return raw.split(b"\x00", 1)[0].decode("ascii", "replace")
        if kind == "u8":
            return raw[0]
        return int.from_bytes(raw, "little")

    def info(self) -> dict:
        """返回通道/硬件/版本/波特率信息；未打开时抛 PcanError(INITIALIZE)。"""
        out: dict = {"channel": f"0x{self.channel:02X}"}
        for key, param, kind in (
            ("condition", PCAN_CHANNEL_CONDITION, "u8"),
            ("hardware", PCAN_HARDWARE_NAME, "str"),
            ("api_version", PCAN_API_VERSION, "str"),
            ("bitrate_btr", PCAN_BITRATE_INFO, "u32"),
            ("bus_speed_bps", PCAN_BUSSPEED_NOMINAL, "u32"),
        ):
            try:
                out[key] = self.get_value(param, kind)
            except PcanError:
                out[key] = None
        cond = out.get("condition")
        if isinstance(cond, int):
            out["condition_text"] = CONDITION_TEXT.format(
                avail=int(cond & 0x01), occupied=int((cond >> 1) & 0x01),
                pcan=int((cond >> 2) & 0x01))
        return out

    def status(self) -> int:
        return self.dll.CAN_GetStatus(self.channel)

    # ---- 收发 ----
    def send(self, raw_id: int, data: bytes, extended: bool = True) -> None:
        if len(data) > 8:
            raise ValueError(f"DLC 超 8: {len(data)}")
        msg = TPCANMsg()
        msg.ID = raw_id & 0x1FFFFFFF
        msg.MSGTYPE = PCAN_MESSAGE_EXTENDED if extended else PCAN_MESSAGE_STANDARD
        msg.LEN = len(data)
        for i, b in enumerate(data):
            msg.DATA[i] = b
        code = self.dll.CAN_Write(self.channel, ctypes.byref(msg))
        if code != PCAN_ERROR_OK:
            raise PcanError("CAN_Write", code)

    def recv(self, timeout: float = 0.0) -> PcanFrame | None:
        """收一帧；timeout 秒内没有则返回 None。错误帧/状态帧也返回（extended=False 标记）。"""
        deadline = time.monotonic() + max(0.0, timeout)
        msg = TPCANMsg()
        ts = TPCANTimestamp()
        while True:
            code = self.dll.CAN_Read(self.channel, ctypes.byref(msg), ctypes.byref(ts))
            if code == PCAN_ERROR_OK:
                n = min(msg.LEN, 8)
                return PcanFrame(
                    raw_id=int(msg.ID),
                    data=bytes(msg.DATA[:n]),
                    t=time.monotonic() - self._t0,
                    extended=(msg.MSGTYPE & PCAN_MESSAGE_EXTENDED) != 0,
                    ms=int(ts.millis) + (int(ts.millis_overflow) << 32),
                )
            if code != PCAN_ERROR_QRCVEMPTY:
                raise PcanError("CAN_Read", code)
            if time.monotonic() >= deadline:
                return None
            time.sleep(0.001)
