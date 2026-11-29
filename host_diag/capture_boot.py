#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# 主机侧诊断工具：打开 ST-Link VCP，复位目标 MCU，捕获开机串口日志。
# 用法: python capture_boot.py [--port COM2] [--duration 8] [--raw out.txt]
import argparse
import glob
import os
import shutil
import subprocess
import sys
import time

import serial

# STM32CubeProgrammer 路径实时探测: 环境变量 -> PATH -> 常见安装目录, 不写死本机绝对路径
PROGRAMMER_GLOBS = [
    r"C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe",
    r"C:\Program Files (x86)\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe",
    os.path.expanduser(r"~\AppData\Local\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe"),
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
    raise SystemExit("STM32_Programmer_CLI.exe not found; set STM32_PROGRAMMER_CLI to its full path")


PROGRAMMER = find_programmer()


def reset_mcu():
    # 软件复位并让 MCU 重新运行，产生完整开机日志
    subprocess.run(
        [PROGRAMMER, "-c", "port=SWD", "--rst"],
        check=True,
        capture_output=True,
        timeout=60,
    )


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default="COM2")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--duration", type=float, default=8.0)
    ap.add_argument("--raw", default="")
    args = ap.parse_args()

    ser = serial.Serial(args.port, args.baud, timeout=0.2)
    ser.reset_input_buffer()
    time.sleep(0.2)

    print(f"[host] reset MCU via SWD, capturing {args.duration}s on {args.port} ...")
    reset_mcu()

    chunks = []
    deadline = time.time() + args.duration
    while time.time() < deadline:
        data = ser.read(4096)
        if data:
            text = data.decode("utf-8", errors="replace")
            chunks.append(data)
            sys.stdout.write(text)
            sys.stdout.flush()
    ser.close()

    raw = b"".join(chunks)
    if args.raw:
        with open(args.raw, "wb") as f:
            f.write(raw)
        print(f"\n[host] raw log saved: {args.raw} ({len(raw)} bytes)")
    print(f"[host] done, received {len(raw)} bytes")


if __name__ == "__main__":
    main()
