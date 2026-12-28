# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
"""§12「台数形态」8 种配置自动化仿真矩阵测试。

覆盖协议 §12 台数形态矩阵（0 台 / 单台 3 种 / 双台 3 种 / 3 台，共 8 种组合）：
  1. 0 台（基础机）
  2. 单台 测温手柄
  3. 单台 抽拉机构
  4. 单台 聚焦头
  5. 双台 测温 + 抽拉
  6. 双台 测温 + 聚焦
  7. 双台 抽拉 + 聚焦
  8. 三台 测温 + 抽拉 + 聚焦

每种组合断言（§12 / §4.1.6 / §4.2.1）：
  - 枚举成功台数 == 配置台数；节点号唯一且落在 0x01..0x03；
  - 无假故障（host.faults 为空）；全部设备 READY / online / enabled；
  - 能力并集 == 该组合期望能力掩码；0 台时 capability == 0；
  - 周期运行 ≥20 ms（本用例跑 150 ms，覆盖 100 ms 心跳周期），
    周期 SAFE 帧 / 心跳正常、能力集不漂移、laser_allowed 保持为真；
  - §4.2.1「E78 只拦该功能、不锁整机」：具备的能力位 require 返回 True；
    不具备的能力位 require 返回 False、置 E78，但 laser_allowed 仍为 True。

注意：require 会把 E78 加进 host.faults，故先做无故障断言，再注入 E78 门控检查。

运行（在 tools/ 目录）：
    python -m unittest can_twin.tests.test_config_matrix -v
    python -m unittest discover -s can_twin/tests -t .
"""
from __future__ import annotations

import unittest

from can_twin.canproto import id as C
from can_twin.sim import scenarios
from can_twin.sim.host import E78_CAP_MISSING
from can_twin.canproto.profiles import (
    CAP_FOCUS_AIM,
    CAP_HANDLE_INPUT,
    CAP_PULLER_AXIS,
    CAP_PULLER_POS_FB,
    CAP_TEMP_CLOSED_LOOP,
    CAP_TEMP_MEASURE,
)

# 各 Profile 的完整能力掩码（与 canproto/profiles.py PROFILES 一致）
CAP_TEMP = CAP_TEMP_MEASURE | CAP_TEMP_CLOSED_LOOP
CAP_PULLER = CAP_PULLER_AXIS | CAP_PULLER_POS_FB
CAP_FOCUS = CAP_HANDLE_INPUT | CAP_FOCUS_AIM

# 设备类别 → 描述符工厂（复用 sim/scenarios.py）
_PROFILE_SPEC = {
    "temp": scenarios.spec_temp,
    "puller": scenarios.spec_puller,
    "focus": scenarios.spec_focus,
}
_PROFILE_CAP = {
    "temp": CAP_TEMP,
    "puller": CAP_PULLER,
    "focus": CAP_FOCUS,
}

# 运行窗口：≥20 ms 即可；取 150 ms 以覆盖 100 ms 心跳首帧（100+(node-1)×13 ms）
RUN_S = 0.150


class TestConfigMatrix(unittest.TestCase):
    """§12 台数形态矩阵：8 种配置逐一上电仿真。"""

    def _run_combo(self, keys: list[str], expected_mask: int) -> None:
        n = len(keys)
        specs = [_PROFILE_SPEC[k](101 + i) for i, k in enumerate(keys)]
        bus, host, devs = scenarios.new_world(specs)
        info = host.enumerate()

        # ① 枚举台数 == 配置台数
        self.assertEqual(info["devices"], n, f"枚举台数 {info['devices']} ≠ 配置 {n}")

        # ② 节点号唯一且落在 0x01..0x03；设备侧节点与主机绑定表一致
        nodes = sorted(host.devs.keys())
        self.assertEqual(len(set(nodes)), n, f"节点号不唯一: {nodes}")
        self.assertTrue(all(1 <= x <= C.MAX_PERIPHERALS for x in nodes),
                        f"节点号越界: {[hex(x) for x in nodes]}")
        self.assertEqual(sorted(d.node for d in devs), nodes,
                         "设备侧节点号与主机绑定表不一致")

        # ③ 无假故障（先断言，后续 require 注入的 E78 不计入此判据）
        self.assertFalse(host.faults, f"枚举后出现假故障: {host.fault_text()}")

        # ④ 全部设备 READY / online / enabled
        for dev in devs:
            self.assertEqual(dev.state, "READY",
                             f"设备 {dev.spec.class_code:#06X} 未进入 READY: {dev.state}")
            self.assertTrue(dev.online, f"设备 {dev.spec.class_code:#06X} 离线")
        for node, di in host.devs.items():
            self.assertTrue(di.online, f"节点 0x{node:02X} 绑定表离线")
            self.assertTrue(di.enabled, f"节点 0x{node:02X} 未使能")

        # ⑤ 能力并集 == 期望掩码（0 台时为 0）
        self.assertEqual(host.capability, expected_mask,
                         f"能力掩码 0x{host.capability:02X} ≠ 期望 0x{expected_mask:02X}")
        self.assertTrue(host.laser_allowed, "枚举后出光许可被锁")

        # ⑥ 周期运行：SAFE / 心跳正常，能力集不漂移，不出假故障，出光许可保持
        t0 = bus.now
        bus.run_until(bus.now + RUN_S)
        self.assertEqual(host.capability, expected_mask, "周期运行后能力集漂移")
        self.assertTrue(host.laser_allowed, "周期运行后出光许可被锁")
        self.assertFalse(host.faults, f"周期运行出现假故障: {host.fault_text()}")
        for di in host.devs.values():
            self.assertTrue(di.online, "周期运行后设备转离线")

        if n > 0:
            safe = [f for f in bus.trace if f.t_bus >= t0 and f.cid.type == C.TYPE_SAFE]
            hb = [f for f in bus.trace if f.t_bus >= t0 and f.cid.type == C.TYPE_NMT]
            self.assertGreaterEqual(len(safe), n,
                                    f"SAFE 周期帧不足: {len(safe)} < {n}")
            self.assertEqual(len(hb), n, f"心跳帧数 {len(hb)} ≠ {n}")

        # ⑦ §4.2.1 E78 门控：具备的能力放行；缺能力报 E78 但不锁整机
        for k in keys:
            ok = host.require(_PROFILE_CAP[k], f"已具备 {k}")
            self.assertTrue(ok, f"已具备的能力位 {k} 被误拒")

        absent = [k for k in _PROFILE_SPEC if k not in keys]
        for k in absent:
            ok = host.require(_PROFILE_CAP[k], f"缺 {k}")
            self.assertFalse(ok, f"缺能力 {k} 竟被放行")
            self.assertIn(E78_CAP_MISSING, host.faults, f"缺 {k} 未置 E78")
            self.assertTrue(host.laser_allowed, "E78 把整机出光锁了（违反 §4.2.1）")

    # ---- 8 种组合（0 台 / 单台 3 / 双台 3 / 三台 1）----
    def test_00_zero_base_machine(self) -> None:
        self._run_combo([], 0)

    def test_01_single_temp(self) -> None:
        self._run_combo(["temp"], CAP_TEMP)

    def test_02_single_puller(self) -> None:
        self._run_combo(["puller"], CAP_PULLER)

    def test_03_single_focus(self) -> None:
        self._run_combo(["focus"], CAP_FOCUS)

    def test_04_dual_temp_puller(self) -> None:
        self._run_combo(["temp", "puller"], CAP_TEMP | CAP_PULLER)

    def test_05_dual_temp_focus(self) -> None:
        self._run_combo(["temp", "focus"], CAP_TEMP | CAP_FOCUS)

    def test_06_dual_puller_focus(self) -> None:
        self._run_combo(["puller", "focus"], CAP_PULLER | CAP_FOCUS)

    def test_07_triple_all(self) -> None:
        self._run_combo(["temp", "puller", "focus"],
                        CAP_TEMP | CAP_PULLER | CAP_FOCUS)


if __name__ == "__main__":
    unittest.main()
