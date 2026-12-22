# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
"""P0 协议桩入口：跑全部场景，彩色分级输出（与项目 CLI 规范一致）。

用法（在 tools/ 目录下）:
    python -m can_twin.run_p0            # 跑全部场景
    python -m can_twin.run_p0 -v         # 附带枚举日志
"""
from __future__ import annotations

import sys
import traceback

from .sim.scenarios import run_all

if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8")

G, R, Y, C, B, DIM, RESET = (
    "\x1b[32m", "\x1b[31m", "\x1b[33m", "\x1b[36m", "\x1b[1m", "\x1b[2m", "\x1b[0m")


def main(argv: list[str]) -> int:
    verbose = "-v" in argv or "--verbose" in argv
    print(f"{B}== CAN 外设总线 P0 协议桩自检（500 k / 29 位扩展 ID / ISO-TP 子集）=={RESET}")
    results = run_all()
    total_checks = 0
    failed = 0
    for res in results:
        head = f"{G}PASS{RESET}" if res.ok else f"{R}FAIL{RESET}"
        print(f"\n{head}  {B}{res.name}{RESET}")
        for what, cond, detail in res.checks:
            total_checks += 1
            if not cond:
                failed += 1
            mark = f"{G}OK  {RESET}" if cond else f"{R}NG  {RESET}"
            extra = f"  {DIM}({detail}){RESET}" if detail else ""
            print(f"   {mark}{what}{extra}")
        if res.metrics:
            shown = ", ".join(f"{k}={v if not isinstance(v, float) else round(v, 4)}"
                              for k, v in res.metrics.items())
            print(f"   {C}指标{RESET} {shown}")
        if verbose:
            for line in res.notes:
                print(f"   {DIM}{line}{RESET}")

    print(f"\n{B}== 汇总 =={RESET}")
    print(f"   场景 {len(results)} 个，断言 {total_checks} 条，失败 {failed} 条")
    if failed:
        print(f"   {R}存在失败项，P0 判据未通过{RESET}")
        return 1
    print(f"   {G}全部通过：上电枚举 → 读描述符 → 周期数据 → 拔线安全态 全流程闭合{RESET}")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main(sys.argv[1:]))
    except SystemExit:
        raise
    except Exception:                        # noqa: BLE001
        traceback.print_exc()
        raise SystemExit(2)
