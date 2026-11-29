#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# 帧捕获: 先复位MCU, 再打开串口持续监听duration秒, 每收到一行实时写盘并flush(中断不丢数据)。
# 用法: python capture_frame.py [--port <串口>] [--duration 300] [--raw frame_capture2.txt] [--no-reset]
#   串口不固化: 省略 --port 时按本系统枚举并优先选 ST-Link VCP
#   (Windows COMx / Linux /dev/ttyACM* / macOS /dev/cu.usbmodem*)
import argparse
import glob
import os
import shutil
import subprocess
import sys
import time

import serial

# STM32CubeProgrammer 路径实时探测: 环境变量 -> PATH -> 各平台常见安装目录, 不写死本机绝对路径
PROGRAMMER_GLOBS = [
    r"C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe",
    r"C:\Program Files (x86)\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe",
    os.path.expanduser(r"~\AppData\Local\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe"),
    "/opt/st/stm32cube/STM32CubeProgrammer/bin/STM32_Programmer_CLI",
    "/usr/local/STMicroelectronics/STM32Cube/STM32CubeProgrammer/bin/STM32_Programmer_CLI",
    "/Applications/STMicroelectronics/STM32Cube/STM32CubeProgrammer/STM32CubeProgrammer.app/Contents/MacOS/bin/STM32_Programmer_CLI",
]


def find_programmer():
    configured = os.environ.get("STM32_PROGRAMMER_CLI")
    if configured and os.path.exists(configured):
        return configured
    found = shutil.which("STM32_Programmer_CLI")
    if found:
        return found
    for pattern in PROGRAMMER_GLOBS:
        for hit in glob.glob(pattern):
            if os.path.isfile(hit):
                return hit
    raise SystemExit("STM32_Programmer_CLI not found; set STM32_PROGRAMMER_CLI to its full path "
                     "(Windows/Linux/macOS 官方版均可)")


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


def reset_mcu():
    subprocess.run([find_programmer(), "-c", "port=SWD", "--rst"],
                   check=True, capture_output=True, timeout=60)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default=None,
                    help="serial port (COMx / /dev/ttyACM* / /dev/cu.usbmodem*); default: auto-detect ST-Link VCP")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--duration", type=float, default=300.0)
    ap.add_argument("--raw", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "frame_capture2.txt"),
                    help="raw output file; default: this script's directory")
    ap.add_argument("--no-reset", action="store_true")
    args = ap.parse_args()

    port = resolve_port(args.port)

    # 先清空旧文件, 保证本次从头开始
    open(args.raw, "wb").close()

    ser = serial.Serial(port, args.baud, timeout=0.2)
    ser.reset_input_buffer()
    if not args.no_reset:
        print("[host] resetting MCU ...", flush=True)
        reset_mcu()
    print(f"[host] listening on {port} for {args.duration}s, streaming to {args.raw} ...", flush=True)

    total = 0
    deadline = time.time() + args.duration
    with open(args.raw, "wb") as f:
        while time.time() < deadline:
            data = ser.readline()
            if data:
                f.write(data)
                f.flush()
                total += 1
    ser.close()
    print(f"[host] done, total lines: {total}", flush=True)


if __name__ == "__main__":
    main()
