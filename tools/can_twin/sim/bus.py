# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
"""离散事件虚拟 CAN 总线（500 k，扩展帧）。

行为对齐真实 CAN 的三件事：
1. **仲裁**：同一时刻待发的多帧，ID 数值小者先上总线（CAN 非破坏性仲裁的直接结果）。
2. **串行占用**：总线同一时刻只能跑一帧，帧时长 = 位数 / 波特率；后到的帧自动排队。
3. **统计**：帧数、位数、负载率、仲裁等待时间（超过 1 帧时长即视为拥塞征兆）。
"""
from __future__ import annotations

import heapq
from dataclasses import dataclass, field

from ..canproto.frame import Frame
from ..canproto.isotp import bits_on_wire


@dataclass
class BusStats:
    frames: int = 0
    bits: int = 0
    by_type: dict = field(default_factory=dict)
    max_wait_s: float = 0.0
    total_wait_s: float = 0.0

    def load(self, bitrate: int, window_s: float) -> float:
        if window_s <= 0:
            return 0.0
        return self.bits / (bitrate * window_s)

    def by_type_name(self) -> dict:
        from ..canproto.id import TYPE_NAME
        return {TYPE_NAME.get(k, f"0x{k:02X}"): v for k, v in sorted(self.by_type.items())}


class Bus:
    def __init__(self, bitrate: int = 500_000, verbose: bool = False) -> None:
        self.bitrate = bitrate
        self.now = 0.0
        self.nodes: dict[str, "Node"] = {}
        self.stats = BusStats()
        self.trace: list[Frame] = []
        self.verbose = verbose
        self._q: list = []
        self._seq = 0
        self._bus_free_at = 0.0
        self._log: list[str] = []

    # ---- 节点 ----
    def add(self, node: "Node") -> None:
        self.nodes[node.name] = node
        node.bus = self

    # ---- 事件 ----
    def at(self, t: float, fn) -> None:
        """在 t 时刻执行回调（定时器优先于同刻帧）。"""
        self._seq += 1
        heapq.heappush(self._q, (t, -1, self._seq, "timer", fn))

    def next_event_time(self) -> float | None:
        return self._q[0][0] if self._q else None

    def run_until(self, t_end: float, stop=None) -> None:
        while self._q:
            t, prio, seq, kind, payload = self._q[0]
            if t > t_end:
                break
            heapq.heappop(self._q)
            self.now = max(self.now, t)
            if kind == "timer":
                payload()
            else:
                self._transmit(payload)
            if stop is not None and stop():
                return
        self.now = max(self.now, t_end)

    def _transmit(self, f: Frame) -> None:
        dur = bits_on_wire(len(f.data)) / self.bitrate
        start = max(f.t, self._bus_free_at)
        f.t_bus = start
        self._bus_free_at = start + dur
        wait = start - f.t
        self.stats.frames += 1
        self.stats.bits += bits_on_wire(len(f.data))
        self.stats.by_type[f.cid.type] = self.stats.by_type.get(f.cid.type, 0) + 1
        self.stats.total_wait_s += wait
        self.stats.max_wait_s = max(self.stats.max_wait_s, wait)
        self.trace.append(f)
        if self.verbose:
            self._log.append(str(f))
        # 传播 + 接收：在帧结束时刻投递
        done = start + dur
        for name, node in self.nodes.items():
            if name == f.tx:
                continue
            self.at(done, lambda n=node, fr=f: n.on_frame(fr))

    def send(self, f: Frame) -> None:
        self._seq += 1
        f.t = self.now if f.t == 0 else f.t
        heapq.heappush(self._q, (f.t, f.raw_id, self._seq, "frame", f))

    def state_str(self) -> str:
        return f"t={self.now*1000:.3f}ms 帧数={self.stats.frames} 负载={self.stats.load(self.bitrate, max(self.now, 1e-9))*100:.1f}%"


class Node:
    name = "node"

    def __init__(self, info: str = "") -> None:
        self.bus: Bus | None = None
        self.info = info

    def send_raw(self, cid, payload: bytes) -> None:
        assert self.bus is not None
        self.bus.send(Frame(cid=cid, data=payload, t=self.bus.now, tx=self.name))

    def on_frame(self, f: Frame) -> None:  # pragma: no cover - 抽象
        raise NotImplementedError
