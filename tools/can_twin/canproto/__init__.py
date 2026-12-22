# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
"""can_twin.canproto —— CAN 外设总线协议 P0 参考实现（PC 侧）。

与《MCU_Application/Doc/CAN外设总线协议设计方案_v0.1.md》章节对应：
  id.py       §5   29 位 ID
  isotp.py    §6   ISO-TP 子集
  svc.py      §7.4 服务集
  tlv.py      §7.2 描述符
  profiles.py §7.3 / §4.2.1 设备类与能力位
  frame.py    §5.2 帧结构与安全层
"""
from . import crc, frame, id, isotp, profiles, svc, tlv  # noqa: F401
