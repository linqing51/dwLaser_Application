# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
"""ISO-TP 子集（§6）：SF / FF / CF / FC，单条消息 ≤ 4095 B。

设计成"状态机 + 纯函数式喂帧"，便于在没有真实总线的情况下逐帧测试：
  Tx:  start(msg) -> 现在要发的载荷列表；feed_fc(payload) -> 下一批；超时 -> abort
  Rx:  feed(payload) -> (完整消息 or None, 需要回的 FC payload or None)
"""
from __future__ import annotations

from dataclasses import dataclass, field

# PCI 高 4 位
PCI_SF, PCI_FF, PCI_CF, PCI_FC = 0x0, 0x1, 0x2, 0x3

# 流控标志
FC_CTS, FC_WAIT, FC_OVFLW = 0, 1, 2


class TpError(Exception):
    pass


@dataclass
class TpParams:
    bs: int = 8              # 每次流控允许的 CF 数
    stmin_ms: int = 0
    n_bs_s: float = 0.100    # 等 FC 超时
    n_cr_s: float = 0.100    # 等 CF 超时
    max_len: int = 4095


class TpTx:
    """发送侧。同一时刻只允许一条消息（SVC 串行，足够）。"""

    def __init__(self, params: TpParams | None = None) -> None:
        self.p = params or TpParams()
        self.msg = b""
        self.off = 0
        self.sn = 1
        self.state = "IDLE"       # IDLE / SENDING / WAIT_FC / DONE
        self.bs_left = 0
        self.t_last = 0.0

    def busy(self) -> bool:
        return self.state in ("SENDING", "WAIT_FC")

    def start(self, msg: bytes, t: float = 0.0) -> list[bytes]:
        if len(msg) > self.p.max_len:
            raise TpError(f"消息过长 {len(msg)} > {self.p.max_len}")
        self.msg, self.off, self.sn = msg, 0, 1
        self.t_last = t
        if len(msg) <= 7:
            self.state = "DONE"
            return [bytes([(PCI_SF << 4) | len(msg)]) + msg]
        self.state = "SENDING"
        head = bytes([(PCI_FF << 4) | ((len(msg) >> 8) & 0x0F), len(msg) & 0xFF]) + msg[:6]
        self.off = 6
        self.bs_left = self.p.bs
        self.state = "WAIT_FC"
        return [head]

    def feed_fc(self, payload: bytes, t: float = 0.0) -> list[bytes]:
        if self.state != "WAIT_FC":
            return []
        if len(payload) < 3 or (payload[0] >> 4) != PCI_FC:
            return []
        flag = payload[0] & 0x0F
        if flag == FC_OVFLW:
            self.state = "IDLE"
            raise TpError("对端缓冲溢出")
        if flag == FC_WAIT:
            self.t_last = t
            return []
        self.p.stmin_ms = payload[2] & 0x7F
        self.bs_left = payload[1] if payload[1] else 0xFF
        self.state = "SENDING"
        self.t_last = t
        return self._burst()

    def _burst(self) -> list[bytes]:
        out: list[bytes] = []
        while self.off < len(self.msg):
            if self.bs_left == 0:
                self.state = "WAIT_FC"
                return out
            chunk = self.msg[self.off:self.off + 7]
            out.append(bytes([(PCI_CF << 4) | (self.sn & 0x0F)]) + chunk)
            self.off += len(chunk)
            self.sn = (self.sn + 1) & 0x0F
            self.bs_left -= 1
            if self.bs_left == 0 and self.off < len(self.msg):
                self.state = "WAIT_FC"
                return out
        self.state = "DONE"
        return out

    def timeout(self, t: float) -> bool:
        """返回 True 表示确实超时中止。"""
        if self.state == "WAIT_FC" and t - self.t_last > self.p.n_bs_s:
            self.state = "IDLE"
            return True
        if self.state == "SENDING" and t - self.t_last > self.p.n_cr_s:
            self.state = "IDLE"
            return True
        return False


class TpRx:
    """接收侧，按"每个对端一个实例"使用。"""

    def __init__(self, params: TpParams | None = None) -> None:
        self.p = params or TpParams()
        self.buf = bytearray()
        self.total = 0
        self.sn = 1
        self.state = "IDLE"
        self.t_last = 0.0
        self.rx_count = 0         # 本 BS 窗口已收 CF 数

    def feed(self, payload: bytes, t: float = 0.0) -> tuple[bytes | None, bytes | None]:
        if not payload:
            return None, None
        pci = payload[0] >> 4
        if pci == PCI_SF:
            n = payload[0] & 0x0F
            if n == 0 or n > 7:
                raise TpError(f"SF 长度非法: {n}")
            self.state = "IDLE"
            return payload[1:1 + n], None
        if pci == PCI_FF:
            if len(payload) < 2:
                raise TpError("FF 过短")
            total = ((payload[0] & 0x0F) << 8) | payload[1]
            if total <= 7 or total > self.p.max_len:
                raise TpError(f"FF 长度非法: {total}")
            self.total = total
            self.buf = bytearray(payload[2:])
            self.sn = 1
            self.rx_count = 0
            self.state = "RX"
            self.t_last = t
            fc = bytes([(PCI_FC << 4) | FC_CTS, self.p.bs, self.p.stmin_ms])
            return None, fc
        if pci == PCI_CF:
            if self.state != "RX":
                return None, None
            if (payload[0] & 0x0F) != (self.sn & 0x0F):
                self.state = "IDLE"
                raise TpError(f"CF 序号错: 期望 {self.sn} 收到 {payload[0] & 0x0F}")
            self.buf += payload[1:]
            self.sn = (self.sn + 1) & 0x0F
            self.t_last = t
            self.rx_count += 1
            if len(self.buf) >= self.total:
                msg = bytes(self.buf[:self.total])
                self.state = "IDLE"
                return msg, None
            fc = None
            if self.p.bs and self.rx_count >= self.p.bs:
                self.rx_count = 0
                fc = bytes([(PCI_FC << 4) | FC_CTS, self.p.bs, self.p.stmin_ms])
            return None, fc
        if pci == PCI_FC:
            return None, None
        raise TpError(f"未知 PCI: 0x{pci:X}")

    def timeout(self, t: float) -> bool:
        if self.state == "RX" and t - self.t_last > self.p.n_cr_s:
            self.state = "IDLE"
            self.buf.clear()
            return True
        return False


def bits_on_wire(dlc: int) -> int:
    """一个扩展帧在 500 k 上的近似位数（含帧间隔与位填充余量）。"""
    return 67 + 8 * dlc + 3
