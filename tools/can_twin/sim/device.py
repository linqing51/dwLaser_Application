# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
"""外设仿真节点：一台真实外设的协议行为（枚举应答 / 描述符 / 周期数据 / 内环 / 状态机）。

刻意保留的"真实性"：
- 未配置时以 0xFE 启动，只响应广播枚举，按 `slot = CRC8(UID)&0x07` 延时 `slot×2 ms` 应答；
- 所有多字节交互都走 ISO-TP（含流控），单帧/多帧路径都被实际走到；
- 周期数据带 alive+CRC8，按 `(node-1)×1.2 ms` 相位错开发；
- 位置环/温控环**在本节点内部闭环**（主机只发目标），对应 §7.3.1 第②条。
"""
from __future__ import annotations

import math
from dataclasses import dataclass, field

from ..canproto import id as cid_mod
from ..canproto import svc as S
from ..canproto import tlv
from ..canproto.crc import crc8
from ..canproto.frame import SafeState
from ..canproto.isotp import PCI_FC, TpRx, TpParams, TpTx
from ..canproto.profiles import PROFILES, Profile
from .bus import Node

DESC_CMD_REPORT_UID = 0x01
SLOT_MS = 2.0
SLOT_OFFSET_MS = 1.2

STATE_INIT, STATE_CONFIG, STATE_READY, STATE_ACTIVE, STATE_FAULT, STATE_UPDATE = (
    "INIT", "CONFIG", "READY", "ACTIVE", "FAULT", "UPDATE")
STATE_CODE = {STATE_INIT: 0, STATE_CONFIG: 1, STATE_READY: 2, STATE_ACTIVE: 3,
              STATE_FAULT: 4, STATE_UPDATE: 5}

# P0 运行参数对象（落在 §7.1 的 0x2000–0x2FFF 运行参数区，定义在 canproto.svc）
OD_TARGET_POS = S.OD_TARGET_POS
OD_TARGET_TEMP = S.OD_TARGET_TEMP
OD_REQ_POWER = S.OD_REQ_POWER


@dataclass
class DeviceSpec:
    uid: bytes
    class_code: int
    model: str = "P0-SIM"
    display_name: str = "仿真外设"
    vendor: int = 0x4457          # 'DW'
    hw_rev: int = 0x0100
    fw_rev: bytes = b"\x01\x02\x03\x00"
    profile_ver: int = 0x0100     # 主.次
    cal_ver: int = 0x07
    power_src: int = tlv.PWR_SRC_BUS
    steady_ma: int | None = None
    peak_ma: int | None = None
    peak_ms: int | None = None

    def profile(self) -> Profile:
        return PROFILES[self.class_code]


class Device(Node):
    def __init__(self, name: str, spec: DeviceSpec) -> None:
        super().__init__(name)
        self.name = name
        self.spec = spec
        self.prof = spec.profile()
        self.node = cid_mod.NODE_UNCONFIG
        self.state = STATE_INIT
        self.error = 0
        self.online = True
        self.safe = SafeState()
        self.tp_rx: dict[int, TpRx] = {}
        self.tp_tx = TpTx()
        self.tx_peer = 0
        self.desc = self._build_desc()
        # 内环状态
        self.temp_mc = 37_000          # 0.001 ℃
        self.target_temp_mc = 37_000
        self.pos_um = 0
        self.target_pos_um = 0
        self.speed_um_s = 0
        self.key_bits = 0
        self.req_power = 0
        self.last_sync = -1.0
        self.sync_count = 0
        self.tx_frames = 0
        self.hb_started = False

    # ---------- 描述符 ----------
    def _build_desc(self) -> bytes:
        s = self.spec
        p = self.prof
        return tlv.encode([
            (tlv.TAG_VENDOR, s.vendor.to_bytes(2, "little")),
            (tlv.TAG_MODEL, s.model.encode()),
            (tlv.TAG_DISPLAY_NAME, s.display_name.encode()),
            (tlv.TAG_HW_FW, s.hw_rev.to_bytes(2, "little") + s.fw_rev),
            (tlv.TAG_CLASS_PROFILE, s.class_code.to_bytes(2, "little") + s.profile_ver.to_bytes(2, "little")),
            (tlv.TAG_CAPABILITY, p.capability.to_bytes(4, "little")),
            (tlv.TAG_PDATA_LAYOUT, bytes([p.pdata_len, 1 if p.safe else 0])),
            (tlv.TAG_SAMPLE_RATE, p.period_ms.to_bytes(2, "little")),
            (tlv.TAG_SAFETY_DECL, bytes([1 if p.safe else 0])),
            (tlv.TAG_REQUIRED_SVC, bytes([S.SVC_READ, S.SVC_WRITE, S.SVC_GET_STATUS])),
            (tlv.TAG_POWER_PROFILE, tlv.power_profile(
                s.steady_ma if s.steady_ma is not None else p.steady_ma,
                s.peak_ma if s.peak_ma is not None else p.peak_ma,
                s.peak_ms if s.peak_ms is not None else p.peak_ms,
                30, s.power_src)),
            (tlv.TAG_CALIB_INFO, bytes([s.cal_ver, 1])),
        ])

    # ---------- 工具 ----------
    def _tx(self, type_: int, dst: int, payload: bytes, pri: int | None = None, sub: int = 0) -> None:
        if not self.online:
            return
        self.tx_frames += 1
        self.send_raw(cid_mod.make(type_, dst, self.node, sub, pri), payload)

    def _tp_start(self, peer: int, msg: bytes, type_: int = cid_mod.TYPE_SVC) -> None:
        self.tx_peer = peer
        for p in self.tp_tx.start(msg, self.bus.now):
            self._tx(type_, peer, p)

    def _reply(self, peer: int, payload: bytes) -> None:
        """服务应答统一走 ISO-TP：短应答是 SF，长应答是 FF+CF，绝不发裸载荷。"""
        self._tp_start(peer, payload, cid_mod.TYPE_SVC)

    # ---------- 定时 ----------
    def start(self) -> None:
        self.bus.at(self.bus.now + self.prof.period_s, self._tick_periodic)
        self.bus.at(self.bus.now + 0.001, self._tick_inner_loop)

    def _start_heartbeat(self) -> None:
        """心跳在**使能时**起跳，按节点错开 13 ms：避免 100 ms 整点与周期帧/SYNC 叠成 7 帧排队。"""
        if self.hb_started:
            return
        self.hb_started = True
        self.bus.at(self.bus.now + 0.100 + max(0, self.node - 1) * 0.013, self._tick_heartbeat)

    def _tick_heartbeat(self) -> None:
        # T4 定稿（§8.2）：4 B = DevState(u8) + ErrLo(u8) + ErrHi(u8) + alive(u8)；
        # err = u16 小端；alive 复用 SAFE 同一低 4 位计数器；心跳不带 CRC8。
        if self.online:
            self._tx(cid_mod.TYPE_NMT, cid_mod.NODE_BROADCAST,
                     bytes([STATE_CODE[self.state], self.error & 0xFF, (self.error >> 8) & 0xFF,
                            self.safe.alive]))
        self.bus.at(self.bus.now + 0.100, self._tick_heartbeat)

    def _tick_inner_loop(self) -> None:
        """本地闭环：温控一阶惯性、抽拉恒速趋近目标。主机不参与。"""
        dt = 0.001
        if self.prof.class_code == 0x0101:
            k = 1 - math.exp(-dt / 0.35)
            self.temp_mc += int((self.target_temp_mc - self.temp_mc) * k)
        elif self.prof.class_code == 0x0201:
            err = self.target_pos_um - self.pos_um
            v = max(-8000, min(8000, err * 40))     # µm/s
            self.speed_um_s = v
            self.pos_um += int(v * dt)
        self.bus.at(self.bus.now + 0.001, self._tick_inner_loop)

    def _tick_periodic(self) -> None:
        if self.online and self.state in (STATE_READY, STATE_ACTIVE):
            # 相位：SYNC 后 0.6 ms 起每台错开 1.2 ms（SYNC 本身占 0.27 ms，留 0.6 ms 起步间隙）
            slot = (0.6 + max(0, self.node - 1) * SLOT_OFFSET_MS) / 1000.0
            self.bus.at(self.bus.now + slot, self._emit_periodic)
        self.bus.at(self.bus.now + self.prof.period_s, self._tick_periodic)

    def _emit_periodic(self) -> None:
        if not self.online or self.state not in (STATE_READY, STATE_ACTIVE):
            return
        cls = self.prof.class_code
        if cls == 0x0101:
            body = (int(self.temp_mc).to_bytes(4, "little", signed=True)
                    + bytes([self._quality(), 1]))
            self._tx(cid_mod.TYPE_SAFE, cid_mod.NODE_BROADCAST, self.safe.wrap(body))
        elif cls == 0x0201:
            # SAFE 体上限 6 B（8 − alive 1 − CRC8 1），故只报 位置 + 速度；诊断位走心跳 err
            body = (int(self.pos_um).to_bytes(4, "little", signed=True)
                    + int(max(-32768, min(32767, self.speed_um_s)))
                    .to_bytes(2, "little", signed=True))
            self._tx(cid_mod.TYPE_SAFE, cid_mod.NODE_BROADCAST, self.safe.wrap(body))
        else:  # 聚焦头：事件 + 100 Hz 保底
            body = bytes([self.key_bits, self.req_power, 1])
            self._tx(cid_mod.TYPE_SAFE, cid_mod.NODE_BROADCAST, self.safe.wrap(body))

    def _quality(self) -> int:
        return 0 if self.state in (STATE_READY, STATE_ACTIVE) else 2

    # ---------- 收帧 ----------
    def on_frame(self, f) -> None:
        if not self.online:
            return
        cid, p = f.cid, f.data
        if cid.dst not in (self.node, cid_mod.NODE_BROADCAST):
            # 未配置设备只认广播
            return
        if cid.type == cid_mod.TYPE_SYNC:
            self.last_sync = self.bus.now
            self.sync_count += 1
            return
        if cid.type == cid_mod.TYPE_DESC and self.node == cid_mod.NODE_UNCONFIG:
            if p and p[0] == DESC_CMD_REPORT_UID:
                slot = crc8(self.spec.uid) & 0x07
                delay = slot * SLOT_MS / 1000.0
                self.bus.at(self.bus.now + max(delay, 0.0005), self._report_uid)
            return
        if cid.type == cid_mod.TYPE_SVC:
            self._on_svc(cid, p)

    def _report_uid(self) -> None:
        """枚举应答必须**单帧**（ISO-TP SF）：未配置设备全在 0xFE，
        多帧会被流控/序号互相污染，故应用载荷压到 7 B 且不分段。

        T2 定稿（§7.6）：SF PCI(1 B) + 7 B = UID32(4, 小端) + ClassCode(2, 小端) + ProfileMajor(1)；
        不带候选节点号（应答时隙由主机 CRC8 派生，设备不参与选号）。"""
        if self.node != cid_mod.NODE_UNCONFIG or not self.online:
            return
        payload = (self.spec.uid[4:8]                       # UID 低 32 位
                   + self.spec.class_code.to_bytes(2, "little")
                   + bytes([self.spec.profile_ver >> 8]))   # Profile 主版本
        self._tx(cid_mod.TYPE_DESC, cid_mod.NODE_BROADCAST, bytes([len(payload)]) + payload)

    def _on_svc(self, cid, payload: bytes) -> None:
        pci = payload[0] >> 4
        if pci == PCI_FC:
            for i, nxt in enumerate(self.tp_tx.feed_fc(payload, self.bus.now)):
                self._tx(cid_mod.TYPE_SVC, self.tx_peer, nxt)
            return
        rx = self.tp_rx.setdefault(cid.src, TpRx())
        msg, fc = rx.feed(payload, self.bus.now)
        if fc:
            self._tx(cid_mod.TYPE_SVC, cid.src, fc)
        if msg is None:
            return
        # 节点号分配是广播写（DST=0xFE），必须按 UID 过滤：非目标设备静默退出，不得回 NRC。
        # 主机此时只知 UID 低 32 位（单帧应答），故按**低 32 位后缀**匹配；完整 8 B UID 在描述符 0x0001 复核。
        try:
            cur, index, sub, data = S.parse_req(msg)
            if (cur in (S.SVC_WRITE, S.SVC_WRITE_VERIFY) and index == S.OD_NODE_ID
                    and len(data) >= 2 and data[1:] != self.spec.uid[-(len(data) - 1):]):
                return
            resp = self._handle(cur, index, sub, data)
        except S.SvcError as e:
            resp = S.neg_resp(msg[0], e.nrc)
        if resp is not None:
            self._reply(cid.src, resp)

    def _handle(self, cur: int, index: int, sub: int, data: bytes) -> bytes:
        if cur == S.SVC_READ:
            return S.pos_resp(cur, self._read(index, sub))
        if cur == S.SVC_READ_DESC:
            if len(data) < 4:
                raise S.SvcError(S.NRC_LENGTH)
            # T3 定稿：offset/len 均 u16 小端（与 §7.4 一致）
            off = data[0] | (data[1] << 8)
            ln = data[2] | (data[3] << 8)
            chunk = self.desc[off:off + ln]
            if not chunk and off < len(self.desc):
                raise S.SvcError(S.NRC_RANGE)
            return S.pos_resp(cur, len(self.desc).to_bytes(2, "little") + chunk)
        if cur in (S.SVC_WRITE, S.SVC_WRITE_VERIFY):
            self._write(index, sub, data)
            return S.pos_resp(cur, data if cur == S.SVC_WRITE_VERIFY else b"")
        if cur == S.SVC_GET_STATUS:
            return S.pos_resp(cur, bytes([STATE_CODE[self.state], self.error & 0xFF,
                                          (self.error >> 8) & 0xFF, self.safe.dropped & 0xFF]))
        if cur == S.SVC_ACK_EVENT:
            self.error = 0
            if self.state == STATE_FAULT:
                self.state = STATE_CONFIG
            return S.pos_resp(cur)
        if cur == S.SVC_ENTER_BOOT:
            if self.state == STATE_READY:
                self.state = STATE_UPDATE
                return S.pos_resp(cur)
            raise S.SvcError(S.NRC_STATE)
        if cur == S.SVC_SET_RATE:
            return S.pos_resp(cur)
        raise S.SvcError(S.NRC_UNSUPPORTED)

    def _read(self, index: int, sub: int) -> bytes:
        s = self.spec
        if index == S.OD_UID:
            return s.uid
        if index == S.OD_VENDOR:
            return s.vendor.to_bytes(2, "little")
        if index == S.OD_MODEL:
            return s.model.encode().ljust(16, b"\x00")
        if index == S.OD_HWREV:
            return s.hw_rev.to_bytes(2, "little")
        if index == S.OD_FWREV:
            return s.fw_rev
        if index == S.OD_CLASS:
            return s.class_code.to_bytes(2, "little")
        if index == S.OD_PROFILE_VER:
            return s.profile_ver.to_bytes(2, "little")
        if index == S.OD_CAPABILITY:
            return self.prof.capability.to_bytes(4, "little")
        if index == S.OD_NODE_ID:
            return bytes([self.node])
        if index == S.OD_DEV_STATE:
            return bytes([STATE_CODE[self.state]])
        if index == S.OD_ERROR_CODE:
            return self.error.to_bytes(2, "little")
        if index == OD_TARGET_TEMP:
            return int(self.target_temp_mc).to_bytes(4, "little", signed=True)
        if index == OD_TARGET_POS:
            return int(self.target_pos_um).to_bytes(4, "little", signed=True)
        if index == OD_REQ_POWER:
            return bytes([self.req_power])
        raise S.SvcError(S.NRC_NO_OBJECT)

    def _write(self, index: int, sub: int, data: bytes) -> None:
        if index == S.OD_NODE_ID:
            if not data:
                raise S.SvcError(S.NRC_LENGTH)
            node = data[0]
            if node == cid_mod.NODE_UNCONFIG or node >= cid_mod.NODE_MAINT:
                raise S.SvcError(S.NRC_RANGE)
            self.node = node
            if self.state == STATE_INIT:
                self.state = STATE_CONFIG
            return
        if index == S.OD_ENABLE:
            if not data:
                raise S.SvcError(S.NRC_LENGTH)
            if data[0]:
                if self.state not in (STATE_CONFIG, STATE_READY):
                    raise S.SvcError(S.NRC_STATE)
                was = self.state
                self.state = STATE_READY
                if was != STATE_READY:
                    self._start_heartbeat()
            else:
                if self.state == STATE_ACTIVE:
                    raise S.SvcError(S.NRC_STATE)
                self.state = STATE_CONFIG
            return
        if index == OD_TARGET_TEMP:
            if len(data) != 4:
                raise S.SvcError(S.NRC_LENGTH)
            v = int.from_bytes(data, "little", signed=True)
            if not 20_000 <= v <= 90_000:
                raise S.SvcError(S.NRC_RANGE)
            self.target_temp_mc = v
            return
        if index == OD_TARGET_POS:
            if len(data) != 4:
                raise S.SvcError(S.NRC_LENGTH)
            v = int.from_bytes(data, "little", signed=True)
            if not 0 <= v <= 40_000:
                raise S.SvcError(S.NRC_RANGE)
            self.target_pos_um = v
            return
        if index == OD_REQ_POWER:
            if len(data) != 1 or data[0] > 100:
                raise S.SvcError(S.NRC_RANGE)
            self.req_power = data[0]
            return
        if index == S.OD_PEAK_WINDOW:
            return                       # 峰值窗口由主机裁决，设备只回 ACK
        raise S.SvcError(S.NRC_NO_OBJECT)

    # ---------- 外部动作 ----------
    def press_key(self, bits: int) -> None:
        """按键事件：立即发事件帧，不等周期（§7.3.1 第①条）。"""
        self.key_bits = bits
        body = bytes([bits, self.req_power, 3])
        if self.online and self.state == STATE_READY:
            self._tx(cid_mod.TYPE_SAFE, cid_mod.NODE_BROADCAST, self.safe.wrap(body), pri=0)
            self.tx_frames += 1

    def unplug(self) -> None:
        self.online = False
