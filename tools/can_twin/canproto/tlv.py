# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
"""TLV 描述符（§7.2）：TAG(1) + LEN(1) + VALUE(LEN)，未知 TAG 必须忽略。"""
from __future__ import annotations

TAG_VENDOR = 0x01
TAG_MODEL = 0x02
TAG_DISPLAY_NAME = 0x03
TAG_HW_FW = 0x04
TAG_CLASS_PROFILE = 0x05
TAG_CAPABILITY = 0x06
TAG_PDATA_LAYOUT = 0x10
TAG_SAMPLE_RATE = 0x11
TAG_PARAM_LIST = 0x12
TAG_SAFETY_DECL = 0x20
TAG_REQUIRED_SVC = 0x21
TAG_POWER_PROFILE = 0x30
TAG_CALIB_INFO = 0x40

TAG_NAME = {
    TAG_VENDOR: "VendorID",
    TAG_MODEL: "Model",
    TAG_DISPLAY_NAME: "DisplayName",
    TAG_HW_FW: "HwRev/FwRev",
    TAG_CLASS_PROFILE: "Class+Profile",
    TAG_CAPABILITY: "Capability",
    TAG_PDATA_LAYOUT: "PdataLayout",
    TAG_SAMPLE_RATE: "SampleRate",
    TAG_PARAM_LIST: "ParamList",
    TAG_SAFETY_DECL: "SafetyDecl",
    TAG_REQUIRED_SVC: "RequiredSvc",
    TAG_POWER_PROFILE: "PowerProfile",
    TAG_CALIB_INFO: "CalibInfo",
}

MAX_DESC_LEN = 1024

# 供电来源（PowerProfile bit7-6，见 §4.3.1）
PWR_SRC_BUS = 0
PWR_SRC_SELF = 1
PWR_SRC_MIXED = 2


class TlvError(ValueError):
    pass


def encode(items: list[tuple[int, bytes]]) -> bytes:
    out = bytearray()
    for tag, val in items:
        if not 0 <= tag <= 0xFF:
            raise TlvError(f"TAG 越界: {tag}")
        if len(val) > 0xFF:
            raise TlvError(f"VALUE 过长: tag 0x{tag:02X} len {len(val)}")
        out += bytes([tag, len(val)]) + val
    if len(out) > MAX_DESC_LEN:
        raise TlvError(f"描述符超 1024 B: {len(out)}")
    return bytes(out)


def decode(buf: bytes) -> list[tuple[int, bytes]]:
    items: list[tuple[int, bytes]] = []
    i = 0
    while i < len(buf):
        if i + 2 > len(buf):
            raise TlvError(f"TLV 头被截断 @ {i}")
        tag, ln = buf[i], buf[i + 1]
        i += 2
        if i + ln > len(buf):
            raise TlvError(f"TLV 值被截断: tag 0x{tag:02X} 需要 {ln} 剩 {len(buf)-i}")
        items.append((tag, buf[i:i + ln]))
        i += ln
    return items


def as_dict(buf: bytes) -> dict[int, bytes]:
    """未知 TAG 原样保留，调用方按需忽略（不报错）。"""
    return {tag: val for tag, val in decode(buf)}


def power_profile(steady_ma: int, peak_ma: int, peak_ms: int, inrush_a10: int, src: int) -> bytes:
    """0x30：稳态/峰值/峰值时长/上电冲击 + bit7-6 供电来源。"""
    if not 0 <= src <= 3:
        raise TlvError("供电来源只能是 2 位")
    return (
        steady_ma.to_bytes(2, "little")
        + peak_ma.to_bytes(2, "little")
        + peak_ms.to_bytes(2, "little")
        + bytes([inrush_a10 & 0x3F])
        + bytes([(src & 0x03) << 6])
    )


def parse_power_profile(val: bytes) -> dict:
    if len(val) != 8:
        raise TlvError(f"PowerProfile 应为 8 B，实际 {len(val)}")
    return {
        "steady_ma": int.from_bytes(val[0:2], "little"),
        "peak_ma": int.from_bytes(val[2:4], "little"),
        "peak_ms": int.from_bytes(val[4:6], "little"),
        "inrush_a10": val[6] & 0x3F,
        "src": (val[7] >> 6) & 0x03,
    }
