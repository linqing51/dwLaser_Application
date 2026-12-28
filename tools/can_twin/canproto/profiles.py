# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
"""设备类 Profile 与能力位（§7.3 / §4.2.1）。"""
from __future__ import annotations

from dataclasses import dataclass

CLASS_TEMP_HANDLE = 0x0101
CLASS_PULLER = 0x0201
CLASS_FOCUS_HEAD = 0x0301

# 能力位（§4.2.1，位号固定不再挪动）
CAP_TEMP_MEASURE = 1 << 0
CAP_TEMP_CLOSED_LOOP = 1 << 1
CAP_PULLER_AXIS = 1 << 2
CAP_PULLER_POS_FB = 1 << 3
CAP_HANDLE_INPUT = 1 << 4
CAP_FOCUS_AIM = 1 << 5

CAP_NAME = {
    CAP_TEMP_MEASURE: "TEMP_MEASURE",
    CAP_TEMP_CLOSED_LOOP: "TEMP_CLOSED_LOOP",
    CAP_PULLER_AXIS: "PULLER_AXIS",
    CAP_PULLER_POS_FB: "PULLER_POS_FB",
    CAP_HANDLE_INPUT: "HANDLE_INPUT",
    CAP_FOCUS_AIM: "FOCUS_AIM",
}


def cap_names(bits: int) -> list[str]:
    return [name for bit, name in sorted(CAP_NAME.items()) if bits & bit]


@dataclass(frozen=True)
class Profile:
    class_code: int
    name: str
    pdata_len: int          # 周期/事件帧载荷长度
    period_ms: int          # 0 = 纯事件
    safe: bool              # 是否带安全层（alive+crc）
    capability: int
    steady_ma: int
    peak_ma: int
    peak_ms: int

    @property
    def period_s(self) -> float:
        return self.period_ms / 1000.0


PROFILES: dict[int, Profile] = {
    CLASS_TEMP_HANDLE: Profile(
        class_code=CLASS_TEMP_HANDLE,
        name="光纤测温手柄",
        pdata_len=8,
        period_ms=100,      # 2026-12-28 所有者裁决: 温度非瞬态量, 100 ms(10 Hz) 足够
        safe=True,
        capability=CAP_TEMP_MEASURE | CAP_TEMP_CLOSED_LOOP,
        steady_ma=80,
        peak_ma=150,
        peak_ms=0,
    ),
    CLASS_PULLER: Profile(
        class_code=CLASS_PULLER,
        name="光纤抽拉机构",
        pdata_len=8,
        period_ms=5,
        safe=True,
        capability=CAP_PULLER_AXIS | CAP_PULLER_POS_FB,
        steady_ma=200,
        peak_ma=900,
        peak_ms=300,
    ),
    CLASS_FOCUS_HEAD: Profile(
        class_code=CLASS_FOCUS_HEAD,
        name="理疗聚焦头",
        pdata_len=5,
        period_ms=100,     # 事件立即发 + 100 Hz 保底刷新
        safe=True,
        capability=CAP_HANDLE_INPUT | CAP_FOCUS_AIM,
        steady_ma=60,
        peak_ma=100,
        peak_ms=0,
    ),
}

# 超时矩阵（§8.2；2026-12-28 测温周期 100 ms 后按 3 帧/6 帧换算为 300/600 ms）
TIMEOUT_WARN_S = {
    CLASS_TEMP_HANDLE: 0.300,   # 3 帧
    CLASS_PULLER: 0.050,
    CLASS_FOCUS_HEAD: 0.050,
}
TIMEOUT_SAFE_S = {
    CLASS_TEMP_HANDLE: 0.600,   # 6 帧 → 禁止出光（>600 ms 锁存）
    CLASS_PULLER: 0.050,        # → 停止抽拉
    CLASS_FOCUS_HEAD: 0.050,    # → 忽略请求
}
HEARTBEAT_TIMEOUT_S = 0.300
