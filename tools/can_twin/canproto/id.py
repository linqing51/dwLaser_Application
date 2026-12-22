# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
"""29 位扩展 ID 编解码 —— 严格按《CAN外设总线协议设计方案》§5。

位域: PRI(3) | TYPE(5) | DST(8) | SRC(8) | SUB(5)   [bit28..bit0]
ID = (PRI<<26) | (TYPE<<21) | (DST<<13) | (SRC<<5) | SUB
"""
from __future__ import annotations

from dataclasses import dataclass

# ---- TYPE (§5.2) ----
TYPE_NMT = 0x00
TYPE_SAFE = 0x01
TYPE_PDATA = 0x02
TYPE_EVENT = 0x03
TYPE_SVC = 0x04
TYPE_DESC = 0x05
TYPE_FILE = 0x06
TYPE_SYNC = 0x07
TYPE_DIAG = 0x08

DEFAULT_PRI = {
    TYPE_NMT: 2,
    TYPE_SAFE: 1,
    TYPE_PDATA: 3,
    TYPE_EVENT: 2,
    TYPE_SVC: 4,
    TYPE_DESC: 4,
    TYPE_FILE: 5,
    TYPE_SYNC: 1,
    TYPE_DIAG: 5,
}

TYPE_NAME = {
    TYPE_NMT: "NMT",
    TYPE_SAFE: "SAFE",
    TYPE_PDATA: "PDATA",
    TYPE_EVENT: "EVENT",
    TYPE_SVC: "SVC",
    TYPE_DESC: "DESC",
    TYPE_FILE: "FILE",
    TYPE_SYNC: "SYNC",
    TYPE_DIAG: "DIAG",
}

# ---- 节点号 (§5.5) ----
NODE_HOST = 0x00
NODE_BROADCAST = 0xFF
NODE_UNCONFIG = 0xFE
NODE_MAINT = 0x7E
CAN_MAX_NODES = 4          # 含主机：主机 + 最多 3 台外设
MAX_PERIPHERALS = CAN_MAX_NODES - 1

PRI_EVENT = 0              # 紧急事件帧用的最高优先


class BadId(ValueError):
    """字段越界或 ID 超 29 位。"""


@dataclass(frozen=True)
class CanId:
    pri: int
    type: int
    dst: int
    src: int
    sub: int = 0

    def __post_init__(self) -> None:
        if not 0 <= self.pri <= 7:
            raise BadId(f"PRI 越界: {self.pri}")
        if not 0 <= self.type <= 0x1F:
            raise BadId(f"TYPE 越界: {self.type}")
        if not 0 <= self.dst <= 0xFF:
            raise BadId(f"DST 越界: {self.dst}")
        if not 0 <= self.src <= 0xFF:
            raise BadId(f"SRC 越界: {self.src}")
        if not 0 <= self.sub <= 0x1F:
            raise BadId(f"SUB 越界: {self.sub}")

    def encode(self) -> int:
        raw = (self.pri << 26) | (self.type << 21) | (self.dst << 13) | (self.src << 5) | self.sub
        if raw > 0x1FFFFFFF:
            raise BadId(f"超出 29 位: 0x{raw:X}")
        return raw

    @classmethod
    def decode(cls, raw: int) -> "CanId":
        if not 0 <= raw <= 0x1FFFFFFF:
            raise BadId(f"不是 29 位扩展 ID: 0x{raw:X}")
        return cls(
            pri=(raw >> 26) & 0x07,
            type=(raw >> 21) & 0x1F,
            dst=(raw >> 13) & 0xFF,
            src=(raw >> 5) & 0xFF,
            sub=raw & 0x1F,
        )

    def is_broadcast(self) -> bool:
        return self.dst == NODE_BROADCAST

    def __str__(self) -> str:
        return (
            f"{TYPE_NAME.get(self.type, f'0x{self.type:02X}')}"
            f" P{self.pri} {self.src:#04x}->{self.dst:#04x}"
            + (f".{self.sub}" if self.sub else "")
        )


def make(type_: int, dst: int, src: int, sub: int = 0, pri: int | None = None) -> CanId:
    """按 TYPE 取默认 PRI 构造（安全帧/事件可显式覆盖）。"""
    if pri is None:
        pri = DEFAULT_PRI.get(type_, 4)
    return CanId(pri=pri, type=type_, dst=dst, src=src, sub=sub)


def encode(type_: int, dst: int, src: int, sub: int = 0, pri: int | None = None) -> int:
    return make(type_, dst, src, sub, pri).encode()
