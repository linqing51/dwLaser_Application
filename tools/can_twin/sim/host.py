# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
"""主机仿真：设备管理器（枚举/绑定/配额/使能）+ 超时安全逻辑 + 故障码。

对应文档：§7.6 枚举时序、§4.2.1 能力按需校验、§8.2 超时矩阵、§8.4 故障码 E70–E79。
"""
from __future__ import annotations

from dataclasses import dataclass, field

from ..canproto import id as cid_mod
from ..canproto import svc as S
from ..canproto import tlv
from ..canproto.crc import crc8
from ..canproto.frame import SafeState
from ..canproto.isotp import PCI_FC, TpRx, TpTx
from ..canproto.profiles import (
    CLASS_FOCUS_HEAD, CLASS_PULLER, CLASS_TEMP_HANDLE,
    HEARTBEAT_TIMEOUT_S, PROFILES, TIMEOUT_SAFE_S, TIMEOUT_WARN_S,
    cap_names,
)
from .bus import Node
from .device import DESC_CMD_REPORT_UID, OD_TARGET_POS, OD_TARGET_TEMP, OD_REQ_POWER

# 故障码（§8.4）
E70_OFFLINE = 70
E71_INCOMPAT = 71
E72_CALIB = 72
E73_POWER = 73
E74_PULLER = 74
E75_TEMP_INVALID = 75
E76_OTA_FAIL = 76
E77_BUS_QUALITY = 77
E78_CAP_MISSING = 78

FAULT_NAME = {
    E70_OFFLINE: "外设离线",
    E71_INCOMPAT: "外设不兼容",
    E72_CALIB: "外设标定失效",
    E73_POWER: "外设功耗超限",
    E74_PULLER: "抽拉机构故障",
    E75_TEMP_INVALID: "光纤测温无效",
    E76_OTA_FAIL: "外设升级失败",
    E77_BUS_QUALITY: "总线质量差",
    E78_CAP_MISSING: "功能所需外设未就绪",
}

POWER_BUDGET_MA = 1200          # §4.3：1.5 A 取 80% 作为协议设计上限


@dataclass
class DevInfo:
    node: int
    uid: bytes
    class_code: int
    profile_ver: int
    state: int = 0
    desc: dict = field(default_factory=dict)
    steady_ma: int = 0
    peak_ma: int = 0
    peak_ms: int = 0
    power_src: int = 0
    capability: int = 0
    last_safe: float = -1.0
    last_hb: float = -1.0
    safe: SafeState = field(default_factory=SafeState)
    temp_mc: int = 0
    quality: int = 0xFF
    pos_um: int = 0
    key_bits: int = 0
    req_power: int = 0
    enabled: bool = False
    online: bool = True
    error: int = 0
    compat: bool = True
    temp_warn: bool = False          # 测温告警档（300–600 ms）告警中
    temp_good: int = 0               # 告警档恢复连续正常帧数（满 5 帧解除）
    temp_latched: bool = False       # 测温 >600 ms 锁存：不自动恢复出光许可
    puller_latched: bool = False     # 抽拉 >50 ms 锁存：E74 不自动清零

    @property
    def name(self) -> str:
        return PROFILES[self.class_code].name if self.class_code in PROFILES else f"0x{self.class_code:04X}"


class Host(Node):
    def __init__(self, name: str = "主机") -> None:
        super().__init__(name)
        self.name = name
        self.node = cid_mod.NODE_HOST
        self.devs: dict[int, DevInfo] = {}
        self.rx: dict[tuple[int, int], TpRx] = {}
        self.tp_tx = TpTx()
        self.tp_peer = 0
        self.resp: bytes | None = None
        self.expect_src: int | None = None
        self.uid_reports: list[bytes] = []
        self.faults: set[int] = set()
        self.laser_allowed = True
        self.capability = 0
        self.enum_log: list[str] = []
        self.event_latencies: list[float] = []
        self.last_press_t: float | None = None
        self.t_sync0 = 0.0
        self.sync_count = 0

    # ---------- 发送 ----------
    def _tx(self, type_: int, dst: int, payload: bytes, pri: int | None = None) -> None:
        self.send_raw(cid_mod.make(type_, dst, cid_mod.NODE_HOST, 0, pri), payload)

    def _tx_svc(self, node: int, payload: bytes) -> None:
        self._tx(cid_mod.TYPE_SVC, node, payload)

    def _tx_tp(self, node: int, msg: bytes) -> None:
        self.tp_peer = node
        for p in self.tp_tx.start(msg, self.bus.now):
            self._tx_svc(node, p)

    # ---------- 收帧 ----------
    def on_frame(self, f) -> None:
        cid, p = f.cid, f.data
        if cid.src == cid_mod.NODE_HOST:
            return
        if cid.type == cid_mod.TYPE_SVC:
            if p and (p[0] >> 4) == PCI_FC:
                for nxt in self.tp_tx.feed_fc(p, self.bus.now):
                    self._tx_svc(self.tp_peer, nxt)
                return
            key = (cid.src, cid.type)
            rx = self.rx.setdefault(key, TpRx())
            msg, fc = rx.feed(p, self.bus.now)
            if fc:
                self._tx_svc(cid.src, fc)
            if msg is not None and self._src_ok(cid.src):
                self.resp = msg
            return
        if cid.type == cid_mod.TYPE_DESC:
            key = (cid.src, cid.type)
            rx = self.rx.setdefault(key, TpRx())
            msg, fc = rx.feed(p, self.bus.now)
            if fc:
                self._tx(cid_mod.TYPE_DESC, cid.src, fc)
            if msg is not None:
                self.uid_reports.append(msg)
            return
        if cid.type == cid_mod.TYPE_SAFE:
            dev = self.devs.get(cid.src)
            if dev is None:
                return
            if not dev.safe.check(p):
                return
            now = self.bus.now
            gap = now - dev.last_safe if dev.last_safe >= 0 else now
            self._apply_safe(dev, p)
            self._refresh_temp_recovery(dev, gap)
            dev.last_safe = now
            return
        if cid.type == cid_mod.TYPE_NMT:
            dev = self.devs.get(cid.src)
            if dev is None:
                return
            dev.last_hb = self.bus.now
            dev.state = p[0] if p else 0
            dev.error = (p[1] | (p[2] << 8)) if len(p) >= 3 else 0
            if not dev.online:
                dev.online = True
                self.faults.discard(E70_OFFLINE)
            return
        if cid.type == cid_mod.TYPE_EVENT:
            self.event_latencies.append(self.bus.now)

    def _refresh_temp_recovery(self, dev: DevInfo, gap: float) -> None:
        """§8.2 测温链路恢复：锁存态不自动恢复；告警档需连续 5 帧间隔 ≤300 ms 才解除 E75。"""
        if dev.class_code != CLASS_TEMP_HANDLE:
            return
        if dev.temp_latched:
            return                      # >600 ms 锁存：只刷新数据，不自动清 E75、不恢复出光许可
        if not dev.temp_warn:
            return
        if gap <= TIMEOUT_WARN_S[CLASS_TEMP_HANDLE]:
            dev.temp_good += 1
            if dev.temp_good >= 5:
                dev.temp_warn = False
                dev.temp_good = 0
                self.faults.discard(E75_TEMP_INVALID)
        else:
            dev.temp_good = 0

    def _apply_safe(self, dev: DevInfo, p: bytes) -> None:
        body = p[:-2]
        if dev.class_code == CLASS_TEMP_HANDLE:
            dev.temp_mc = int.from_bytes(body[0:4], "little", signed=True)
            dev.quality = body[4]
        elif dev.class_code == CLASS_PULLER:
            dev.pos_um = int.from_bytes(body[0:4], "little", signed=True)
        elif dev.class_code == CLASS_FOCUS_HEAD:
            dev.key_bits = body[0]
            dev.req_power = body[1]
            if self.last_press_t is not None:
                self.event_latencies.append(self.bus.now - self.last_press_t)
                self.last_press_t = None

    def _src_ok(self, src: int) -> bool:
        """只接受期望节点的应答；寻址 0xFE 时接受任意源（应答源已是新分配的节点号）。"""
        if self.expect_src is None or self.expect_src == cid_mod.NODE_UNCONFIG:
            return True
        return src == self.expect_src

    # ---------- 服务调用 ----------
    def svc(self, node: int, cur: int, index: int, sub: int = 0, data: bytes = b"",
            timeout: float = 0.040) -> bytes | None:
        self.resp = None
        self.expect_src = node
        self._tx_tp(node, S.req(cur, index, sub, data))
        self.bus.run_until(self.bus.now + timeout, stop=lambda: self.resp is not None)
        return self.resp

    def read(self, node: int, index: int, sub: int = 0) -> bytes | None:
        r = self.svc(node, S.SVC_READ, index, sub)
        if r is None or S.is_negative(r):
            return None
        return r[1:]

    def write(self, node: int, index: int, data: bytes, sub: int = 0) -> int:
        r = self.svc(node, S.SVC_WRITE, index, sub, data)
        if r is None:
            return 0xFF
        return S.nrc_of(r)

    # ---------- 枚举（§7.6） ----------
    def enumerate(self) -> dict:
        t0 = self.bus.now
        self.enum_log = []
        self.uid_reports = []
        # ② 广播 ReportUID
        self._tx(cid_mod.TYPE_DESC, cid_mod.NODE_BROADCAST, bytes([DESC_CMD_REPORT_UID]))
        self.bus.run_until(self.bus.now + 0.020)
        t_report = self.bus.now
        self.enum_log.append(f"UID 应答 {len(self.uid_reports)} 台，用时 {(t_report-t0)*1000:.1f} ms")
        # 冲突检测（同候选节点槽位）：应答是单帧 7 B = UID32(4)+Class(2)+ProfileMajor(1)
        cand: dict[int, list[bytes]] = {}
        parsed: list[tuple[bytes, int, int]] = []
        for rep in self.uid_reports:
            if len(rep) != 7:
                self.enum_log.append(f"  丢弃异常长度应答 {len(rep)} B")
                continue
            uid32, cls, pmaj = rep[0:4], int.from_bytes(rep[4:6], "little"), rep[6]
            pv = pmaj << 8
            slot = 1 + crc8(uid32) % (cid_mod.MAX_PERIPHERALS + 1)
            cand.setdefault(slot, []).append(uid32)
            parsed.append((uid32, cls, pv))
            self.enum_log.append(
                f"  发现 UID…{uid32.hex().upper()} 类 0x{cls:04X} Profile {pmaj}.x 候选 {slot}")
        conflicts = {n: u for n, u in cand.items() if len(u) > 1}
        if conflicts:
            self.enum_log.append(
                f"  候选槽位冲突 {[hex(n) for n in conflicts]} → 由主机按序改派，天然消解")
        # ④ 分配节点号：按 UID32 排序占用 0x01..0x03。
        #    广播写 0x000A 必须带 UID，否则所有 0xFE 设备都会接受同一个节点号。
        reports = sorted(parsed, key=lambda r: r[0])
        assigned: list[int] = []
        for i, (uid32, cls, pv) in enumerate(reports):
            if i >= cid_mod.MAX_PERIPHERALS:
                self.enum_log.append(f"  超出 {cid_mod.MAX_PERIPHERALS} 台上限，忽略 …{uid32.hex().upper()}")
                break
            node = 0x01 + i
            # 未配置设备只知道自己的 8 B UID，故此处按 UID32 前缀匹配 + 后 4 B 用描述符补全
            nrc = self.write(cid_mod.NODE_UNCONFIG, S.OD_NODE_ID, bytes([node]) + uid32)
            if nrc != 0:
                self.enum_log.append(f"  分配节点 {node} 失败 NRC 0x{nrc:02X}")
                continue
            assigned.append(node)
            self.enum_log.append(f"  分配节点 0x{node:02X} → …{uid32.hex().upper()}")
        # ⑤⑥ 读描述符 + 校验
        for node, (uid32, cls, pv) in zip(assigned, reports):
            dev = DevInfo(node=node, uid=uid32, class_code=cls, profile_ver=pv)
            desc = self._read_desc(node)
            if desc is None:
                self.enum_log.append(f"  节点 0x{node:02X} 描述符读取失败")
                self.devs[node] = dev
                self.faults.add(E70_OFFLINE)
                continue
            dev.desc = desc
            ok, why = self._validate(dev)
            if not ok:
                self.enum_log.append(f"  节点 0x{node:02X} 校验失败：{why}")
                dev.compat = False
                self.faults.add(E71_INCOMPAT)
                self.devs[node] = dev
                continue
            self.devs[node] = dev
            self.enum_log.append(
                f"  节点 0x{node:02X} {dev.name} 描述符 {len(tlv.encode(list(desc.items())))} B，"
                f"能力 [{', '.join(cap_names(dev.capability))}]，"
                f"{dev.steady_ma}/{dev.peak_ma} mA")
        # 功耗配额（§4.3）：按"其他设备稳态 + 本机峰值 ≤ 1.2 A"逐台裁决，超限者拒绝接入
        rejected, why = self._check_quota(list(self.devs.values()))
        for dev in rejected:
            self.faults.add(E73_POWER)
            self.enum_log.append(f"  节点 0x{dev.node:02X} {dev.name} 功耗拒绝：{why}")
        if not rejected:
            self.enum_log.append(f"  功耗配额通过：{why}")
        # ⑦⑧ 下发参数 + 使能
        for node, dev in self.devs.items():
            if dev.desc and node in assigned and dev not in rejected and dev.compat:
                if dev.class_code == CLASS_TEMP_HANDLE:
                    self.write(node, OD_TARGET_TEMP, (42_000).to_bytes(4, "little", signed=True))
                elif dev.class_code == CLASS_PULLER:
                    self.write(node, OD_TARGET_POS, (10_000).to_bytes(4, "little", signed=True))
                nrc = self.write(node, S.OD_ENABLE, b"\x01")
                dev.enabled = (nrc == 0)
                if dev.enabled:
                    # 应答过枚举即视为在线；心跳/周期自此刻开始计时
                    dev.last_hb = self.bus.now
                    dev.last_safe = self.bus.now
                    dev.online = True
                self.enum_log.append(
                    f"  节点 0x{node:02X} 使能{'成功' if dev.enabled else f'失败 NRC 0x{nrc:02X}'}")
        self._refresh_capability()
        dt = (self.bus.now - t0) * 1000
        self.enum_log.append(f"枚举完成，总耗时 {dt:.1f} ms")
        return {"ms": dt, "devices": len(self.devs), "log": self.enum_log}

    def _read_desc(self, node: int) -> dict | None:
        buf = b""
        off = 0
        for _ in range(4):
            r = self.svc(node, S.SVC_READ_DESC, 0, 0,
                         off.to_bytes(2, "little") + (128).to_bytes(2, "little"))
            if r is None or S.is_negative(r):
                return None
            total = int.from_bytes(r[1:3], "little")
            buf += r[3:]
            off += len(r) - 3
            if len(buf) >= total:
                break
        try:
            return tlv.as_dict(buf)
        except tlv.TlvError:
            return None

    def _validate(self, dev: DevInfo) -> tuple[bool, str]:
        d = dev.desc
        if tlv.TAG_CLASS_PROFILE not in d:
            return False, "缺 ClassCode/ProfileVer"
        cls = int.from_bytes(d[tlv.TAG_CLASS_PROFILE][0:2], "little")
        pv = int.from_bytes(d[tlv.TAG_CLASS_PROFILE][2:4], "little")
        if cls != dev.class_code:
            return False, f"类码不一致 报{dev.class_code:#06x}/描述符{cls:#06x}"
        if pv >> 8 != 1:
            return False, f"Profile 主版本 {pv>>8} ≠ 1"
        if tlv.TAG_POWER_PROFILE not in d:
            return False, "缺 PowerProfile"
        pp = tlv.parse_power_profile(d[tlv.TAG_POWER_PROFILE])
        dev.steady_ma, dev.peak_ma = pp["steady_ma"], pp["peak_ma"]
        dev.peak_ms, dev.power_src = pp["peak_ms"], pp["src"]
        if tlv.TAG_CAPABILITY in d:
            dev.capability = int.from_bytes(d[tlv.TAG_CAPABILITY], "little")
        if tlv.TAG_CALIB_INFO not in d:
            return False, "缺标定信息"
        return True, "ok"

    def _check_quota(self, devs: list[DevInfo]) -> tuple[list[DevInfo], str]:
        """返回被拒绝的设备清单；判据：其他设备稳态 + 本机峰值 > 1.2 A。"""
        bus_devs = [d for d in devs if d.power_src == tlv.PWR_SRC_BUS]
        steady_sum = sum(d.steady_ma for d in bus_devs)
        worst_all = 0
        rejected: list[DevInfo] = []
        for d in bus_devs:
            worst = steady_sum - d.steady_ma + d.peak_ma
            worst_all = max(worst_all, worst)
            if worst > POWER_BUDGET_MA:
                rejected.append(d)
        if not bus_devs:
            return [], "全部外设自带供电"
        if rejected:
            d = rejected[0]
            return rejected, (f"{d.name} 峰值 {steady_sum - d.steady_ma + d.peak_ma} mA "
                              f"> 预算 {POWER_BUDGET_MA} mA")
        return [], f"稳态合计 {steady_sum} mA，最坏 {worst_all} mA ≤ {POWER_BUDGET_MA} mA"

    # ---------- 运行期 ----------
    def start(self) -> None:
        self.t_sync0 = self.bus.now
        self.bus.at(self.bus.now, self._tick_sync)
        self.bus.at(self.bus.now + 0.001, self._tick_monitor)

    def _tick_sync(self) -> None:
        self._tx(cid_mod.TYPE_SYNC, cid_mod.NODE_BROADCAST, bytes([self.sync_count & 0xFF]))
        self.sync_count += 1
        self.bus.at(self.bus.now + 0.005, self._tick_sync)

    def _tick_monitor(self) -> None:
        now = self.bus.now
        laser_ok = True
        any_offline = False
        for node, dev in self.devs.items():
            if not dev.enabled:
                continue                     # 未使能设备只有 E71/E73，不参与超时监控
            hb_age = now - dev.last_hb
            if hb_age > HEARTBEAT_TIMEOUT_S:
                dev.online = False
            else:
                dev.online = True
            if not dev.online:
                any_offline = True
            # 离线后仍按 safe_age 判超时（与固件一致：Poll 对已使能设备不区分状态）：
            # 测温断流 >600 ms 同样锁存 E75，抽拉断流 >50 ms 锁存 E74。
            safe_age = now - dev.last_safe
            if dev.class_code == CLASS_TEMP_HANDLE:
                if safe_age > TIMEOUT_SAFE_S[CLASS_TEMP_HANDLE]:
                    # >600 ms：锁存档，禁止出光；数据恢复后也不自动解除
                    dev.temp_latched = True
                    dev.temp_warn = True
                    dev.temp_good = 0
                    self.faults.add(E75_TEMP_INVALID)
                    laser_ok = False
                elif safe_age > TIMEOUT_WARN_S[CLASS_TEMP_HANDLE]:
                    # 300–600 ms：告警档，只报 E75，不锁出光
                    dev.temp_warn = True
                    dev.temp_good = 0
                    self.faults.add(E75_TEMP_INVALID)
                if dev.temp_latched:
                    laser_ok = False
            if dev.class_code == CLASS_PULLER and safe_age > TIMEOUT_SAFE_S[CLASS_PULLER]:
                # >50 ms：抽拉故障锁存；E74 只退出 READY/停抽拉，不强制锁出光
                dev.puller_latched = True
                self.faults.add(E74_PULLER)
        # E70 是**总线级**聚合故障：任一在役外设离线即置位，全部恢复才清除
        if any_offline:
            self.faults.add(E70_OFFLINE)
        elif self.devs:
            self.faults.discard(E70_OFFLINE)
        self.laser_allowed = laser_ok
        self._refresh_capability()
        self.bus.at(now + 0.001, self._tick_monitor)

    def _refresh_capability(self) -> None:
        bits = 0
        for dev in self.devs.values():
            if dev.online and dev.enabled:
                bits |= dev.capability
        self.capability = bits

    # ---------- 应用层语义 ----------
    def require(self, caps: int, what: str) -> bool:
        """能力按需校验（§4.2.1）：缺能力 → E78，只拦该功能。"""
        if (self.capability & caps) == caps:
            return True
        self.faults.add(E78_CAP_MISSING)
        return False

    def active_fault(self) -> int | None:
        # §8.4 优先级：E70 离线 > E75 测温无效 > E74 抽拉 > E71 不兼容 > E78 缺外设 > E73 功耗
        for code in (E70_OFFLINE, E75_TEMP_INVALID, E74_PULLER, E71_INCOMPAT,
                     E78_CAP_MISSING, E73_POWER):
            if code in self.faults:
                return code
        return None

    def fault_text(self) -> str:
        c = self.active_fault()
        return f"E{c} {FAULT_NAME[c]}" if c else "无"
