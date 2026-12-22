# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
"""CRC —— CRC8(SAE J1850, 安全层用) 与 CRC32(升级块用)。

CRC8: poly=0x1D, init=0xFF, refin=False, refout=False, xorout=0xFF  (与 SAE J1850 一致)
CRC32: 标准 IEEE 802.3（zlib.crc32），与 STM32 硬件 CRC 单元的默认多项式一致。
"""
from __future__ import annotations

import zlib

_POLY = 0x1D


def _build_table() -> list[int]:
    table = []
    for i in range(256):
        c = i
        for _ in range(8):
            c = ((c << 1) ^ _POLY) & 0xFF if (c & 0x80) else ((c << 1) & 0xFF)
        table.append(c)
    return table


_TABLE = _build_table()


def crc8(data: bytes, init: int = 0xFF) -> int:
    """SAE J1850 CRC8。"""
    crc = init
    for b in data:
        crc = _TABLE[crc ^ b]
    return crc ^ 0xFF


def crc32(data: bytes) -> int:
    return zlib.crc32(data) & 0xFFFFFFFF
