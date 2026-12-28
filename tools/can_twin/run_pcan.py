# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
"""P1 阶段主机侧工具：用 PCAN-USB 与 G5 真总线对打（协议 §12 测试矩阵的"USB-CAN 实物对打"）。

三种用法（在仓库 tools 目录下执行，python 需 3.8+，零第三方依赖）：
  python -m can_twin.run_pcan info
      打印通道状态/硬件名/固件版本/当前波特率，确认 PCAN-USB 在位且为 500 kbps。

  python -m can_twin.run_pcan monitor --seconds 10 [--listen-only]
      被动监听：把收到的扩展帧按 §5.1 五段 ID 解码，SVC 帧再拆 §6 单帧 + §7.4 服务头。
      --listen-only 置 PCAN_LISTEN_ONLY（不回 ACK），用于"只看不插话"的初始接线确认。

  python -m can_twin.run_pcan device --node 1 --seconds 60
      单台 ping 模式假外设：按 §7.4 回应 SVC Read（UID/ClassCode/Capability/ProfileMajor），
      并按 §7.6 周期发 NMT 心跳。G5 侧用 `can_bus ping 1` 即可看到端到端往返。
      注意：该模式只做旧版单帧问答，不参与完整九步枚举，也不复核 8 B(u64) UID。
      完整九步对手盘用 `periph`（见下），其 0x0001 按 §7.1 u64 8 B 应答。

分工提醒：G5 固件侧 `can_bus`（sPlcPort/sPlcCanBus.c）是"设备作主机"的正式 CLI；
本脚本是主机 PC 侧的临时对手盘，用于 P1 打通举证，不替代固件功能。
"""
from __future__ import annotations

import argparse
import sys
import time

if __package__ in (None, ""):                     # 支持 `python run_pcan.py`
    import os
    sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from can_twin import pcan
from can_twin.canproto import frame
from can_twin.canproto import id as cid
from can_twin.canproto import isotp, svc, tlv
from can_twin.canproto.crc import crc8

PCI_SF = isotp.PCI_SF
PCI_FC = isotp.PCI_FC


def fmt_frame(fr: pcan.PcanFrame) -> str:
    if not fr.extended:
        return f"t={fr.t*1000:9.3f}ms 标准/状态帧 id=0x{fr.raw_id:03X} [{fr.data.hex(' ').upper()}]"
    ci = cid.CanId.decode(fr.raw_id)
    head = (f"t={fr.t*1000:9.3f}ms id=0x{fr.raw_id:08X} {str(ci):28s} "
            f"dlc={len(fr.data)} [{fr.data.hex(' ').upper()}]")
    extra = ""
    if fr.data and ci.type == cid.TYPE_SVC and (fr.data[0] >> 4) == PCI_SF:
        n = fr.data[0] & 0x0F
        payload = fr.data[1:1 + n]
        if len(payload) >= 4:
            cur, index, sub, data = svc.parse_req(payload)
            if cur & 0x80:
                name = "应答" + svc.SVC_NAME.get(cur & 0x7F, f"0x{cur & 0x7F:02X}")
                extra = f" | {name}"
                if svc.is_negative(payload):
                    extra += f" NRC=0x{payload[1]:02X}({svc.NRC_NAME.get(payload[1], '?')})"
                else:
                    extra += f" data={payload[1:].hex(' ').upper()}"
            else:
                name = svc.SVC_NAME.get(cur, f"0x{cur:02X}")
                extra = f" | 请求 {name} idx=0x{index:04X} sub={sub} data={data.hex(' ').upper()}"
    elif fr.data and ci.type == cid.TYPE_NMT:
        extra = f" | NMT 载荷 {fr.data.hex(' ').upper()}"
    return head + extra


def cmd_info(args: argparse.Namespace) -> int:
    with pcan.PcanChannel(listen_only=False) as ch:
        info = ch.info()
        print("PCAN 通道信息:")
        for k, v in info.items():
            print(f"  {k:16s} = {v}")
        st = ch.status()
        print(f"  {'status':16s} = {pcan.err_name(st)}")
    return 0


def cmd_monitor(args: argparse.Namespace) -> int:
    t_end = time.monotonic() + args.seconds
    n = 0
    with pcan.PcanChannel(listen_only=args.listen_only) as ch:
        print(f"监听中({args.seconds:.0f}s, listen_only={args.listen_only}, 500kbps)...")
        while time.monotonic() < t_end:
            fr = ch.recv(timeout=0.05)
            if fr is None:
                continue
            n += 1
            print(fmt_frame(fr))
        print(f"共收到 {n} 帧。")
    return 0


def _resp_payload(data: bytes) -> bytes:
    """§7.6 单帧应答：payload <= 7 才允许 SF。"""
    if len(data) > 7:
        raise ValueError(f"应答载荷 {len(data)} B 超单帧上限(7)")
    return bytes([(PCI_SF << 4) | len(data)]) + data


def cmd_device(args: argparse.Namespace) -> int:
    node = args.node
    uid = args.uid
    class_code = args.class_code
    cap = args.cap
    profile_major = args.profile_major

    # §7.1 强制对象里对打要用的四个。
    # 注意：ping 模式不走完整九步枚举，UID 保留 4 B(u32) 单帧旧口径，
    # 不做 8 B(u64) 交叉复核；完整九步对手盘见 _VirtDev / cmd_periph。
    objects: dict[int, bytes] = {
        svc.OD_UID: uid.to_bytes(4, "little"),
        svc.OD_CLASS: class_code.to_bytes(2, "little"),
        svc.OD_CAPABILITY: cap.to_bytes(4, "little"),
        svc.OD_PROFILE_VER: bytes([profile_major]),
    }

    stat = {"req": 0, "ans_ok": 0, "ans_neg": 0, "hb": 0, "other": 0}
    alive = 0
    t_hb = time.monotonic()
    t_end = time.monotonic() + args.seconds

    with pcan.PcanChannel() as ch:
        print(f"假外设上线: node={node} uid=0x{uid:08X} class=0x{class_code:04X} "
              f"cap=0x{cap:08X} hb={'off' if args.no_hb else f'{args.hb_ms}ms'} "
              f"({args.seconds:.0f}s)")
        while time.monotonic() < t_end:
            fr = ch.recv(timeout=0.02)

            if (not args.no_hb) and (time.monotonic() - t_hb >= args.hb_ms / 1000.0):
                t_hb = time.monotonic()
                # §7.6 心跳: NMT 4 B = DevState | ErrLo | ErrHi | alive
                payload = bytes([0x01, 0x00, 0x00, alive & 0x0F])
                rid = cid.encode(cid.TYPE_NMT, cid.NODE_BROADCAST, node)
                try:
                    ch.send(rid, payload)
                    stat["hb"] += 1
                except pcan.PcanError as exc:
                    print(f"  心跳发送失败: {exc}")

            if fr is None:
                continue
            if not fr.extended:
                stat["other"] += 1
                continue
            ci = cid.CanId.decode(fr.raw_id)
            if ci.type != cid.TYPE_SVC or ci.dst not in (node, cid.NODE_BROADCAST):
                stat["other"] += 1
                print(f"  [忽略] {fmt_frame(fr)}")
                continue
            if not fr.data or (fr.data[0] >> 4) != PCI_SF:
                print(f"  [忽略-非单帧] {fmt_frame(fr)}")
                continue

            n = fr.data[0] & 0x0F
            payload = fr.data[1:1 + n]
            try:
                cur, index, sub, data = svc.parse_req(payload)
            except svc.SvcError:
                print(f"  [忽略-载荷过短] {fmt_frame(fr)}")
                continue
            if cur & 0x80:
                continue                      # 别人的应答，不参与

            stat["req"] += 1
            name = svc.SVC_NAME.get(cur, f"0x{cur:02X}")
            print(f"  收到 {name} 请求 <- src={ci.src} idx=0x{index:04X} sub={sub} "
                  f"data={data.hex(' ').upper()}")

            if cur != svc.SVC_READ:
                body = svc.neg_resp(cur, svc.NRC_UNSUPPORTED)
                result = f"否定 NRC=0x{svc.NRC_UNSUPPORTED:02X}(不支持服务)"
                stat["ans_neg"] += 1
            elif index not in objects:
                body = svc.neg_resp(cur, svc.NRC_NO_OBJECT)
                result = f"否定 NRC=0x{svc.NRC_NO_OBJECT:02X}(无对象)"
                stat["ans_neg"] += 1
            else:
                body = svc.pos_resp(cur, objects[index])
                result = f"肯定 data={objects[index].hex(' ').upper()}"
                stat["ans_ok"] += 1

            frame = _resp_payload(body)
            rid = cid.encode(cid.TYPE_SVC, ci.src, node)
            try:
                ch.send(rid, frame)
            except pcan.PcanError as exc:
                print(f"  应答发送失败: {exc}")
                continue
            print(f"    应答 -> 0x{rid:08X} [{frame.hex(' ').upper()}] {result}")

        info = ch.info()
        st = ch.status()

    print("汇总: 请求 %d / 肯定 %d / 否定 %d / 心跳 %d / 其他 %d"
          % (stat["req"], stat["ans_ok"], stat["ans_neg"], stat["hb"], stat["other"]))
    print(f"通道尾状态: status={pcan.err_name(st)} hardware={info.get('hardware')} "
          f"bitrate={info.get('bitrate_info')}")
    return 0 if stat["ans_ok"] or stat["req"] == 0 else 1


def _slot_delay_s(uid: int) -> float:
    """§7.6 ②：未配置设备按 CRC8(UID32)&0x07 错开应答（每档 2 ms）。"""
    return (1 + (crc8(uid.to_bytes(4, "little")) & 0x07)) * 0.002


class _VirtDev:
    """一台假外设（§7.6 九步）：0xFE 起步 → 被分配节点 → 读描述符 → 参数 → 使能后才起心跳 + SAFE。"""

    def __init__(self, uid: int, class_code: int, cap: int, profile_major: int,
                 steady_ma: int = 380, peak_ma: int = 520, peak_ms: int = 200,
                 power_src: int = tlv.PWR_SRC_BUS, name: str = "G5-SIM",
                 desc_class: int | None = None) -> None:
        self.uid = uid & 0xFFFFFFFF
        self.class_code = class_code
        self.desc_class = class_code if desc_class is None else desc_class
        self.cap = cap
        self.profile_major = profile_major
        self.steady_ma = steady_ma
        self.peak_ma = peak_ma
        self.peak_ms = peak_ms
        self.power_src = power_src
        self.name = name
        self.node = cid.NODE_UNCONFIG
        self.tp = isotp.TpRx()
        self.tp_tx = isotp.TpTx()
        # §7.1 对象字典口径：UID=u64(8 B, LE)、ProfileVer=u16(2 B, LE)。
        # UID 高 32 位固定 0xA5A50000，低 32 位 = UID32；主机复核 0x0001 时
        # 低 4 字节须与 ReportUID 上报的 UID32 对上。8 B 应答超 SF(7 B)，
        # 由 _tp_out 自动走 FF+FC+CF 分段。
        self.objects: dict[int, bytes] = {
            svc.OD_UID: ((0xA5A50000 << 32) | self.uid).to_bytes(8, "little"),
            svc.OD_CLASS: self.class_code.to_bytes(2, "little"),
            svc.OD_CAPABILITY: self.cap.to_bytes(4, "little"),
            svc.OD_PROFILE_VER: ((self.profile_major << 8) | 0).to_bytes(2, "little"),
            svc.OD_ENABLE: bytes([0]),
        }
        self.rate_ms = 5
        self.desc = self._build_desc()
        self.enabled = False
        self.req = 0
        self.ans_ok = 0
        self.ans_neg = 0
        self.hb = 0
        self.safe = frame.SafeState()
        self.safe_n = 0
        self.assigned_at: float | None = None
        self.t_hb = 0.0            # 使能后首帧心跳时刻（100 + (i-1)*13 ms）
        self.t_safe = 0.0
        self.value = 0
        self.targets: list[tuple[str, int]] = []   # 收到的主机参数下发（tag, value）
        # 故障注入(§4.1.8 分档超时复测): --gap NODE,AFTER_S,GAP_MS,GOOD
        self.enabled_at = 0.0
        self.gap: tuple[float, float, int] | None = None   # (after_s, gap_ms, good)
        self.gap_stage = 0         # 0 未触发 / 1 停发窗口 / 2 只发 good 帧 / 3 结束
        self.gap_end = 0.0
        self.gap_left = 0
        self.safe_off = False      # good 帧发完后永久停发 SAFE(心跳继续)

    def _build_desc(self) -> bytes:
        ver = (self.profile_major << 8) | 0        # ProfileVer 高字节 = 主版本
        return tlv.encode([
            (tlv.TAG_VENDOR, (0x0000D0D0).to_bytes(4, "little")),
            (tlv.TAG_MODEL, b"G5-CAN-SIM"),
            (tlv.TAG_DISPLAY_NAME, self.name.encode("utf-8")),
            (tlv.TAG_CLASS_PROFILE, self.desc_class.to_bytes(2, "little")
             + ver.to_bytes(2, "little")),
            (tlv.TAG_CAPABILITY, self.cap.to_bytes(4, "little")),
            (tlv.TAG_POWER_PROFILE, tlv.power_profile(self.steady_ma, self.peak_ma,
                                                      self.peak_ms, 4, self.power_src)),
            (tlv.TAG_SAMPLE_RATE, (1000 // max(self.rate_ms, 1)).to_bytes(2, "little")),
        ])

    def uid_report(self) -> bytes:
        return (self.uid.to_bytes(4, "little")
                + self.class_code.to_bytes(2, "little")
                + bytes([self.profile_major]))

    def safe_body(self) -> bytes:
        if self.class_code == 0x0101:                       # 测温：temp_mC + quality
            return int(37000 + (self.safe_n % 50)).to_bytes(4, "little", signed=True) + bytes([0])
        if self.class_code == 0x0201:                       # 抽拉：pos_um + speed
            return (int(self.value).to_bytes(4, "little", signed=True)
                    + int(120).to_bytes(2, "little", signed=True))
        if self.class_code == 0x0301:                       # 聚焦：按键位图 + 功率请求
            return bytes([self.safe_n & 0x01, 30])
        return b"\x00"                                      # 未知 class：1 B 占位


def _tp_out(ch, cid_obj, d: _VirtDev, msg: bytes, t: float, verbose: bool,
            src: int | None = None) -> None:
    """按 ISO-TP 发送一条应答（自动 FF/CF，等主机 FC）。"""
    frames = d.tp_tx.start(msg, t)
    sid = d.node if src is None else src
    rid = cid_obj.encode(cid_obj.TYPE_SVC, cid_obj.NODE_HOST, sid)
    for fr in frames:
        ch.send(rid, fr)
        if verbose:
            print(f"  -> 0x{rid:08X} {fr.hex(' ').upper()}")


def _per_idx(vals: list[int] | None, i: int, default: int) -> int:
    """按设备下标取每台参数（给少了就沿用最后一个）。"""
    if not vals:
        return default
    return vals[i] if i < len(vals) else vals[-1]


def cmd_periph(args: argparse.Namespace) -> int:
    """主机侧对手盘：按 §7.6 九步走完整枚举（ReportUID → 0x000A → ReadDesc → 参数 → 使能 → 心跳/SAFE）。"""
    devs = [_VirtDev(uid, _per_idx(args.class_list, i, args.class_code), args.cap,
                     args.profile_major,
                     steady_ma=_per_idx(args.steady, i, 380),
                     peak_ma=_per_idx(args.peak, i, 520),
                     power_src=args.power_src, name=args.name,
                     desc_class=(_per_idx(args.class_list, i, args.class_code) ^ 1)
                     if args.desc_class_mismatch else None)
            for i, uid in enumerate(args.uid)]
    n = len(devs)
    t0 = time.monotonic()
    t_end = t0 + args.seconds
    gap_plan: dict[int, tuple[float, float, int]] = {}
    for spec in (args.gap or []):
        p = spec.split(",")
        if len(p) == 4:
            gap_plan[int(p[0], 0)] = (float(p[1]), float(p[2]), int(p[3], 0))
    pending: list[tuple[float, int]] = []          # (到期时刻, 设备下标) —— UID 应答时隙
    other = 0
    sync_n = 0
    sync_last: float | None = None
    sync_gap_min = 1e9
    sync_gap_max = 0.0
    desc_reads = [0] * n

    with pcan.PcanChannel() as ch:
        print(f"假外设上线 {n} 台: " + ", ".join(
            f"uid=0x{d.uid:08X}(slot {_slot_delay_s(d.uid)*1000:.0f}ms, desc {len(d.desc)}B, "
            f"{d.steady_ma}/{d.peak_ma}mA src={d.power_src})" for d in devs)
            + f"  hb={args.hb_ms}ms until {args.hb_until:.0f}s")
        while True:
            now = time.monotonic()
            if now >= t_end:
                break

            # 到期的 UID 上报
            while pending and pending[0][0] <= now:
                _, idx = pending.pop(0)
                d = devs[idx]
                rid = cid.encode(cid.TYPE_DESC, cid.NODE_HOST, cid.NODE_UNCONFIG)
                fr = bytes([(PCI_SF << 4) | 7]) + d.uid_report()
                try:
                    ch.send(rid, fr)
                    print(f"  [{now - t0:6.3f}s] UID 上报 0x{d.uid:08X} -> 0x{rid:08X}")
                except pcan.PcanError as exc:
                    print(f"  上报失败: {exc}")

            # 心跳 / SAFE：使能后才起跳（§7.6 硬约束 3）
            for i, d in enumerate(devs):
                if not d.enabled or now >= t0 + args.hb_until:
                    continue
                if now >= d.t_hb:
                    # 绝对排程(累加而非 now+period): 循环唤醒晚个零点几 ms 不会把周期越拖越长
                    d.t_hb += args.hb_ms / 1000.0
                    if d.t_hb < now - args.hb_ms / 1000.0:
                        d.t_hb = now
                    payload = bytes([0x01, 0x00, 0x00, (d.hb & 0x0F)])
                    try:
                        ch.send(cid.encode(cid.TYPE_NMT, cid.NODE_BROADCAST, d.node), payload)
                        d.hb += 1
                    except pcan.PcanError:
                        pass
                if now >= d.t_safe:
                    d.t_safe += d.rate_ms / 1000.0
                    if d.t_safe < now - d.rate_ms / 1000.0:
                        d.t_safe = now
                    # 故障注入: 到点后停发 SAFE gap_ms（模拟超时档），随后只发 good 帧
                    # （good<0 = 发完恢复常态；good>=0 = 发完 good 帧后永久停发 SAFE、心跳继续）
                    if d.gap is not None:
                        if d.gap_stage == 0 and now >= d.enabled_at + d.gap[0]:
                            d.gap_stage = 1
                            d.gap_end = now + d.gap[1] / 1000.0
                            print(f"  [{now - t0:6.3f}s] 注入 node=0x{d.node:02X}: SAFE 停发 {d.gap[1]:.0f} ms"
                                  f" (good={d.gap[2]})")
                        if d.gap_stage == 1:
                            if now < d.gap_end:
                                continue
                            print(f"  [{now - t0:6.3f}s] 注入 node=0x{d.node:02X}: 停发结束 "
                                  f"({(now - (d.gap_end - d.gap[1] / 1000.0)) * 1000:.1f} ms)")
                            if d.gap[2] < 0:
                                d.gap_stage = 3
                            else:
                                d.gap_stage = 2
                                d.gap_left = d.gap[2]
                        if d.gap_stage == 2:
                            if d.gap_left <= 0:
                                d.gap_stage = 3
                                d.safe_off = True
                                print(f"  [{now - t0:6.3f}s] 注入 node=0x{d.node:02X}: good 帧发完, SAFE 停发")
                                continue
                            d.gap_left -= 1
                        if d.gap_stage == 3 and d.safe_off:
                            continue
                    jump = 1
                    if args.alive_jump and (d.safe_n % 10) == 9:
                        jump = args.alive_jump
                    payload = b""
                    for _ in range(jump):
                        payload = bytearray(d.safe.wrap(d.safe_body()))
                    if args.safe_bad_every and (d.safe_n % args.safe_bad_every) == 0:
                        payload[-1] ^= 0xFF          # CRC 注入错误
                    try:
                        ch.send(cid.encode(cid.TYPE_SAFE, cid.NODE_HOST, d.node), bytes(payload))
                    except pcan.PcanError:
                        pass
                    d.safe_n += 1

            # 收包等待不超过最近一个发送到期点: 原先固定 recv(2 ms) 会让 5 ms 周期的 SAFE
            # 帧平均晚 1~2 ms 才发出(实测下发 5 ms 只想跑到 ~144 Hz, 像是外设没跟上)
            nxt = 0.002
            for d in devs:
                if d.enabled and now < t0 + args.hb_until:
                    for due in (d.t_hb, d.t_safe):
                        w = due - now
                        if 0.0 < w < nxt:
                            nxt = w
            fr = ch.recv(timeout=nxt)
            if fr is None or not fr.extended:
                if fr is not None:
                    other += 1
                continue
            ci = cid.CanId.decode(fr.raw_id)

            # ① 广播 ReportUID（DESC 到 0xFF，单帧 [0x01]）
            #    协议 §7.6: 广播 ReportUID = 主机要重新走一遍九步流程, 已配置设备必须退回
            #    未配置地址 0xFE。否则它按"已配置"规则只收 dst=自己/广播, 主机随后的
            #    dst=0xFE 分配节点请求它收不到, 重新枚举永远失败(2026-12-26 真机实测)。
            if ci.type == cid.TYPE_DESC and ci.dst == cid.NODE_BROADCAST:
                if len(fr.data) >= 2 and (fr.data[0] & 0xF0) == PCI_SF and fr.data[1] == 0x01:
                    now = time.monotonic()
                    for i, d in enumerate(devs):
                        if d.node != cid.NODE_UNCONFIG:
                            print(f"  [{now - t0:6.3f}s] 复位 node=0x{d.node:02X} -> 0xFE (重新枚举)")
                            d.node = cid.NODE_UNCONFIG
                            d.enabled = False
                            d.tp = isotp.TpRx()          # 丢掉上一轮的分段残留
                            d.objects[svc.OD_ENABLE] = bytes([0])
                        pending.append((now + _slot_delay_s(d.uid), i))
                    pending.sort()
                else:
                    print(f"  [DESC/忽略] {fr.data.hex(' ').upper()}")
                continue

            if ci.type == cid.TYPE_SYNC:
                sync_n += 1
                tnow = time.monotonic()
                if sync_last is not None:
                    gap = tnow - sync_last
                    sync_gap_min = min(sync_gap_min, gap)
                    sync_gap_max = max(sync_gap_max, gap)
                sync_last = tnow
                if args.verbose and (sync_n % 200) == 1:
                    print(f"  [SYNC] seq=0x{fr.data[0]:02X} n={sync_n} "
                          f"gap={sync_gap_min*1000:.1f}~{sync_gap_max*1000:.1f}ms")
                continue
            if ci.type != cid.TYPE_SVC:
                continue
            if args.verbose:
                print(f"  <SVC {fmt_frame(fr)}")

            for idx, d in enumerate(devs):
                if d.node != cid.NODE_UNCONFIG and ci.dst not in (d.node, cid.NODE_BROADCAST):
                    continue
                if d.node == cid.NODE_UNCONFIG and ci.dst not in (cid.NODE_UNCONFIG, cid.NODE_BROADCAST):
                    continue
                # 主机发来的流控（FC）→ 继续发 CF
                if len(fr.data) >= 1 and (fr.data[0] >> 4) == PCI_FC:
                    try:
                        frames = d.tp_tx.feed_fc(fr.data, time.monotonic())
                    except isotp.TpError as exc:
                        print(f"  流控异常: {exc}")
                        continue
                    rid = cid.encode(cid.TYPE_SVC, cid.NODE_HOST, d.node)
                    for cf in frames:
                        ch.send(rid, cf)
                        if args.verbose:
                            print(f"  -> 0x{rid:08X} {cf.hex(' ').upper()}")
                    continue

                msg, fc = d.tp.feed(fr.data, time.monotonic())
                if fc:
                    ch.send(cid.encode(cid.TYPE_SVC, ci.src,
                                       d.node if d.node != cid.NODE_UNCONFIG else cid.NODE_UNCONFIG), fc)
                if msg is None:
                    continue
                try:
                    cur, index, sub, data = svc.parse_req(msg)
                except svc.SvcError:
                    continue
                if cur & 0x80:
                    continue
                d.req += 1
                now = time.monotonic()
                src_override: int | None = None

                # ④ 分配节点号：data = node(1B) + UID32(4B)，不匹配者静默退出（不回 NRC）
                if cur == svc.SVC_WRITE and index == 0x000A:
                    if len(data) < 5 or data[1:5] != d.uid.to_bytes(4, "little"):
                        continue
                    d.node = data[0]
                    d.assigned_at = now
                    d.ans_ok += 1
                    src_override = cid.NODE_UNCONFIG        # 分配阶段的应答仍以 0xFE 发出
                    print(f"  [{now - t0:6.3f}s] 分配节点 0x{d.node:02X} <- uid 0x{d.uid:08X}")
                    _tp_out(ch, cid, d, svc.pos_resp(cur), now, args.verbose, src_override)
                    continue

                # ⑤ 读描述符块：offset(u16 LE) + len(u16 LE) → total(u16 LE) + chunk
                if cur == svc.SVC_READ_DESC:
                    if d.node == cid.NODE_UNCONFIG or len(data) < 4:
                        body = svc.neg_resp(cur, svc.NRC_LENGTH)
                    else:
                        off = int.from_bytes(data[0:2], "little")
                        ln = int.from_bytes(data[2:4], "little")
                        if off > len(d.desc):
                            body = svc.neg_resp(cur, svc.NRC_RANGE)
                        else:
                            chunk = d.desc[off:off + ln]
                            body = svc.pos_resp(cur, len(d.desc).to_bytes(2, "little") + chunk)
                            desc_reads[idx] += 1
                    d.ans_ok += 1
                    if args.verbose:
                        print(f"  ReadDesc off={int.from_bytes(data[0:2],'little')} "
                              f"len={int.from_bytes(data[2:4],'little')} -> {len(body)}B")
                    _tp_out(ch, cid, d, body, now, args.verbose)
                    continue

                # ⑦ SetRate（SVC 0x06，data[0:2] = 周期 ms，u16 小端）
                if cur == svc.SVC_SET_RATE:
                    if len(data) < 2:
                        body = svc.neg_resp(cur, svc.NRC_LENGTH)
                        d.ans_neg += 1
                        print(f"  [{now - t0:6.3f}s] SetRate 长度错 (<2B) "
                              f"node=0x{d.node:02X}")
                    else:
                        d.rate_ms = max(1, int.from_bytes(data[0:2], "little"))
                        d.ans_ok += 1
                        body = svc.pos_resp(cur)
                        print(f"  [{now - t0:6.3f}s] SetRate node=0x{d.node:02X} "
                              f"uid=0x{d.uid:08X} rate={d.rate_ms}ms "
                              f"({1000 // d.rate_ms}Hz)")
                    _tp_out(ch, cid, d, body, now, args.verbose)
                    continue

                # ⑧ 使能：0x1000 = 1，之后才起心跳与 SAFE
                if cur == svc.SVC_WRITE and index == svc.OD_ENABLE:
                    if d.node == cid.NODE_UNCONFIG:
                        body = svc.neg_resp(cur, svc.NRC_STATE)
                        d.ans_neg += 1
                    elif len(data) < 1:
                        body = svc.neg_resp(cur, svc.NRC_LENGTH)
                        d.ans_neg += 1
                    elif data[0] == 1:
                        d.enabled = True
                        d.objects[svc.OD_ENABLE] = bytes([1])
                        d.t_hb = now + 0.100 + (max(d.node, 1) - 1) * 0.013
                        d.t_safe = now + d.rate_ms / 1000.0
                        d.enabled_at = now
                        d.gap = gap_plan.get(d.node)
                        d.ans_ok += 1
                        print(f"  [{now - t0:6.3f}s] 使能 node=0x{d.node:02X} uid=0x{d.uid:08X} "
                              f"→ 心跳 {d.t_hb - t0:.3f}s 起，SAFE {1000 // d.rate_ms}Hz")
                        body = svc.pos_resp(cur)
                    else:
                        d.enabled = False
                        d.objects[svc.OD_ENABLE] = bytes([0])
                        d.ans_ok += 1
                        body = svc.pos_resp(cur)
                    _tp_out(ch, cid, d, body, now, args.verbose)
                    continue

                # ⑥ 运行参数下发（0x2001/0x2002/0x2003）：值全程小端，i32 会走 FF+CF 两帧
                if cur == svc.SVC_WRITE and index in (svc.OD_TARGET_POS, svc.OD_TARGET_TEMP,
                                                      svc.OD_REQ_POWER):
                    if d.node == cid.NODE_UNCONFIG:
                        body = svc.neg_resp(cur, svc.NRC_STATE)
                        d.ans_neg += 1
                    elif len(data) < (1 if index == svc.OD_REQ_POWER else 4):
                        body = svc.neg_resp(cur, svc.NRC_LENGTH)
                        d.ans_neg += 1
                    else:
                        d.objects[index] = bytes(data)
                        if index == svc.OD_REQ_POWER:
                            val = data[0]
                            tag = "power%"
                        else:
                            val = int.from_bytes(data[:4], "little", signed=True)
                            tag = "pos_um" if index == svc.OD_TARGET_POS else "temp_mC"
                        d.value = val
                        d.ans_ok += 1
                        d.targets.append((tag, val))
                        print(f"  [{now - t0:6.3f}s] 参数 {tag}={val} node=0x{d.node:02X} "
                              f"({len(data)}B)")
                        body = svc.pos_resp(cur)
                    _tp_out(ch, cid, d, body, now, args.verbose)
                    continue

                if cur == svc.SVC_READ and index in d.objects:
                    body = svc.pos_resp(cur, d.objects[index])
                    d.ans_ok += 1
                else:
                    body = svc.neg_resp(cur, svc.NRC_NO_OBJECT
                                        if cur == svc.SVC_READ else svc.NRC_UNSUPPORTED)
                    d.ans_neg += 1
                _tp_out(ch, cid, d, body, now, args.verbose)

        info = ch.info()
        st = ch.status()
        stat = {
            "req": sum(d.req for d in devs), "ok": sum(d.ans_ok for d in devs),
            "neg": sum(d.ans_neg for d in devs), "hb": sum(d.hb for d in devs),
        }

    print("汇总: 请求 %d / 肯定 %d / 否定 %d / 心跳 %d / SAFE %d / SYNC %d / 其他 %d"
          % (stat["req"], stat["ok"], stat["neg"], stat["hb"],
             sum(d.safe_n for d in devs), sync_n, other))
    if sync_n >= 2:
        print(f"  SYNC 间隔: min={sync_gap_min*1000:.2f}ms max={sync_gap_max*1000:.2f}ms "
              f"avg={(t_end - t0)/max(sync_n, 1)*1000:.2f}ms(按全程均摊)")
    for i, d in enumerate(devs):
        print(f"  uid=0x{d.uid:08X} node=0x{d.node:02X} en={int(d.enabled)} "
              f"rate={d.rate_ms}ms ({1000 // d.rate_ms}Hz) req={d.req} "
              f"ok={d.ans_ok} hb={d.hb} safe={d.safe_n} desc_reads={desc_reads[i]} "
              f"targets={d.targets}")
    print(f"通道尾状态: status={pcan.err_name(st)} hardware={info.get('hardware')} "
          f"bitrate={info.get('bitrate_info')}")
    return 0 if stat["ok"] or stat["req"] == 0 else 1



def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(prog="run_pcan", description="PCAN-USB × G5 CAN 对打工具")
    sub = ap.add_subparsers(dest="cmd", required=True)

    sub.add_parser("info", help="打印通道/硬件/版本信息").set_defaults(func=cmd_info)

    pm = sub.add_parser("monitor", help="被动监听并解码")
    pm.add_argument("--seconds", type=float, default=10.0)
    pm.add_argument("--listen-only", action="store_true", help="不回 ACK（只观察）")
    pm.set_defaults(func=cmd_monitor)

    pd = sub.add_parser("device", help="假外设：应答 SVC Read + 发心跳")
    pd.add_argument("--node", type=lambda s: int(s, 0), default=1)
    pd.add_argument("--seconds", type=float, default=60.0)
    pd.add_argument("--uid", type=lambda s: int(s, 0), default=0x11223344)
    pd.add_argument("--class-code", dest="class_code", type=lambda s: int(s, 0), default=0x0001)
    pd.add_argument("--cap", type=lambda s: int(s, 0), default=0x0000000F)
    pd.add_argument("--profile-major", dest="profile_major", type=lambda s: int(s, 0), default=1)
    pd.add_argument("--no-hb", action="store_true", help="不发心跳")
    pd.add_argument("--hb-ms", dest="hb_ms", type=int, default=100)
    pd.set_defaults(func=cmd_device)

    pp = sub.add_parser("periph", help="多台假外设：完整九步枚举对抗盘（P1：描述符/功耗/使能/SAFE）")
    pp.add_argument("--uid", action="append", type=lambda s: int(s, 0),
                    default=None, help="每台一个 UID32（可重复给出，最多 3 台）")
    pp.add_argument("--seconds", type=float, default=60.0)
    pp.add_argument("--class-code", dest="class_code", type=lambda s: int(s, 0), default=0x0001)
    pp.add_argument("--class", action="append", dest="class_list", type=lambda s: int(s, 0),
                    default=None, help="按台指定 ClassCode（可重复；未给则用 --class-code）")
    pp.add_argument("--cap", type=lambda s: int(s, 0), default=0x0000000F)
    pp.add_argument("--profile-major", dest="profile_major", type=lambda s: int(s, 0), default=1)
    pp.add_argument("--steady", action="append", type=int, default=None,
                    help="描述符 0x30 稳态电流 mA（可重复，按台对应；给少了沿用最后一个）")
    pp.add_argument("--peak", action="append", type=int, default=None,
                    help="描述符 0x30 峰值电流 mA（可重复，按台对应）")
    pp.add_argument("--power-src", dest="power_src", type=int, default=tlv.PWR_SRC_BUS,
                    choices=[0, 1, 2], help="供电来源 0=总线 1=自带 2=混合")
    pp.add_argument("--name", default="G5-SIM", help="描述符 0x03 DisplayName")
    pp.add_argument("--hb-ms", dest="hb_ms", type=int, default=100)
    pp.add_argument("--hb-offset-ms", dest="hb_offset_ms", type=int, default=100,
                    help="保留参数：心跳实际由使能时刻决定（§7.6：使能后才起跳）")
    pp.add_argument("--hb-until", dest="hb_until", type=float, default=1e9,
                    help="多少秒后停发心跳（掉线注入：G5 应 300 ms 内判离线）")
    pp.add_argument("--safe-bad-every", dest="safe_bad_every", type=int, default=0,
                    help="每 N 帧 SAFE 故意写坏 CRC（校验注入）")
    pp.add_argument("--desc-class-mismatch", dest="desc_class_mismatch", action="store_true",
                    help="描述符 0x05 里的 ClassCode 与 ReportUID 应答不一致（E71 注入）")
    pp.add_argument("--alive-jump", dest="alive_jump", type=int, default=0,
                    help="每 10 帧把 alive 跳 J（2=允许丢 1 帧，>=3 应判不可信）")
    pp.add_argument("--verbose", action="store_true", help="打印每条收到的 SVC 帧")
    pp.add_argument("--gap", action="append", default=None,
                    help="故障注入(§4.1.8 分档超时复测): NODE,AFTER_S,GAP_MS,GOOD "
                         "=使能后 AFTER_S 秒起停发 SAFE GAP_MS 毫秒, 随后只发 GOOD 帧"
                         "(GOOD<0 发完恢复常态; GOOD>=0 发完永久停发 SAFE/心跳继续)")
    pp.set_defaults(func=cmd_periph)

    args = ap.parse_args(argv)
    if args.cmd == "periph" and not args.uid:
        args.uid = [0x11223344, 0x55667788]
    try:
        return args.func(args)
    except pcan.PcanError as exc:
        print(f"[PCAN 错误] {exc}", file=sys.stderr)
        return 2
    except KeyboardInterrupt:
        print("\n中断。")
        return 0


if __name__ == "__main__":
    raise SystemExit(main())
