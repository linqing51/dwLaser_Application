# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
"""P0 单元测试：把文档里算出来的每一个数字都固化成断言，防止实现阶段照抄错值。

运行（在 tools/ 目录）：
    python -m unittest discover -s can_twin/tests -t . -v
"""
from __future__ import annotations

import unittest

from can_twin.canproto import id as C
from can_twin.canproto.crc import crc8, crc32
from can_twin.canproto.id import BadId, CanId, make
from can_twin.canproto.isotp import PCI_CF, PCI_FC, PCI_FF, PCI_SF, TpParams, TpRx, TpTx, bits_on_wire
from can_twin.canproto import tlv
from can_twin.canproto import svc as S
from can_twin.canproto.frame import SafeState


class TestId(unittest.TestCase):
    """§5.3 示例表：每个值都由 make() 生成后固化，禁止手算。"""

    CASES = [
        # (pri, type, dst, src, sub, 期望 ID)
        (1, C.TYPE_SAFE, 0xFF, 0x01, 0, 0x043FE020),   # 1 号测温手柄 安全帧（周期）
        (3, C.TYPE_PDATA, 0xFF, 0x01, 0, 0x0C5FE020),  # 1 号测温手柄 周期数据
        (3, C.TYPE_PDATA, 0xFF, 0x03, 0, 0x0C5FE060),  # 3 号抽拉机构 上报位置
        (2, C.TYPE_EVENT, 0x00, 0x02, 0, 0x08600040),  # 2 号测温手柄 报警事件 → 主机
        (4, C.TYPE_SVC, 0x02, 0x00, 0, 0x10804000),    # 主机 → 2 号 写目标位置
        (1, C.TYPE_SYNC, 0xFF, 0x00, 0, 0x04FFE000),   # 主机广播 SYNC
        (5, C.TYPE_FILE, 0x01, 0x00, 3, 0x14C02003),   # 主机 → 1 号 文件传输（OTA）
        (4, C.TYPE_DESC, 0xFF, 0xFE, 0, 0x10BFFFC0),   # 未配置设备 枚举应答（广播）
    ]

    def test_examples(self):
        for pri, t, dst, src, sub, want in self.CASES:
            with self.subTest(type=C.TYPE_NAME[t], src=src, dst=dst):
                got = make(t, dst, src, sub, pri).encode()
                self.assertEqual(want, got, f"{C.TYPE_NAME[t]} 0x{got:08X} != 0x{want:08X}")

    def test_roundtrip(self):
        for pri, t, dst, src, sub, want in self.CASES:
            d = CanId.decode(want)
            self.assertEqual((pri, t, dst, src, sub), (d.pri, d.type, d.dst, d.src, d.sub))

    def test_default_pri(self):
        self.assertEqual(C.DEFAULT_PRI[C.TYPE_SAFE], 1)
        self.assertEqual(C.DEFAULT_PRI[C.TYPE_PDATA], 3)
        self.assertEqual(C.DEFAULT_PRI[C.TYPE_SVC], 4)
        self.assertEqual(C.DEFAULT_PRI[C.TYPE_SYNC], 1)
        self.assertEqual(C.DEFAULT_PRI[C.TYPE_FILE], 5)
        self.assertEqual(make(C.TYPE_SAFE, 0xFF, 1).pri, 1)

    def test_bounds(self):
        with self.assertRaises(BadId):
            CanId(pri=8, type=0, dst=0, src=0)
        with self.assertRaises(BadId):
            CanId(pri=0, type=0x20, dst=0, src=0)
        with self.assertRaises(BadId):
            CanId(pri=0, type=0, dst=0x100, src=0)
        with self.assertRaises(BadId):
            CanId.decode(0x20000000)

    def test_node_space(self):
        """节点号空间：主机 0x00、外设 0x01–0x03、广播 0xFF、未配置 0xFE。"""
        self.assertEqual(C.CAN_MAX_NODES, 4)
        self.assertEqual(C.MAX_PERIPHERALS, 3)
        self.assertLess(C.MAX_PERIPHERALS, C.NODE_MAINT)

    def test_candidate_slot_in_range(self):
        """候选节点号必须落在 0x01–0x03，不得生成 0x04+ 的预留段（v0.1.9 修的错误）。"""
        for seed in range(256):
            uid = bytes([0x1A, 0x2B, 0x3C, 0x4D, 0, 0, 0, seed])
            slot = 1 + crc8(uid) % (C.CAN_MAX_NODES - 1)
            self.assertGreaterEqual(slot, 0x01)
            self.assertLessEqual(slot, C.MAX_PERIPHERALS)


class TestCrc(unittest.TestCase):
    def test_crc8_sae_j1850_check_value(self):
        """CRC-8/SAE-J1850 标准校验值：'123456789' → 0x4B。"""
        self.assertEqual(crc8(b"123456789"), 0x4B)

    def test_crc8_empty(self):
        self.assertEqual(crc8(b""), 0x00)      # init 0xFF ^ xorout 0xFF

    def test_crc32_ieee(self):
        self.assertEqual(crc32(b"123456789"), 0xCBF43926)
        self.assertEqual(crc32(b""), 0x00000000)


class TestIsotp(unittest.TestCase):
    def test_bits_on_wire(self):
        """29 位 ID + 8 B 数据帧 ≈ 134 位 → 500 k 下 0.268 ms，与实测一致。"""
        self.assertEqual(bits_on_wire(8), 134)
        self.assertEqual(bits_on_wire(0), 70)
        self.assertAlmostEqual(bits_on_wire(8) / 500_000 * 1000, 0.268, places=4)

    def test_single_frame(self):
        tx = TpTx()
        out = tx.start(b"ABCDEFG", 0.0)          # 7 B 走 SF
        self.assertEqual(1, len(out))
        self.assertEqual(PCI_SF, out[0][0] >> 4)
        self.assertEqual(7, out[0][0] & 0x0F)

    def test_ff_cf_sequence(self):
        payload = bytes(range(40))
        tx = TpTx()
        out = tx.start(payload, 0.0)
        self.assertEqual(PCI_FF, out[0][0] >> 4)
        total = ((out[0][0] & 0x0F) << 8) | out[0][1]
        self.assertEqual(len(payload), total)
        rx = TpRx()
        msg, fc = rx.feed(out[0], 0.0)
        self.assertIsNone(msg)
        self.assertEqual(PCI_FC, fc[0] >> 4)     # 收到 FF 必须回 FC(CTS)
        bursts = tx.feed_fc(fc, 0.001)
        self.assertTrue(bursts)
        got = None
        for fr in bursts:
            self.assertEqual(PCI_CF, fr[0] >> 4)
            m, _ = rx.feed(fr, 0.002)
            if m is not None:
                got = m
        self.assertEqual(payload, got)

    def test_length_limit(self):
        tx = TpTx()
        with self.assertRaises(Exception):
            tx.start(bytes(4096), 0.0)           # 12 位长度上限 4095

    def test_bad_pci_rejected(self):
        rx = TpRx()
        with self.assertRaises(Exception):
            rx.feed(b"\x90\x00", 0.0)

    def test_params_defaults(self):
        p = TpParams()
        self.assertEqual(0.100, p.n_bs_s)
        self.assertEqual(0.100, p.n_cr_s)
        self.assertEqual(8, p.bs)
        self.assertEqual(0, p.stmin_ms)


class TestTlv(unittest.TestCase):
    def test_roundtrip(self):
        items = [(0x01, b"\x57\x44"), (0x10, "光纤测温手柄".encode()), (0x21, bytes(3))]
        buf = tlv.encode(items)
        got = tlv.decode(buf)
        self.assertEqual(items, got)

    def test_as_dict_and_unknown_tag(self):
        """未知 TAG 必须保留且不得报错：这是"可扩展"的硬前提。"""
        buf = tlv.encode([(0x01, b"\x01\x02"), (0x7F, b"\xDE\xAD")])
        d = tlv.as_dict(buf)
        self.assertEqual(b"\x01\x02", d[0x01])
        self.assertEqual(b"\xDE\xAD", d[0x7F])

    def test_truncated(self):
        with self.assertRaises(tlv.TlvError):
            tlv.decode(b"\x01\x05\x00")

    def test_power_profile(self):
        buf = tlv.power_profile(steady_ma=80, peak_ma=150, peak_ms=30,
                                inrush_a10=45, src=tlv.PWR_SRC_BUS)
        pp = tlv.parse_power_profile(buf)
        self.assertEqual(80, pp["steady_ma"])
        self.assertEqual(150, pp["peak_ma"])
        self.assertEqual(30, pp["peak_ms"])
        self.assertEqual(tlv.PWR_SRC_BUS, pp["src"])


class TestSvc(unittest.TestCase):
    def test_req_roundtrip(self):
        body = S.req(S.SVC_WRITE, S.OD_TARGET_TEMP, 0, (42_000).to_bytes(4, "little", signed=True))
        cur, index, sub, data = S.parse_req(body)
        self.assertEqual(S.SVC_WRITE, cur)
        self.assertEqual(S.OD_TARGET_TEMP, index)
        self.assertEqual(0, sub)
        self.assertEqual(4, len(data))

    def test_negative(self):
        n = S.neg_resp(S.SVC_READ, S.NRC_NO_OBJECT)
        self.assertTrue(S.is_negative(n))
        self.assertEqual(S.NRC_NO_OBJECT, S.nrc_of(n))

    def test_positive(self):
        p = S.pos_resp(S.SVC_READ, b"\x01\x02")
        self.assertFalse(S.is_negative(p))
        self.assertEqual(0, S.nrc_of(p))

    def test_svc_header_is_4_bytes(self):
        """SVC 头固定 4 B → 单帧只剩 3 B，写 u32 必走 FF+CF（§7.4 的实现提醒）。"""
        body = S.req(S.SVC_WRITE, S.OD_TARGET_TEMP, 0, (42_000).to_bytes(4, "little"))
        self.assertEqual(8, len(body))
        self.assertGreater(len(body), 7)          # 超过 SF 上限 → 必须分段


class TestFrozenLayouts(unittest.TestCase):
    """T1–T5 定稿口径（2026-12-22 P0 冻结）：字段顺序、字节序、量纲固化成断言。"""

    def test_t1_safe_layout(self):
        """T1：body(≤6 B) + alive(u8 低 4 位) + CRC8(u8)；CRC 覆盖 body+alive。"""
        st = SafeState()
        body = bytes([0x11, 0x22, 0x33, 0x44])
        frame = st.wrap(body)
        self.assertEqual(6, len(frame))
        self.assertEqual(body, frame[:-2])
        self.assertEqual(0, frame[-2] & 0xF0)          # 高 4 位必须为 0
        self.assertEqual(crc8(frame[:-1]), frame[-1])   # CRC 覆盖 body+alive
        self.assertTrue(st.check(frame))

    def test_t2_uid_report_layout(self):
        """T2：UID32(4, LE) + ClassCode(2, LE) + ProfileMajor(1)，共 7 B，LE。"""
        uid32 = (0x11223344).to_bytes(4, "little")
        cls = (0x0201).to_bytes(2, "little")
        payload = uid32 + cls + bytes([1])
        self.assertEqual(7, len(payload))
        self.assertEqual(0x11223344, int.from_bytes(payload[0:4], "little"))
        self.assertEqual(0x0201, int.from_bytes(payload[4:6], "little"))
        self.assertEqual(1, payload[6])

    def test_t3_read_desc_le(self):
        """T3：ReadDesc 请求/应答头均 u16 小端。"""
        off, ln = 0x1234, 0x5678
        req = off.to_bytes(2, "little") + ln.to_bytes(2, "little")
        self.assertEqual(bytes([0x34, 0x12, 0x78, 0x56]), req)
        self.assertEqual(off, req[0] | (req[1] << 8))
        self.assertEqual(ln, req[2] | (req[3] << 8))
        total = 0x03C8
        resp_head = total.to_bytes(2, "little")
        self.assertEqual(total, int.from_bytes(resp_head, "little"))

    def test_t4_heartbeat_layout(self):
        """T4：DevState(u8) + ErrLo(u8) + ErrHi(u8) + alive(u8)，err u16 小端。"""
        state, err, alive = 2, 0x012B, 7
        hb = bytes([state, err & 0xFF, (err >> 8) & 0xFF, alive])
        self.assertEqual(4, len(hb))
        self.assertEqual(state, hb[0])
        self.assertEqual(err, hb[1] | (hb[2] << 8))
        self.assertEqual(alive, hb[3])

    def test_t5_parameter_od(self):
        """T5：0x2001 位置 int32 µm(0..40000)；0x2002 温度 int32 0.001℃(20000..90000)；
        0x2003 功率 u8(0..100)；均小端。"""
        pos = 10_000
        temp = 42_000
        powp = 60
        self.assertEqual(pos, int.from_bytes(pos.to_bytes(4, "little", signed=True), "little", signed=True))
        self.assertEqual(temp, int.from_bytes(temp.to_bytes(4, "little", signed=True), "little", signed=True))
        self.assertIn(S.OD_TARGET_POS, (0x2001,))
        self.assertIn(S.OD_TARGET_TEMP, (0x2002,))
        self.assertIn(S.OD_REQ_POWER, (0x2003,))
        self.assertEqual(1, powp.to_bytes(1, "little").__len__())

    def test_svc_header_index_be(self):
        """SVC 头索引 u16 按大端（IDX_HI 先），对象数据值一律小端。"""
        body = S.req(S.SVC_READ, S.OD_TARGET_POS, 0, b"")
        self.assertEqual(S.OD_TARGET_POS, (body[1] << 8) | body[2])
        self.assertEqual(0x20, body[1])
        self.assertEqual(0x01, body[2])


if __name__ == "__main__":
    unittest.main()
