# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
# 停用留档声明（2026-12-20，所有者定案）：本工具停用留档，完全放弃由 AI
# 处理 HMI 的 PNG；图片处理改由人工用 Photoshop 完成。不得再用于任务、打包、
# 目检或提交，不得启用 --inplace 回写源图；仅保留源码供追溯。
# ---------------------------------------------------------------------------
# HMI 图片 RGB565 色阶(banding)抖动处理器。
# 用途: 大彩串口屏物理为 RGB565(R5/G6/B5), 24bit PNG 的平缓暗部渐变被直接截断
#       量化时相邻像素落入同一量化档, 形成可见条带。本工具把像素预对齐到 565
#       可精确表示的电平, 再做 Floyd-Steinberg 误差扩散抖动, 把量化误差扩散到
#       邻域, 靠人眼空间平均还原连续渐变; 不主动压缩存储位深, alpha 原样保留。
# 口径: 输出像素即 565 电平的 8bit 展开, 屏端无论截断还是四舍五入转 565 都不再
#       引入额外误差; 纯色块/硬边缘量化误差≈0, 不会被加噪。
# 依赖: numpy, Pillow (pip install numpy Pillow)。
# 规则: vTFT_HMI/Images 属第 9 章受限素材, --inplace 回写须所有者明确授权并先
#       备份; 显示效果按第 8 章由所有者上板实测确认, 本工具只做软件级处理与指标。
#
# 历史用法(仓库根目录，已停用，不再执行):
#   py tools/hmi565_dither.py                  # 草稿输出到 out/hmi565_dither/, 不改源图
#   py tools/hmi565_dither.py <源目录> <输出目录>
#   py tools/hmi565_dither.py --inplace         # 直接回写源目录(需授权, 先备份整目录)
#   py tools/hmi565_dither.py --icons           # 连小图标/按钮一起处理(默认跳过)
# ---------------------------------------------------------------------------

import os
import sys
import csv
import argparse
from pathlib import Path

import numpy as np
from PIL import Image

REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_SRC = REPO_ROOT / "vTFT_HMI" / "Images"
DEFAULT_OUT = REPO_ROOT / "out" / "hmi565_dither"

ICON_AREA = 30000          # 面积小于此值判为图标, 默认不抖动
FULL_AREA = 200000         # 面积分类阈值(仅指标用)
EXTS = {".png", ".bmp", ".jpg", ".jpeg"}


def quant_channel(v, levels):
    q = int(round(v * levels / 255.0))
    if q < 0:
        q = 0
    if q > levels:
        q = levels
    back = round(q * 255.0 / levels)
    return q, back


def clamp(v):
    return 0.0 if v < 0 else (255.0 if v > 255 else v)


def process(src, dst, do_icons):
    img = Image.open(src).convert("RGBA")
    w, h = img.size
    arr = np.asarray(img).astype(np.float64)
    R = arr[..., 0].copy()
    G = arr[..., 1].copy()
    B = arr[..., 2].copy()
    A = arr[..., 3].copy()
    n = w * h

    # 朴素 565 网格量化指标(对照基准, 未抖动)
    pR = np.zeros(n, dtype=np.int32)
    pG = np.zeros(n, dtype=np.int32)
    pB = np.zeros(n, dtype=np.int32)
    pset = set()
    for y in range(h):
        for x in range(w):
            i = y * w + x
            qr, _ = quant_channel(R[y, x], 31)
            qg, _ = quant_channel(G[y, x], 63)
            qb, _ = quant_channel(B[y, x], 31)
            pR[i] = qr
            pG[i] = qg
            pB[i] = qb
            pset.add((qr, qg, qb))
    pSame = pTot = 0
    for y in range(h):
        for x in range(w - 1):
            i = y * w + x
            j = i + 1
            pTot += 1
            if pR[i] == pR[j] and pG[i] == pG[j] and pB[i] == pB[j]:
                pSame += 1

    area = w * h
    do_process = do_icons or area >= ICON_AREA

    fsColors = fsSame = fsTot = 0
    out = None
    if do_process:
        dR = R.copy()
        dG = G.copy()
        dB = B.copy()
        oR = np.zeros(n)
        oG = np.zeros(n)
        oB = np.zeros(n)
        fR = np.zeros(n, dtype=np.int32)
        fG = np.zeros(n, dtype=np.int32)
        fB = np.zeros(n, dtype=np.int32)
        fset = set()
        for y in range(h):
            for x in range(w):
                i = y * w + x
                qr, br = quant_channel(clamp(dR[y, x]), 31)
                qg, bg = quant_channel(clamp(dG[y, x]), 63)
                qb, bb = quant_channel(clamp(dB[y, x]), 31)
                fR[i] = qr
                fG[i] = qg
                fB[i] = qb
                oR[i] = br
                oG[i] = bg
                oB[i] = bb
                fset.add((qr, qg, qb))
                er = dR[y, x] - br
                eg = dG[y, x] - bg
                eb = dB[y, x] - bb
                if x + 1 < w:
                    dR[y, x + 1] = clamp(dR[y, x + 1] + er * 7 / 16)
                    dG[y, x + 1] = clamp(dG[y, x + 1] + eg * 7 / 16)
                    dB[y, x + 1] = clamp(dB[y, x + 1] + eb * 7 / 16)
                if y + 1 < h:
                    if x > 0:
                        dR[y + 1, x - 1] = clamp(dR[y + 1, x - 1] + er * 3 / 16)
                        dG[y + 1, x - 1] = clamp(dG[y + 1, x - 1] + eg * 3 / 16)
                        dB[y + 1, x - 1] = clamp(dB[y + 1, x - 1] + eb * 3 / 16)
                    dR[y + 1, x] = clamp(dR[y + 1, x] + er * 5 / 16)
                    dG[y + 1, x] = clamp(dG[y + 1, x] + eg * 5 / 16)
                    dB[y + 1, x] = clamp(dB[y + 1, x] + eb * 5 / 16)
                    if x + 1 < w:
                        dR[y + 1, x + 1] = clamp(dR[y + 1, x + 1] + er * 1 / 16)
                        dG[y + 1, x + 1] = clamp(dG[y + 1, x + 1] + eg * 1 / 16)
                        dB[y + 1, x + 1] = clamp(dB[y + 1, x + 1] + eb * 1 / 16)
        for y in range(h):
            for x in range(w - 1):
                i = y * w + x
                j = i + 1
                fsTot += 1
                if fR[i] == fR[j] and fG[i] == fG[j] and fB[i] == fB[j]:
                    fsSame += 1
        fsColors = len(fset)

        out_arr = np.zeros((h, w, 4), dtype=np.uint8)
        out_arr[..., 0] = np.clip(oR.reshape(h, w), 0, 255).astype(np.uint8)
        out_arr[..., 1] = np.clip(oG.reshape(h, w), 0, 255).astype(np.uint8)
        out_arr[..., 2] = np.clip(oB.reshape(h, w), 0, 255).astype(np.uint8)
        out_arr[..., 3] = A.astype(np.uint8)
        out = Image.fromarray(out_arr, "RGBA")
        if dst is not None:
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            out.save(dst, "PNG")

    cat = "full" if area >= FULL_AREA else ("mid" if area >= ICON_AREA else "icon")
    return {
        "category": cat,
        "w": w,
        "h": h,
        "plain_colors": len(pset),
        "plain_same": round(100.0 * pSame / max(1, pTot), 1),
        "fs_colors": fsColors,
        "fs_same": round(100.0 * fsSame / max(1, fsTot), 1),
        "processed": do_process,
    }


def main():
    ap = argparse.ArgumentParser(description="HMI 图片 RGB565 Floyd-Steinberg 抖动处理器")
    ap.add_argument("src", nargs="?", default=str(DEFAULT_SRC),
                    help="源图片目录(默认 vTFT_HMI/Images)")
    ap.add_argument("out", nargs="?", default=str(DEFAULT_OUT),
                    help="草稿输出目录(默认 out/hmi565_dither)")
    ap.add_argument("--inplace", action="store_true",
                    help="直接回写源目录(第9章授权操作, 先备份整目录)")
    ap.add_argument("--icons", action="store_true",
                    help="连小图标/按钮一起处理(默认跳过)")
    args = ap.parse_args()

    src_root = Path(args.src)
    out_root = Path(args.out)
    report_root = out_root
    if args.inplace:
        out_root = src_root
        report_root = DEFAULT_OUT
        print("警告: --inplace 将直接回写源目录 %s ; 仅限已获第9章授权且已备份后使用。"
              % src_root, file=sys.stderr)

    rows = []
    errors = 0
    for dirpath, _, files in os.walk(src_root):
        for fn in files:
            if os.path.splitext(fn)[1].lower() not in EXTS:
                continue
            full = os.path.join(dirpath, fn)
            rel = os.path.relpath(full, src_root)
            dst = full if args.inplace else os.path.join(out_root,
                                                         os.path.splitext(rel)[0] + ".png")
            try:
                m = process(full, dst, args.icons)
                rows.append({"file": rel, **m, "error": ""})
                print("OK  %-40s %-4s plain=%5.1f fs=%5.1f"
                      % (rel, m["category"], m["plain_same"], m["fs_same"]))
            except Exception as e:
                errors += 1
                rows.append({"file": rel, "category": "ERR", "w": 0, "h": 0,
                             "plain_colors": 0, "plain_same": 0, "fs_colors": 0,
                             "fs_same": 0, "processed": False, "error": str(e)})
                print("ERR %-40s %s" % (rel, e))

    report_root.mkdir(parents=True, exist_ok=True)
    csvp = report_root / "metrics_hmi565.csv"
    with open(csvp, "w", newline="", encoding="utf-8-sig") as f:
        w = csv.DictWriter(f, fieldnames=["file", "category", "w", "h",
                                          "plain_colors", "plain_same",
                                          "fs_colors", "fs_same", "processed", "error"])
        w.writeheader()
        w.writerows(rows)
    print("DONE %d 张, 错误 %d -> %s" % (len(rows), errors, csvp))
    sys.exit(1 if errors else 0)


if __name__ == "__main__":
    main()
