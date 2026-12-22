# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
"""服务层 SVC（§7.4）：请求 `CUR | IDX_HI | IDX_LO | SUBIDX | DATA`，应答 `CUR|0x80 ...`。"""
from __future__ import annotations

SVC_READ = 0x01
SVC_WRITE = 0x02
SVC_WRITE_VERIFY = 0x03
SVC_READ_DESC = 0x04
SVC_ACK_EVENT = 0x05
SVC_SET_RATE = 0x06
SVC_GET_STATUS = 0x07
SVC_ENTER_BOOT = 0x08
SVC_BLOCK_READ = 0x09
SVC_BLOCK_WRITE = 0x0A
SVC_ABORT = 0x0B

SVC_NAME = {
    SVC_READ: "Read",
    SVC_WRITE: "Write",
    SVC_WRITE_VERIFY: "WriteVerify",
    SVC_READ_DESC: "ReadDesc",
    SVC_ACK_EVENT: "AckEvent",
    SVC_SET_RATE: "SetRate",
    SVC_GET_STATUS: "GetStatus",
    SVC_ENTER_BOOT: "EnterBoot",
    SVC_BLOCK_READ: "BlockRead",
    SVC_BLOCK_WRITE: "BlockWrite",
    SVC_ABORT: "Abort",
}

NRC_OK = 0x00
NRC_UNSUPPORTED = 0x01
NRC_NO_OBJECT = 0x02
NRC_NO_PERMISSION = 0x03
NRC_RANGE = 0x04
NRC_STATE = 0x05
NRC_LENGTH = 0x06
NRC_BUSY = 0x07
NRC_CRC = 0x08
NRC_VERSION = 0x09
NRC_SESSION = 0x0A

NRC_NAME = {
    NRC_UNSUPPORTED: "不支持服务",
    NRC_NO_OBJECT: "对象不存在",
    NRC_NO_PERMISSION: "无权限",
    NRC_RANGE: "超范围",
    NRC_STATE: "状态不允许",
    NRC_LENGTH: "长度错",
    NRC_BUSY: "忙",
    NRC_CRC: "CRC 错",
    NRC_VERSION: "版本不匹配",
    NRC_SESSION: "会话过期",
}

# 强制对象（§7.1）
OD_UID = 0x0001
OD_VENDOR = 0x0002
OD_MODEL = 0x0003
OD_HWREV = 0x0004
OD_FWREV = 0x0005
OD_CLASS = 0x0006
OD_PROFILE_VER = 0x0007
OD_CAPABILITY = 0x0008
OD_NODE_ID = 0x000A
OD_DEV_STATE = 0x0010
OD_ERROR_CODE = 0x0011
OD_BUS_ERR = 0x0013
OD_BOARD_TEMP = 0x0014
OD_MEAS_CURRENT = 0x0015
OD_ENABLE = 0x1000
OD_PEAK_WINDOW = 0x2005
# 运行参数（各 Profile 定义，0x2000 段；详细语义见 §7.3）
OD_TARGET_TEMP = 0x2002      # int32，0.001 ℃，20000..90000
OD_TARGET_POS = 0x2001       # int32，µm，0..40000
OD_REQ_POWER = 0x2003        # u8，0..100 %


class SvcError(Exception):
    def __init__(self, nrc: int) -> None:
        super().__init__(NRC_NAME.get(nrc, f"NRC 0x{nrc:02X}"))
        self.nrc = nrc


def req(cur: int, index: int, sub: int = 0, data: bytes = b"") -> bytes:
    if len(data) > 0xFFFF:
        raise SvcError(NRC_LENGTH)
    return bytes([cur, (index >> 8) & 0xFF, index & 0xFF, sub & 0xFF]) + data


def parse_req(payload: bytes) -> tuple[int, int, int, bytes]:
    if len(payload) < 4:
        raise SvcError(NRC_LENGTH)
    return payload[0], (payload[1] << 8) | payload[2], payload[3], payload[4:]


def pos_resp(cur: int, data: bytes = b"") -> bytes:
    return bytes([cur | 0x80]) + data


def neg_resp(cur: int, nrc: int) -> bytes:
    return bytes([cur | 0x80, nrc])


def is_negative(payload: bytes) -> bool:
    return len(payload) == 2 and (payload[0] & 0x80) != 0


def nrc_of(payload: bytes) -> int:
    return payload[1] if is_negative(payload) else NRC_OK
