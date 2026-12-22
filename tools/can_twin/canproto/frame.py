# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
"""帧结构与安全层封装（alive counter + CRC8）。

安全层约定（§5.2 / §8.1，T1 已于 2026-12-22 P0 定稿）：
SAFE 帧载荷 = `body(≤6 B) + alive(u8, 低 4 位 0..15 循环, 高 4 位必须为 0) + CRC8(u8)`；
CRC8(SAE J1850) 覆盖 body + alive（除 CRC 字节外的全部应用载荷），不含 CAN ID；
状态/错误位不进 SAFE 帧，走心跳 NMT 与 EVENT。
"""
from __future__ import annotations

from dataclasses import dataclass, field

from .crc import crc8
from .id import CanId

MAX_DLC = 8


@dataclass
class Frame:
    cid: CanId
    data: bytes
    t: float = 0.0
    tx: str = ""            # 发送方名字，仅调试用
    # 实际占用总线的时间点（由 Bus 填）
    t_bus: float = 0.0
    seq: int = 0

    def __post_init__(self) -> None:
        if len(self.data) > MAX_DLC:
            raise ValueError(f"DLC 超 8: {len(self.data)}")

    @property
    def raw_id(self) -> int:
        return self.cid.encode()

    def __str__(self) -> str:
        hexs = " ".join(f"{b:02X}" for b in self.data)
        return f"t={self.t*1000:8.3f}ms {self.cid} [{hexs}]"


@dataclass
class SafeState:
    """一台设备/一条 SAFE 流的安全层状态。"""
    alive: int = 0
    dropped: int = 0
    _last: int = -1

    def wrap(self, body: bytes) -> bytes:
        assert len(body) <= 6, "SAFE 帧体最多 6 B（8 - alive - crc）"
        payload = bytes(body) + bytes([self.alive & 0x0F])
        payload += bytes([crc8(payload)])
        self.alive = (self.alive + 1) & 0x0F
        return payload

    def check(self, payload: bytes) -> bool:
        """校验 CRC 与 alive 连续性；返回是否可信。"""
        if len(payload) < 2:
            return False
        body, alive, crc = payload[:-2], payload[-2] & 0x0F, payload[-1]
        if crc8(payload[:-1]) != crc:
            self.dropped += 1
            return False
        if self._last >= 0:
            expect = (self._last + 1) & 0x0F
            if alive != expect:
                # 跳变 = 丢帧；允许但计数（连续跳 >2 视为不可信，由超时逻辑兜底）
                self.dropped += (alive - self._last) & 0x0F
        self._last = alive
        return True
