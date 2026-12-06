# -*- coding: utf-8 -*-
# ---------------------------------------------------------------------------
# 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
# ---------------------------------------------------------------------------
# 功率标定反查参考模型: 分段线性 vs PCHIP(单调三次 Hermite) 对照 + 固件定标点断言。
# 用途: 改 MainApp/MainAppLib.c 的 fitLaserToCode()/prv_pwrCalRatio() 后, 跑本脚本确认
#       固件行为与参考模型一致(见 AI_RULES.md 第 24 章第 12 条、Doc/软件缺陷列表.md DEF-PWR-*)。
# 用法: py tools/pwr_cal_check.py        (断言失败时退出码非 0)
# 口径: 表值单位为 0.1 W; 第 k 点对应 DAC 满量程的 5*(k+1)%; DAC 12 位满量程 4095。

TAB = [1, 8, 18, 28, 37, 47, 57, 67, 76, 86, 96, 105, 114, 123, 132, 141, 151, 160, 167, 169]
N = len(TAB)
STEP = 0.05                              # 相邻标定点 DAC 比例步长(5%)
X = [STEP * (i + 1) for i in range(N)]   # 0.05 .. 1.00
Y = [float(v) for v in TAB]              # 0.1 W
DACMAX = 4095
PMAX10 = 150                             # 板级 CONFIG_MAX_LASER_POWER_CH0, 固件把 power 夹到此值(表顶 16.9W 不可达)


def x_of_lin(p):
    if p <= 0:
        return 0.0
    if p <= Y[0]:                        # 首段 0 W..首点 线性, 分母是半格
        return p / Y[0] * STEP
    for k in range(N - 1):
        if p <= Y[k + 1]:
            return X[k] + (p - Y[k]) / (Y[k + 1] - Y[k]) * STEP
    return 1.0


def slopes():
    h = [Y[k + 1] - Y[k] for k in range(N - 1)]
    d = [STEP / h[k] for k in range(N - 1)]
    m = [0.0] * N
    m[0] = ((2 * h[0] + h[1]) * d[0] - h[0] * d[1]) / (h[0] + h[1])
    if m[0] * d[0] <= 0:
        m[0] = 0.0
    elif abs(m[0]) > 3 * abs(d[0]):
        m[0] = 3 * d[0]
    m[N - 1] = ((2 * h[N - 2] + h[N - 3]) * d[N - 2] - h[N - 2] * d[N - 3]) / (h[N - 2] + h[N - 3])
    if m[N - 1] * d[N - 2] <= 0:
        m[N - 1] = 0.0
    elif abs(m[N - 1]) > 3 * abs(d[N - 2]):
        m[N - 1] = 3 * d[N - 2]
    for k in range(1, N - 1):
        if d[k - 1] * d[k] <= 0:
            m[k] = 0.0
        else:
            w1 = 2 * h[k] + h[k - 1]
            w2 = h[k] + 2 * h[k - 1]
            m[k] = (w1 + w2) / (w1 / d[k - 1] + w2 / d[k])
    return h, m


H, M = slopes()


def x_of_pchip(p):
    if p <= 0:
        return 0.0
    if p <= Y[0]:
        return p / Y[0] * STEP
    for k in range(N - 1):
        if p <= Y[k + 1]:
            hk = H[k]
            s = (p - Y[k]) / hk
            s2 = s * s
            s3 = s2 * s
            h00 = 2 * s3 - 3 * s2 + 1
            h10 = s3 - 2 * s2 + s
            h01 = -2 * s3 + 3 * s2
            h11 = s3 - s2
            return h00 * X[k] + h10 * hk * M[k] + h01 * X[k + 1] + h11 * hk * M[k + 1]
    return 1.0


def to_code(x):
    return max(0, min(DACMAX, int(x * DACMAX + 0.5)))


def old_x_of_lin(p):                     # DEF-PWR-001: 首段分母错用 0.1
    return p / (Y[0] / 0.1)


def main():
    prev_l = prev_p = -1
    mono_l = mono_p = True
    maxd = 0
    for p10 in range(1, PMAX10 + 1):     # 只比到 pmax: 表顶 16.9W 在固件侧被夹到 15.0W, 不参与断言
        p = float(p10)
        cl = to_code(x_of_lin(p))
        cp = to_code(x_of_pchip(p))
        mono_l = mono_l and cl >= prev_l
        mono_p = mono_p and cp >= prev_p
        prev_l, prev_p = cl, cp
        maxd = max(maxd, abs(cp - cl))

    print("lin monotonic=%s  pchip monotonic=%s  max|diff|=%d LSB" % (mono_l, mono_p, maxd))
    print("first point 0.1W: lin=%d pchip=%d old(bug)=%d" %
          (to_code(x_of_lin(1)), to_code(x_of_pchip(1)), to_code(old_x_of_lin(1))))

    # 固件定标点(与上板 pwr 实测对齐)
    cases = [(1, 205), (5, 329), (10, 455), (20, 655), (50, 1290),
             (80, 1926), (100, 2342), (125, 2912), (150, 3459)]
    bad = 0
    for p10, want in cases:
        got = to_code(x_of_pchip(float(p10)))
        flag = "ok" if got == want else "MISMATCH"
        if got != want:
            bad += 1
        print("  %5.1f W -> %4d (expect %4d) %s" % (p10 / 10.0, got, want, flag))

    # 表末点 = 满码(DAC 100%)对应功率, 必须给满码
    top = int(Y[N - 1])
    tcode = to_code(x_of_pchip(float(top)))
    print("  %5.1f W -> %4d (expect %4d) full-code point %s" %
          (top / 10.0, tcode, DACMAX, "ok" if tcode == DACMAX else "MISMATCH"))
    if tcode != DACMAX:
        bad += 1

    assert mono_l and mono_p, "interpolation not monotonic"
    assert maxd <= 16, "lin/pchip differ more than 16 LSB"
    assert bad == 0, "%d firmware calibration points mismatched" % bad
    print("all checks passed")


if __name__ == "__main__":
    main()