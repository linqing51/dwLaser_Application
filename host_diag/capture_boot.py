#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# 主机侧诊断工具：打开 ST-Link VCP，复位目标 MCU，捕获开机串口日志。
# 用法: python capture_boot.py [--port <串口>] [--duration 8] [--raw out.txt]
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
    # 软件复位并让 MCU 重新运行，产生完整开机日志
    subprocess.run(
        [find_programmer(), "-c", "port=SWD", "--rst"],
        check=True,
        capture_output=True,
        timeout=60,
    )


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default=None,
                    help="serial port (COMx / /dev/ttyACM* / /dev/cu.usbmodem*); default: auto-detect ST-Link VCP")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--duration", type=float, default=8.0)
    ap.add_argument("--raw", default="")
    args = ap.parse_args()

    port = resolve_port(args.port)
    ser = serial.Serial(port, args.baud, timeout=0.2)
    ser.reset_input_buffer()
    time.sleep(0.2)

    print(f"[host] reset MCU via SWD, capturing {args.duration}s on {port} ...")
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
