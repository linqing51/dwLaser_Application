# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
"""§8.2 超时/恢复语义仿真测试 + §8.4 报警优先级。

用例（2026-12-28 测温 SAFE 周期 100 ms 后：告警档 300 ms / 锁存档 600 ms，按 3 帧/6 帧换算）：
  1. 测温停发 ~400 ms（300–600 ms 告警档）：E75 置位、出光许可保持；恢复 1–2 帧 E75 仍在
     （不是单帧恢复）；连续 ≥5 帧有效间隔后 E75 清除、出光许可恢复、temp_warn 解除。
  2. 测温停发 ~750 ms（>600 ms 锁存档）：E75 置位且出光许可 False；恢复并运行 ≥600 ms
     （≥5 帧）后 E75 仍在、出光许可仍 False（锁存不自动恢复）。
  3. 抽拉停发 ~60 ms（>50 ms）：E74 置位；恢复并运行 100 ms 后 E74 仍在
     （puller_latched 保持，E74 不自动清零）。
  4. active_fault 优先级：E73 与 E71/E75 并存时，active_fault 返回 E71/E75 而非 E73。

注入超时的方式：把设备 state 临时改成非 READY/ACTIVE 态（SAFE 周期帧停发、心跳继续），
再恢复 READY；不改动 device.py。
"""
from __future__ import annotations

import unittest

from can_twin.sim import device, scenarios
from can_twin.sim.host import (
    E71_INCOMPAT, E73_POWER, E74_PULLER, E75_TEMP_INVALID,
)

# device.py 状态枚举里没有 IDLE；取一个非 READY/ACTIVE 的安全态，使 SAFE 停发、心跳保留。
STATE_IDLE = getattr(device, "STATE_IDLE", device.STATE_CONFIG)


def _setup(specs: list):
    bus, host, devs = scenarios.new_world(specs)
    host.enumerate()
    bus.run_until(bus.now + 0.050)
    return bus, host, devs


class TestTimeoutRecovery(unittest.TestCase):
    # ---- 用例 1：测温告警档（300–600 ms）→ 连续 5 帧后恢复
    def test_temp_warn_recovers_after_5_frames(self):
        bus, host, devs = _setup([scenarios.spec_temp(1)])
        temp = devs[0]
        di = host.devs[temp.node]

        temp.state = STATE_IDLE
        # 停发 400 ms：末帧最坏落后当前 100 ms，故 age 落在 400–500 ms（>300 且 <600）
        bus.run_until(bus.now + 0.400)
        self.assertIn(E75_TEMP_INVALID, host.faults, "告警档未置 E75")
        self.assertTrue(host.laser_allowed, "告警档不应锁出光")
        self.assertTrue(di.temp_warn)
        self.assertFalse(di.temp_latched)

        temp.state = device.STATE_READY
        # 恢复后的第 1 帧间隔 >300 ms（不清计数），此后每 100 ms 一帧；0.16 s 内最多到 2 帧，E75 仍应保持
        bus.run_until(bus.now + 0.160)
        self.assertIn(E75_TEMP_INVALID, host.faults, "单帧即解除 E75（应为连续 5 帧恢复）")

        # 再运行 0.50 s（首帧最坏 +100 ms，其后 5 帧共 500 ms，合计 ≤600 ms）
        bus.run_until(bus.now + 0.500)
        self.assertNotIn(E75_TEMP_INVALID, host.faults, "5 帧后 E75 未清除")
        self.assertTrue(host.laser_allowed, "恢复后出光许可未恢复")
        self.assertFalse(di.temp_warn)
        self.assertEqual(di.temp_good, 0)

    # ---- 用例 2：测温锁存档（>600 ms）→ 不自动恢复
    def test_temp_latched_does_not_recover(self):
        bus, host, devs = _setup([scenarios.spec_temp(2)])
        temp = devs[0]
        di = host.devs[temp.node]

        temp.state = STATE_IDLE
        # 停发 750 ms：末帧最坏落后 100 ms → age ≥ 750 ms > 600 ms 锁存档
        bus.run_until(bus.now + 0.750)
        self.assertIn(E75_TEMP_INVALID, host.faults)
        self.assertFalse(host.laser_allowed, "锁存档应禁止出光")
        self.assertTrue(di.temp_latched)

        temp.state = device.STATE_READY
        bus.run_until(bus.now + 0.700)          # 恢复 ≥700 ms（≥6 帧）
        self.assertIn(E75_TEMP_INVALID, host.faults, "锁存态 E75 被自动清除（违反 §8.2）")
        self.assertFalse(host.laser_allowed, "锁存态出光许可被自动恢复")
        self.assertTrue(di.temp_latched)

    # ---- 用例 3：抽拉 >50 ms 锁存 → E74 不自动清零
    def test_puller_latched(self):
        bus, host, devs = _setup([scenarios.spec_puller(3)])
        puller = devs[0]
        di = host.devs[puller.node]

        puller.state = STATE_IDLE
        bus.run_until(bus.now + 0.060)          # 停发 ~60 ms，>50 ms
        self.assertIn(E74_PULLER, host.faults, "抽拉超时未置 E74")
        self.assertTrue(di.puller_latched)

        puller.state = device.STATE_READY
        bus.run_until(bus.now + 0.100)
        self.assertIn(E74_PULLER, host.faults, "锁存态 E74 被自动清除（违反 §8.2）")
        self.assertTrue(di.puller_latched)

    # ---- 用例 4：§8.4 active_fault 优先级
    def test_active_fault_priority(self):
        _, host, _ = _setup([])
        host.faults = {E73_POWER, E71_INCOMPAT}
        self.assertEqual(host.active_fault(), E71_INCOMPAT, "E71 优先级应高于 E73")
        host.faults = {E73_POWER, E75_TEMP_INVALID}
        self.assertEqual(host.active_fault(), E75_TEMP_INVALID, "E75 优先级应高于 E73")
        host.faults = {E71_INCOMPAT, E75_TEMP_INVALID, E74_PULLER}
        self.assertEqual(host.active_fault(), E75_TEMP_INVALID, "E75 优先级应高于 E74")


if __name__ == "__main__":
    unittest.main()
