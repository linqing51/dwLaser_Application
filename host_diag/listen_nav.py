#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# 持续监听串口(不复位)，打印带时间戳的串口输出，重点标记 @NAV 导航诊断，用于手动复现页面跳转问题。
# 用法: python listen_nav.py [--port <串口>] [--duration 180] [--raw out.txt]
#   串口不固化: 省略 --port 时按本系统枚举并优先选 ST-Link VCP
#   (Windows COMx / Linux /dev/ttyACM* / macOS /dev/cu.usbmodem*)
import argparse
import os
import sys
import time

import serial


def resolve_port(value):
    # 串口不固化: 显式 --port 优先; 未指定时按本系统枚举, 优先 ST-Link VCP
    if value:
        return value
    from serial.tools import list_ports
    ports = list(list_ports.comports())
    for port in ports:
        text = "%s %s" % (port.description or "", port.hwid or "")
        if "STLink" in text or "ST-Link" in text or "STMicro" in text:
            return port.device
    if ports:
        return ports[0].device
    if os.name == "nt":
        hint = "COMx"
    elif sys.platform.startswith("linux"):
        hint = "/dev/ttyACM* or /dev/ttyUSB*"
    else:
        hint = "/dev/cu.usbmodem*"
    raise SystemExit("no serial port found (expected %s); pass --port explicitly" % hint)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default=None,
                    help="serial port (COMx / /dev/ttyACM* / /dev/cu.usbmodem*); default: auto-detect ST-Link VCP")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--duration", type=float, default=180.0)
    ap.add_argument("--raw", default="")
    args = ap.parse_args()

    port = resolve_port(args.port)
    ser = serial.Serial(port, args.baud, timeout=0.2)
    ser.reset_input_buffer()
    print(f"[host] listening on {port} for {args.duration}s (no reset) ...")
    chunks = []
    deadline = time.time() + args.duration
    while time.time() < deadline:
        line = ser.readline()
        if not line:
            continue
        chunks.append(line)
        text = line.decode("utf-8", errors="replace").rstrip()
        mark = ">> " if "@NAV" in text else "   "
        print(f"{mark}{time.strftime('%H:%M:%S')} {text}")
    ser.close()
    if args.raw:
        with open(args.raw, "wb") as f:
            f.write(b"".join(chunks))
        print(f"[host] raw saved: {args.raw}")


if __name__ == "__main__":
    main()
