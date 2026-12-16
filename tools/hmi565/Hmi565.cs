// Hmi565.cs - HMI 图片 RGB565(16bit) 预量化 + 蓝噪抖动工具
// 目的: 大彩屏为 RGB565 面板, 24bit PNG 直接被屏幕缩位会产生明显色阶.
//       本工具把 24bit 图预量化到 565 可精确表示的电平, 并用 64x64 蓝噪声抖动
//       在相邻电平间做空间混合, 消除色阶; 输出值本身就是 565 电平的精确 8bit 展开,
//       因此屏幕无论用截断还是四舍五入转 565, 都不会再引入额外误差.
// 用法: see usage. 全部像素操作走 LockBits + Marshal.Copy, 不使用 GetPixel/SetPixel.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;

namespace Hmi565
{
    sealed class Options
    {
        public bool Gate;            // 平坦区抑制抖动(默认关闭)
        public double GateThresh = 1.5;
        public int MaskSize = 64;
        public bool Serpentine;      // 仅保留接口, 蓝噪不需要
        public double Amp = 1.0;     // 抖动强度系数(1.0 = 一个电平步长)
        public bool Verbose;
    }

    sealed class Stats
    {
        public long Pixels;
        public double SumResidBefore; // 单位: 电平步长
        public double SumResidAfter;
        public int MaxBandsBefore;    // 单通道最大色阶数估计(全图不同值个数, 参考)
        public int ColorsBefore = -1;
        public int ColorsAfter = -1;
    }

    static class Program
    {
        const int MaskN = 64;
        static float[] s_mask;

        static int Main(string[] args)
        {
            if (args.Length == 0) { Console.WriteLine(Usage); return 2; }
            try
            {
                string mode = args[0].ToLowerInvariant();
                var opt = new Options();
                var files = new List<string>();
                string outPath = null;
                string crop = null;
                int zoom = 4;

                for (int i = 1; i < args.Length; i++)
                {
                    string a = args[i];
                    if (a == "--gate") opt.Gate = true;
                    else if (a == "--amp" && i + 1 < args.Length) opt.Amp = double.Parse(args[++i], CultureInfo.InvariantCulture);
                    else if (a == "--gate-thresh" && i + 1 < args.Length) opt.GateThresh = double.Parse(args[++i], CultureInfo.InvariantCulture);
                    else if (a == "--out" && i + 1 < args.Length) outPath = args[++i];
                    else if (a == "--crop" && i + 1 < args.Length) crop = args[++i];
                    else if (a == "--zoom" && i + 1 < args.Length) zoom = int.Parse(args[++i], CultureInfo.InvariantCulture);
                    else if (a == "--verbose") opt.Verbose = true;
                    else files.Add(a);
                }

                switch (mode)
                {
                    case "analyze": return Analyze(files);
                    case "convert": return ConvertFiles(files, outPath, opt);
                    case "preview": return Preview(files, outPath, crop, zoom, opt);
                    case "mask": return DumpMask(outPath);
                    case "probe": return Probe(files);
                    default: Console.WriteLine(Usage); return 2;
                }
            }
            catch (Exception ex)
            {
                Console.Error.WriteLine("ERROR: " + ex.Message);
                return 1;
            }
        }

        const string Usage =
@"Hmi565 - HMI 图片 RGB565 预量化+蓝噪抖动
  analyze <img...>                          统计色阶/残差, 判断是否需要抖动
  convert <img...> [--out DIR] [--gate]     转换(默认原地覆盖, --out 输出到目录)
  preview <img> --out FILE [--crop x,y,w,h] [--zoom N]   生成原图/裸565/抖动 三联对比图
  mask [--out FILE]                         导出蓝噪掩膜(调试用)";

        // ---------------- 蓝噪声掩膜 (void-and-cluster) ----------------
        static float[] GetMask(int n)
        {
            if (n == MaskN && s_mask != null) return s_mask;
            s_mask = BuildBlueNoise(n);
            return s_mask;
        }

        static float[] BuildBlueNoise(int n)
        {
            int N = n * n;
            var rnd = new Random(20261213);
            var bin = new bool[N];
            int count = Math.Max(16, (int)(N * 0.1));
            // 初始随机二值图 ~10%
            int placed = 0;
            while (placed < count)
            {
                int p = rnd.Next(N);
                if (!bin[p]) { bin[p] = true; placed++; }
            }

            var energy = new float[N];
            const double sigma = 1.5;
            int radius = (int)Math.Ceiling(sigma * 3);
            AddAll(energy, bin, n, sigma, radius);

            // 松弛: 反复把最紧的簇移到最大的洞
            int guard = 40 * N;
            int idx = 0;
            while (guard-- > 0)
            {
                int cluster = FindMax(energy, bin, true);
                bin[cluster] = false; ApplyKernel(energy, cluster, n, sigma, radius, -1f);
                int hole = FindMax(energy, bin, false);
                bin[hole] = true; ApplyKernel(energy, hole, n, sigma, radius, 1f);
                idx++;
                if (hole == cluster) break;
            }

            // 第一遍: 逐个移除最紧簇, 逆序赋 rank
            int[] order = new int[N];
            int cnt = 0;
            for (int i = 0; i < N; i++) if (bin[i]) cnt++;
            var cur = (bool[])bin.Clone();
            int rank = cnt - 1;
            var rankOf = new int[N];
            for (int i = 0; i < N; i++) rankOf[i] = -1;
            while (rank >= 0)
            {
                int c = FindMax(energy, cur, true);
                if (c < 0) break;
                rankOf[c] = rank--;
                cur[c] = false; ApplyKernel(energy, c, n, sigma, radius, -1f);
            }
            // 第二遍: 逐个填入最大洞, 顺序赋 rank
            rank = cnt;
            while (rank < N)
            {
                int h = FindMax(energy, cur, false);
                rankOf[h] = rank++;
                cur[h] = true; ApplyKernel(energy, h, n, sigma, radius, 1f);
            }

            var mask = new float[N];
            for (int i = 0; i < N; i++)
            {
                int r = rankOf[i];
                if (r < 0) r = 0;
                mask[i] = (r + 0.5f) / N;
            }
            return mask;
        }

        static void AddAll(float[] energy, bool[] bin, int n, double sigma, int radius)
        {
            for (int i = 0; i < bin.Length; i++)
                if (bin[i]) ApplyKernel(energy, i, n, sigma, radius, 1f);
        }

        static void ApplyKernel(float[] energy, int p, int n, double sigma, int radius, float sign)
        {
            int px = p % n, py = p / n;
            double two = 2.0 * sigma * sigma;
            for (int dy = -radius; dy <= radius; dy++)
            {
                int yy = ((py + dy) % n + n) % n;
                for (int dx = -radius; dx <= radius; dx++)
                {
                    int xx = ((px + dx) % n + n) % n;
                    double d2 = dx * dx + dy * dy;
                    double g = Math.Exp(-d2 / two);
                    energy[yy * n + xx] += sign * (float)g;
                }
            }
        }

        static int FindMax(float[] energy, bool[] bin, bool wantSet)
        {
            // wantSet: 在属于 bin 的点里找能量最大; 否则在不属于 bin 的点里找能量最小
            int best = -1;
            float bv = wantSet ? float.MinValue : float.MaxValue;
            for (int i = 0; i < energy.Length; i++)
            {
                if (bin[i] != wantSet) continue;
                float e = energy[i];
                if (wantSet) { if (e > bv) { bv = e; best = i; } }
                else { if (e < bv) { bv = e; best = i; } }
            }
            return best;
        }

        // ---------------- 转换核心 ----------------
        // 565 可精确表示的 8bit 展开值(位复制), 与硬件一致
        static int Expand(int q, int bits)
        {
            if (bits == 5) return (q << 3) | (q >> 2);
            return (q << 2) | (q >> 4);
        }

        // 把 8bit 值量化到 565 电平, round=是否四舍五入(仅统计/模拟用)
        static int QuantizeNaive(int v, int bits, bool round)
        {
            int step = bits == 5 ? 8 : 4;
            int q = round ? (v + step / 2) / step : v / step;
            if (q < 0) q = 0;
            int max = (1 << bits) - 1;
            if (q > max) q = max;
            return Expand(q, bits);
        }

        sealed class ImgData
        {
            public int W, H, Stride;
            public bool HasAlpha;
            public byte[] Buf; // 32bppArgb BGRA
        }

        static ImgData Load(Bitmap src)
        {
            var d = new ImgData();
            d.W = src.Width; d.H = src.Height;
            d.HasAlpha = (src.PixelFormat & PixelFormat.Alpha) != 0;
            var bmp = new Bitmap(d.W, d.H, PixelFormat.Format32bppArgb);
            using (var g = Graphics.FromImage(bmp))
            {
                g.CompositingMode = CompositingMode.SourceCopy;
                g.InterpolationMode = InterpolationMode.NearestNeighbor;
                g.PixelOffsetMode = PixelOffsetMode.Half;
                g.DrawImage(src, new Rectangle(0, 0, d.W, d.H));
            }
            var rect = new Rectangle(0, 0, d.W, d.H);
            BitmapData bd = bmp.LockBits(rect, ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
            d.Stride = bd.Stride;
            d.Buf = new byte[bd.Stride * d.H];
            Marshal.Copy(bd.Scan0, d.Buf, 0, d.Buf.Length);
            bmp.UnlockBits(bd);
            bmp.Dispose();
            return d;
        }

        static Bitmap Save(ImgData d, bool keepAlpha)
        {
            var pf = keepAlpha ? PixelFormat.Format32bppArgb : PixelFormat.Format24bppRgb;
            var bmp = new Bitmap(d.W, d.H, pf);
            var rect = new Rectangle(0, 0, d.W, d.H);
            BitmapData bd = bmp.LockBits(rect, ImageLockMode.WriteOnly, pf);
            int bpp = keepAlpha ? 4 : 3;
            var outBuf = new byte[bd.Stride * d.H];
            for (int y = 0; y < d.H; y++)
            {
                int srow = y * d.Stride, drow = y * bd.Stride;
                if (keepAlpha)
                    Buffer.BlockCopy(d.Buf, srow, outBuf, drow, d.W * 4);
                else
                    for (int x = 0; x < d.W; x++)
                    {
                        int s = srow + x * 4, o = drow + x * 3;
                        outBuf[o] = d.Buf[s]; outBuf[o + 1] = d.Buf[s + 1]; outBuf[o + 2] = d.Buf[s + 2];
                    }
            }
            Marshal.Copy(outBuf, 0, bd.Scan0, outBuf.Length);
            bmp.UnlockBits(bd);
            return bmp;
        }

        // 平坦区抑制用的低频梯度幅值图
        static float[] BuildAmpMap(ImgData d, double thresh)
        {
            int W = d.W, H = d.H;
            var luma = new float[W * H];
            for (int y = 0; y < H; y++)
            {
                int row = y * d.Stride;
                for (int x = 0; x < W; x++)
                {
                    int o = row + x * 4;
                    luma[y * W + x] = 0.299f * d.Buf[o + 2] + 0.587f * d.Buf[o + 1] + 0.114f * d.Buf[o];
                }
            }
            // 9x9 盒均值(积分图)
            var integ = new double[(W + 1) * (H + 1)];
            for (int y = 0; y < H; y++)
            {
                double rs = 0;
                for (int x = 0; x < W; x++)
                {
                    rs += luma[y * W + x];
                    integ[(y + 1) * (W + 1) + (x + 1)] = integ[y * (W + 1) + (x + 1)] + rs;
                }
            }
            Func<int, int, float> mean = delegate(int x, int y)
            {
                int r = 4;
                int x0 = Math.Max(0, x - r), x1 = Math.Min(W, x + r + 1);
                int y0 = Math.Max(0, y - r), y1 = Math.Min(H, y + r + 1);
                double s = integ[y1 * (W + 1) + x1] - integ[y0 * (W + 1) + x1] - integ[y1 * (W + 1) + x0] + integ[y0 * (W + 1) + x0];
                return (float)(s / ((x1 - x0) * (y1 - y0)));
            };
            var amp = new float[W * H];
            for (int y = 0; y < H; y++)
                for (int x = 0; x < W; x++)
                {
                    float gx = Math.Abs(mean(Math.Min(W - 1, x + 4), y) - mean(Math.Max(0, x - 4), y));
                    float gy = Math.Abs(mean(x, Math.Min(H - 1, y + 4)) - mean(x, Math.Max(0, y - 4)));
                    float g = Math.Max(gx, gy);
                    float a = (float)(g / thresh);
                    amp[y * W + x] = a > 1f ? 1f : a;
                }
            return amp;
        }

        static Stats ProcessInPlace(ImgData d, Options opt)
        {
            int W = d.W, H = d.H;
            var st = new Stats { Pixels = (long)W * H };
            float[] mask = GetMask(MaskN);
            float[] ampMap = opt.Gate ? BuildAmpMap(d, opt.GateThresh) : null;
            int[] bits = { 5, 6, 5 }; // B,G,R 顺序(内存为 BGRA), 对应 bits[0]=B
            double[] resid = new double[3];

            for (int y = 0; y < H; y++)
            {
                int row = y * d.Stride;
                for (int x = 0; x < W; x++)
                {
                    int o = row + x * 4;
                    float amp = ampMap == null ? 1f : ampMap[y * W + x];
                    float m = mask[(y % MaskN) * MaskN + (x % MaskN)] - 0.5f;
                    for (int c = 0; c < 3; c++)
                    {
                        int b = bits[c];
                        int step = b == 5 ? 8 : 4;
                        double v = d.Buf[o + c];
                        // 记录裸量化残差(未抖动前)
                        int q0 = (int)Math.Round(v / step);
                        if (q0 < 0) q0 = 0;
                        if (q0 > (1 << b) - 1) q0 = (1 << b) - 1;
                        resid[c] += Math.Abs(v - Expand(q0, b)) / step;

                        double vd = v + m * step * opt.Amp * amp;
                        int q = (int)Math.Round(vd / step);
                        if (q < 0) q = 0;
                        if (q > (1 << b) - 1) q = (1 << b) - 1;
                        d.Buf[o + c] = (byte)Expand(q, b);
                    }
                }
            }
            st.SumResidBefore = resid[0] + resid[1] + resid[2];
            return st;
        }

        // ---------------- 命令 ----------------
        static int Analyze(List<string> files)
        {
            Console.WriteLine("file\tWxH\talpha\tcolorsBefore\tcolorsNaive565\tresidBefore(step)\tflatOffLevel%");
            foreach (string f in files)
                foreach (var item in ExpandInputs(f))
                    AnalyzeOne(item);
            return 0;
        }

        static void AnalyzeOne(string path)
        {
            using (var src = new Bitmap(path))
            {
                var d = Load(src);
                var set = new HashSet<int>();
                var setQ = new HashSet<int>();
                double resid = 0;
                long flatOff = 0;
                int step5 = 8, step6 = 4;
                // 为判定"平坦但不在电平上"的区域, 统计 5x5 内极差<=1 的窗
                for (int y = 0; y < d.H; y++)
                {
                    int row = y * d.Stride;
                    for (int x = 0; x < d.W; x++)
                    {
                        int o = row + x * 4;
                        int r = d.Buf[o + 2], g = d.Buf[o + 1], b = d.Buf[o];
                        set.Add((r << 16) | (g << 8) | b);
                        int rq = QuantizeNaive(r, 5, false), gq = QuantizeNaive(g, 6, false), bq = QuantizeNaive(b, 5, false);
                        setQ.Add((rq << 16) | (gq << 8) | bq);
                        double e = Math.Abs(r - rq) / (double)step5 + Math.Abs(g - gq) / (double)step6 + Math.Abs(b - bq) / (double)step5;
                        resid += e / 3.0;
                        if (y >= 2 && y < d.H - 2 && x >= 2 && x < d.W - 2)
                        {
                            // 局部极差
                            int mn = 255, mx = 0;
                            for (int dy = -2; dy <= 2; dy++)
                                for (int dx = -2; dx <= 2; dx++)
                                {
                                    int oo = (y + dy) * d.Stride + (x + dx) * 4;
                                    int v = (d.Buf[oo + 2] * 299 + d.Buf[oo + 1] * 587 + d.Buf[oo] * 114) / 1000;
                                    if (v < mn) mn = v;
                                    if (v > mx) mx = v;
                                }
                            if (mx - mn <= 1 && e / 3.0 > 0.20) flatOff++;
                        }
                    }
                }
                Console.WriteLine(string.Format(CultureInfo.InvariantCulture,
                    "{0}\t{1}x{2}\t{3}\t{4}\t{5}\t{6:F3}\t{7:F2}",
                    Path.GetFileName(path), d.W, d.H, d.HasAlpha ? "Y" : "-",
                    set.Count, setQ.Count, resid / ((double)d.W * d.H), 100.0 * flatOff / ((double)d.W * d.H)));
            }
        }

        static IEnumerable<string> ExpandInputs(string f)
        {
            if (Directory.Exists(f))
                foreach (string p in Directory.GetFiles(f, "*.png", SearchOption.AllDirectories))
                    yield return p;
            else
                yield return f;
        }

        static int ConvertFiles(List<string> files, string outDir, Options opt)
        {
            if (files.Count == 0) { Console.WriteLine("no input"); return 2; }
            Console.WriteLine("in\tout\tKB-before\tKB-after\tresidBefore");
            foreach (string f in files)
                foreach (string path in ExpandInputs(f))
                {
                    string target;
                    if (outDir != null)
                    {
                        Directory.CreateDirectory(outDir);
                        target = Path.Combine(outDir, Path.GetFileName(path));
                    }
                    else target = path;

                    long before = new FileInfo(path).Length;
                    using (var src = new Bitmap(path))
                    {
                        var d = Load(src);
                        bool alpha = d.HasAlpha;
                        var st = ProcessInPlace(d, opt);
                        using (var outp = Save(d, alpha))
                        {
                            // 先写临时文件再替换, 避免半截文件
                            string tmp = target + ".tmp.png";
                            outp.Save(tmp, ImageFormat.Png);
                            if (File.Exists(target)) File.Delete(target);
                            File.Move(tmp, target);
                        }
                        long after = new FileInfo(target).Length;
                        Console.WriteLine(string.Format(CultureInfo.InvariantCulture,
                            "{0}\t{1}\t{2:F1}\t{3:F1}\t{4:F3}",
                            Path.GetFileName(path), target, before / 1024.0, after / 1024.0, st.SumResidBefore / st.Pixels / 3.0));
                    }
                }
            return 0;
        }

        static int Preview(List<string> files, string outFile, string cropSpec, int zoom, Options opt)
        {
            if (files.Count == 0 || outFile == null) { Console.WriteLine("preview needs <img> --out FILE"); return 2; }
            string path = files[0];
            using (var src = new Bitmap(path))
            {
                int W = src.Width, H = src.Height;
                var dOrig = Load(src);
                var dNaive = Load(src);
                var dDith = Load(src);

                // 裸 565(截断, 屏幕当前表现)
                for (int y = 0; y < dNaive.H; y++)
                {
                    int row = y * dNaive.Stride;
                    for (int x = 0; x < dNaive.W; x++)
                    {
                        int o = row + x * 4;
                        dNaive.Buf[o] = (byte)QuantizeNaive(dNaive.Buf[o], 5, false);
                        dNaive.Buf[o + 1] = (byte)QuantizeNaive(dNaive.Buf[o + 1], 6, false);
                        dNaive.Buf[o + 2] = (byte)QuantizeNaive(dNaive.Buf[o + 2], 5, false);
                    }
                }
                ProcessInPlace(dDith, opt);

                int cx = 0, cy = 0, cw = W, ch = H;
                if (cropSpec != null)
                {
                    string[] p = cropSpec.Split(',');
                    cx = int.Parse(p[0]); cy = int.Parse(p[1]); cw = int.Parse(p[2]); ch = int.Parse(p[3]);
                }
                cw = Math.Min(cw, W - cx); ch = Math.Min(ch, H - cy);

                int labelH = 28;
                int outW = cw * zoom;
                int outH = (ch * zoom + labelH) * 3;
                using (var canvas = new Bitmap(outW, outH, PixelFormat.Format24bppRgb))
                using (var g = Graphics.FromImage(canvas))
                using (var fnt = new Font("Consolas", 16f, FontStyle.Bold))
                {
                    g.Clear(Color.White);
                    g.InterpolationMode = InterpolationMode.NearestNeighbor;
                    g.PixelOffsetMode = PixelOffsetMode.Half;
                    string[] labels = { "A) source 24bit", "B) naive 565 (current screen)", "C) 565 + blue-noise dither" };
                    ImgData[] data = { dOrig, dNaive, dDith };
                    for (int k = 0; k < 3; k++)
                    {
                        int yTop = k * (ch * zoom + labelH);
                        using (var bmp = Save(data[k], false))
                            g.DrawImage(bmp, new Rectangle(0, yTop + labelH, outW, ch * zoom),
                                new Rectangle(cx, cy, cw, ch), GraphicsUnit.Pixel);
                        g.DrawString(labels[k], fnt, Brushes.Black, 6, yTop + 3);
                        g.DrawLine(Pens.Gray, 0, yTop + labelH - 1, outW, yTop + labelH - 1);
                    }
                    canvas.Save(outFile, ImageFormat.Png);
                }
                Console.WriteLine("preview -> " + outFile + "  (" + outW + "x" + outH + ")");
            }
            return 0;
        }

        static int Probe(List<string> files)
        {
            foreach (string f in files)
            {
                using (var src = new Bitmap(f))
                {
                    var d = Load(src);
                    long n = 0, m8 = 0, m4 = 0;
                    var hist = new long[8];
                    for (int y = 0; y < d.H; y++)
                        for (int x = 0; x < d.W; x++)
                        {
                            int o = y * d.Stride + x * 4;
                            for (int c = 0; c < 3; c++)
                            {
                                int v = d.Buf[o + c];
                                hist[v % 8]++; n++;
                                if (v % 8 != 0) m8++;
                                if (v % 4 != 0) m4++;
                            }
                        }
                    Console.WriteLine(Path.GetFileName(f) + "  n=" + n +
                        "  v%8!=0=" + (100.0 * m8 / n).ToString("F2", CultureInfo.InvariantCulture) + "%" +
                        "  v%4!=0=" + (100.0 * m4 / n).ToString("F2", CultureInfo.InvariantCulture) + "%");
                    var sb = new System.Text.StringBuilder("  mod8:");
                    for (int i = 0; i < 8; i++) sb.Append(" " + (100.0 * hist[i] / n).ToString("F2", CultureInfo.InvariantCulture));
                    Console.WriteLine(sb.ToString());
                    var sb2 = new System.Text.StringBuilder("  row200 x100..111: ");
                    for (int x = 100; x < 112; x++)
                    {
                        int o = 200 * d.Stride + x * 4;
                        sb2.Append("(" + d.Buf[o + 2] + "," + d.Buf[o + 1] + "," + d.Buf[o] + ")");
                    }
                    Console.WriteLine(sb2.ToString());
                }
            }
            return 0;
        }

        static int DumpMask(string outFile)
        {
            int n = MaskN;
            float[] m = GetMask(n);
            using (var bmp = new Bitmap(n, n, PixelFormat.Format24bppRgb))
            {
                var rect = new Rectangle(0, 0, n, n);
                BitmapData bd = bmp.LockBits(rect, ImageLockMode.WriteOnly, PixelFormat.Format24bppRgb);
                var buf = new byte[bd.Stride * n];
                for (int y = 0; y < n; y++)
                    for (int x = 0; x < n; x++)
                    {
                        byte v = (byte)Math.Max(0, Math.Min(255, (int)(m[y * n + x] * 255)));
                        int o = y * bd.Stride + x * 3;
                        buf[o] = v; buf[o + 1] = v; buf[o + 2] = v;
                    }
                Marshal.Copy(buf, 0, bd.Scan0, buf.Length);
                bmp.UnlockBits(bd);
                if (outFile != null) bmp.Save(outFile, ImageFormat.Png);
                Console.WriteLine("mask ok" );
            }
            return 0;
        }
    }
}
