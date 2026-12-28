# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
"""P0 场景：把文档里"应该怎样"逐条跑成"实际怎样"。

场景清单（与 §0.3 P0 判据对应）：
  S1 三台满配：上电枚举 → 读描述符 → 配额 → 使能 → 周期（测温 100 ms/抽拉 5 ms/聚焦 100 ms） → 带宽/延迟实测
  S2 只挂 1 台：单台独立可用，缺设备不报警（§4.2.1）
  S3 零台外设：基础机可用，能力集为空，只按需报 E78
  S4 运行中拔线：300 ms 判离线（E70）/ 600 ms 测温锁存禁止出光（E75）（§8.2）
  S5 同候选号冲突：两台设备 CRC8 槽相同，仍被正确分配不同节点
  S6 功耗超限：峰值超 1.2 A 的设备被拒绝（E73）
  S7 Profile 主版本不符：标记不兼容（E71），不影响其他设备
"""
from __future__ import annotations

import math
from dataclasses import dataclass, field

from ..canproto import id as cid_mod
from ..canproto import svc as S_OD
from ..canproto.profiles import (
    CAP_PULLER_AXIS, CAP_TEMP_MEASURE, CLASS_FOCUS_HEAD, CLASS_PULLER, CLASS_TEMP_HANDLE,
)
from .bus import Bus
from .device import Device, DeviceSpec
from .host import E70_OFFLINE, E71_INCOMPAT, E73_POWER, E75_TEMP_INVALID, E78_CAP_MISSING, Host


def _uid(n: int) -> bytes:
    return bytes([0x1A, 0x2B, 0x3C, 0x4D, 0x00, 0x00, 0x00, n])


def spec_temp(uid_seed: int = 1) -> DeviceSpec:
    return DeviceSpec(uid=_uid(uid_seed), class_code=CLASS_TEMP_HANDLE, model="FW-TEMP-01",
                      display_name="光纤测温手柄")


def spec_puller(uid_seed: int = 2) -> DeviceSpec:
    return DeviceSpec(uid=_uid(uid_seed), class_code=CLASS_PULLER, model="FW-PULL-01",
                      display_name="光纤抽拉机构")


def spec_focus(uid_seed: int = 3) -> DeviceSpec:
    return DeviceSpec(uid=_uid(uid_seed), class_code=CLASS_FOCUS_HEAD, model="FW-FOCUS-01",
                      display_name="理疗聚焦头")


@dataclass
class ScenarioResult:
    name: str
    ok: bool
    checks: list[tuple[str, bool, str]] = field(default_factory=list)
    notes: list[str] = field(default_factory=list)
    metrics: dict = field(default_factory=dict)

    def check(self, what: str, cond: bool, detail: str = "") -> bool:
        self.checks.append((what, bool(cond), detail))
        return bool(cond)


def new_world(specs: list[DeviceSpec]) -> tuple[Bus, Host, list[Device]]:
    bus = Bus(bitrate=500_000)
    host = Host()
    bus.add(host)
    devs = []
    for i, sp in enumerate(specs):
        d = Device(f"dev{i+1}", sp)
        bus.add(d)
        devs.append(d)
    for d in devs:
        d.start()
    host.start()
    return bus, host, devs


def _window_stats(bus: Bus, t0: float, t1: float) -> dict:
    frames = [f for f in bus.trace if t0 <= f.t_bus <= t1]
    bits = sum(67 + 8 * len(f.data) + 3 for f in frames)
    win = max(t1 - t0, 1e-9)
    return {
        "frames": len(frames),
        "fps": len(frames) / win,
        "bits": bits,
        "load": bits / (500_000 * win),
        "max_wait_ms": max((f.t_bus - f.t for f in frames), default=0.0) * 1000,
    }


# ---------------------------------------------------------------- S1
def s1_full() -> ScenarioResult:
    r = ScenarioResult("S1 三台满配全流程", True)
    bus, host, devs = new_world([spec_temp(1), spec_puller(2), spec_focus(3)])
    info = host.enumerate()
    r.notes.extend(info["log"])
    r.check("枚举到 3 台外设", info["devices"] == 3, f"实际 {info['devices']}")
    r.check("每台拿到唯一节点号", len({d.node for d in devs}) == 3,
            str([hex(d.node) for d in devs]))
    r.check("全部进入 READY", all(d.state == "READY" for d in devs),
            str([d.state for d in devs]))
    cap = host.capability
    r.check("能力集覆盖三台", (cap & (CAP_TEMP_MEASURE | CAP_PULLER_AXIS)) ==
            (CAP_TEMP_MEASURE | CAP_PULLER_AXIS), f"capability=0x{cap:08X}")
    r.check("无故障", not host.faults, host.fault_text())

    t0 = bus.now
    bus.run_until(t0 + 1.000)
    t1 = bus.now
    st = _window_stats(bus, t0, t1)
    r.metrics.update(st)
    r.metrics["temp_c"] = round(devs[0].temp_mc / 1000, 3)
    r.metrics["pos_um"] = devs[1].pos_um
    r.check("总线负载 ≤30%（文档预算 22%）", st["load"] <= 0.30, f"{st['load']*100:.1f}%")
    r.check("仲裁等待 ≤0.5 ms", st["max_wait_ms"] <= 0.5, f"{st['max_wait_ms']:.3f} ms")
    r.check("测温值在收敛（内环在本机）", 38_000 < devs[0].temp_mc < 43_000,
            f"{devs[0].temp_mc/1000:.3f} ℃")
    r.check("抽拉位置在趋近目标", devs[1].pos_um > 0, f"{devs[1].pos_um} µm")

    # 事件延迟：按键 → 主机落地
    host.last_press_t = bus.now
    devs[2].press_key(0x01)
    bus.run_until(bus.now + 0.010, stop=lambda: bool(host.event_latencies))
    lat = host.event_latencies[-1] if host.event_latencies else 0.0
    r.metrics["event_latency_ms"] = lat * 1000
    r.check("事件端到端 ≤5 ms", 0 < lat <= 0.005, f"{lat*1000:.3f} ms")
    return r


# ---------------------------------------------------------------- S2
def s2_single() -> ScenarioResult:
    r = ScenarioResult("S2 只挂 1 台（测温）", True)
    bus, host, devs = new_world([spec_temp(11)])
    info = host.enumerate()
    r.notes.extend(info["log"])
    bus.run_until(bus.now + 0.050)
    r.check("只枚举到 1 台", info["devices"] == 1, str(info["devices"]))
    r.check("能力集只含测温位", host.capability == (CAP_TEMP_MEASURE | (1 << 1)),
            f"0x{host.capability:08X}")
    r.check("缺设备不产生报警", not host.faults, host.fault_text())
    r.check("出光许可保持", host.laser_allowed, str(host.laser_allowed))
    ok = host.require(CAP_PULLER_AXIS, "自动抽拉")
    r.check("按需请求抽拉能力 → E78 且只拦该功能", (not ok) and E78_CAP_MISSING in host.faults,
            host.fault_text())
    r.check("E78 不锁出光", host.laser_allowed, str(host.laser_allowed))
    return r


# ---------------------------------------------------------------- S3
def s3_zero() -> ScenarioResult:
    r = ScenarioResult("S3 零台外设（基础机）", True)
    bus, host, _ = new_world([])
    info = host.enumerate()
    r.notes.extend(info["log"])
    bus.run_until(bus.now + 0.050)
    r.check("枚举 0 台不报错", info["devices"] == 0, str(info["devices"]))
    r.check("能力集为空", host.capability == 0, f"0x{host.capability:08X}")
    r.check("无故障码", not host.faults, host.fault_text())
    r.check("出光许可保持（基础机功能不受影响）", host.laser_allowed, str(host.laser_allowed))
    return r


# ---------------------------------------------------------------- S4
def s4_unplug() -> ScenarioResult:
    r = ScenarioResult("S4 运行中拔掉测温手柄", True)
    bus, host, devs = new_world([spec_temp(21), spec_puller(22)])
    host.enumerate()
    bus.run_until(bus.now + 0.100)
    r.check("拔线前出光许可", host.laser_allowed, str(host.laser_allowed))
    t_unplug = bus.now
    devs[0].unplug()
    t_laser = None
    t_off = None
    step = 0.001
    t = t_unplug + step
    while t < t_unplug + 0.700:
        bus.run_until(t)
        if t_laser is None and not host.laser_allowed:
            t_laser = t - t_unplug
        if t_off is None and not host.devs[devs[0].node].online:
            t_off = t - t_unplug
        t += step
    r.metrics["laser_off_ms"] = -1.0 if t_laser is None else round(t_laser * 1000, 1)
    r.metrics["offline_ms"] = -1.0 if t_off is None else round(t_off * 1000, 1)
    r.check("≤650 ms 且按 600 ms 门限锁存禁止出光（E75）",
            t_laser is not None and 0.450 <= t_laser <= 0.650,
            f"{(t_laser or 0)*1000:.1f} ms")
    r.check("≤300 ms 判离线（E70）", t_off is not None and t_off <= 0.310,
            f"{(t_off or 0)*1000:.1f} ms")
    r.check("E75/E70 已置位", E75_TEMP_INVALID in host.faults and E70_OFFLINE in host.faults,
            host.fault_text())
    r.check("抽拉设备未受影响", host.devs[devs[1].node].online, "抽拉仍在线")
    return r


# ---------------------------------------------------------------- S5
def s5_conflict() -> ScenarioResult:
    r = ScenarioResult("S5 同槽位冲突（两台 CRC8 相同）", True)
    from ..canproto.crc import crc8
    # 找一个让两台设备同槽的 UID
    base = 1
    target = crc8(_uid(base)) & 0x07
    other = None
    for n in range(2, 200):
        if crc8(_uid(n)) & 0x07 == target:
            other = n
            break
    r.notes.append(f"UID 种子 {base} 与 {other} 的 CRC8 槽位同为 {target}")
    bus, host, devs = new_world([spec_temp(base), spec_puller(other or 3)])
    info = host.enumerate()
    r.notes.extend(info["log"])
    r.check("冲突被记录", any("冲突" in x for x in info["log"]), "见枚举日志")
    r.check("两台仍分配到不同节点", len({d.node for d in devs}) == 2,
            str([hex(d.node) for d in devs]))
    r.check("两台都使能成功", all(d.state == "READY" for d in devs), str([d.state for d in devs]))
    return r


# ---------------------------------------------------------------- S6
def s6_power() -> ScenarioResult:
    r = ScenarioResult("S6 功耗超限被拒（E73）", True)
    sp = spec_puller(31)
    sp.peak_ma = 2000
    bus, host, devs = new_world([sp])
    info = host.enumerate()
    r.notes.extend(info["log"])
    r.check("配额拒绝并置 E73", E73_POWER in host.faults, host.fault_text())
    r.check("设备未被使能", devs[0].state != "READY", devs[0].state)
    return r


# ---------------------------------------------------------------- S7
def s7_version() -> ScenarioResult:
    r = ScenarioResult("S7 Profile 主版本不符（E71）", True)
    sp_ok = spec_temp(41)
    sp_bad = spec_focus(42)
    sp_bad.profile_ver = 0x0200        # 主版本 2
    bus, host, devs = new_world([sp_ok, sp_bad])
    info = host.enumerate()
    r.notes.extend(info["log"])
    r.check("不兼容被识别", E71_INCOMPAT in host.faults, host.fault_text())
    ok_dev = [d for d in devs if d.spec.class_code == CLASS_TEMP_HANDLE][0]
    r.check("合规设备不受影响", ok_dev.state == "READY", ok_dev.state)
    return r


ALL = [s1_full, s2_single, s3_zero, s4_unplug, s5_conflict, s6_power, s7_version]


def run_all() -> list[ScenarioResult]:
    results = []
    for fn in ALL:
        res = fn()
        res.ok = all(c[1] for c in res.checks)
        results.append(res)
    return results
