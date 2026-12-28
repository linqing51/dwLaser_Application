# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
"""P0 场景级测试：7 个场景逐条断言（与 run_p0.py 共用同一套 scenarios）。"""
from __future__ import annotations

import unittest

from can_twin.sim import scenarios


class TestScenarios(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.results = scenarios.run_all()

    def test_all_scenarios_pass(self):
        for res in self.results:
            bad = [(w, d) for w, ok, d in res.checks if not ok]
            with self.subTest(scenario=res.name):
                self.assertFalse(bad, f"{res.name} 未通过：{bad}")

    def test_bandwidth_budget(self):
        """三台满配负载必须远低于 500 k 的单档上限（文档预算 ≤22%）。"""
        s1 = next(r for r in self.results if r.name.startswith("S1"))
        self.assertLess(s1.metrics["load"], 0.25)
        # 测温 100 ms(10 Hz) 后满配 ≈450 fps（SYNC 200 + 抽拉 200 + 测温 10 + 聚焦 10 + 心跳 30）
        self.assertGreater(s1.metrics["fps"], 400)

    def test_event_latency(self):
        s1 = next(r for r in self.results if r.name.startswith("S1"))
        self.assertLessEqual(s1.metrics["event_latency_ms"], 5.0)

    def test_safe_reaction(self):
        s4 = next(r for r in self.results if r.name.startswith("S4"))
        self.assertLessEqual(s4.metrics["laser_off_ms"], 650.0)
        self.assertLessEqual(s4.metrics["offline_ms"], 300.0)


if __name__ == "__main__":
    unittest.main()
