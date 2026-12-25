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
      假外设：按 §7.4 回应 SVC Read（UID/ClassCode/Capability/ProfileMajor），
      并按 §7.6 周期发 NMT 心跳。G5 侧用 `can_bus ping 1` 即可看到端到端往返。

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
from can_twin.canproto import id as cid
from can_twin.canproto import isotp, svc

PCI_SF = isotp.PCI_SF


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

    # §7.1 强制对象里对打要用的四个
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

    args = ap.parse_args(argv)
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
