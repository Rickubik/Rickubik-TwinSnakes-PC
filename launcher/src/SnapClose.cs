// MGSTT 2.1 - the window turns to dust when it closes (our own effect,
// with no third-party program). The window's picture is taken, the window hidden, and a layered window (per-pixel alpha,
// UpdateLayeredWindow) shows the picture breaking into grains that drift up and to the right and fade, left to right
// with noise, in ~1.2 s. Any failure falls back to a plain close. MGSTT_SNAP=0: plain close.
// A second close request while the dust plays closes at once (the window never stays stuck).
using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Windows.Forms;

static class SnapClose
{
    public static bool Enabled => Environment.GetEnvironmentVariable("MGSTT_SNAP") != "0";

    [StructLayout(LayoutKind.Sequential)]
    struct Pt
    {
        public int X, Y;
        public Pt(int x, int y)
        {
            X = x;
            Y = y;
        }
    }
    [StructLayout(LayoutKind.Sequential)]
    struct Sz
    {
        public int W, H;
        public Sz(int w, int h)
        {
            W = w;
            H = h;
        }
    }
    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    struct Blend
    {
        public byte Op, Flags, Alpha, Format;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct BitmapInfoHeader
    {
        public int Size, Width, Height;
        public short Planes, BitCount;
        public int Compression, SizeImage, XPels, YPels, ClrUsed, ClrImportant;
    }
    [DllImport("user32.dll")]
    static extern bool UpdateLayeredWindow(IntPtr hwnd, IntPtr hdcDst, ref Pt dst, ref Sz size, IntPtr hdcSrc,
                                           ref Pt src, int key, ref Blend blend, int flags);
    [DllImport("user32.dll")]
    static extern IntPtr GetDC(IntPtr h);
    [DllImport("user32.dll")]
    static extern int ReleaseDC(IntPtr h, IntPtr dc);
    [DllImport("gdi32.dll")]
    static extern IntPtr CreateCompatibleDC(IntPtr hdc);
    [DllImport("gdi32.dll")]
    static extern bool DeleteDC(IntPtr hdc);
    [DllImport("gdi32.dll")]
    static extern IntPtr SelectObject(IntPtr hdc, IntPtr h);
    [DllImport("gdi32.dll")]
    static extern bool DeleteObject(IntPtr h);
    [DllImport("gdi32.dll")]
    static extern IntPtr CreateDIBSection(IntPtr hdc, ref BitmapInfoHeader bmi, uint usage, out IntPtr bits,
                                          IntPtr section, uint offset);

    sealed class Dust : Form
    {
        protected override CreateParams CreateParams
        {
            get {
                var p = base.CreateParams;
                p.ExStyle |= 0x00080000 /* LAYERED */ | 0x00000080 /* TOOLWINDOW */ | 0x00000020 /* TRANSPARENT */ |
                             0x08000000 /* NOACTIVATE */;
                return p;
            }
        }
        protected override bool ShowWithoutActivation => true;
        public Dust()
        {
            FormBorderStyle = FormBorderStyle.None;
            ShowInTaskbar = false;
            StartPosition = FormStartPosition.Manual;
            TopMost = true;
        }
    }

    // Plays the effect for `form` (already decided to close), then calls `done` (which really closes it).
    public static void Run(Form form, Action done)
    {
        if (Enabled && form.Visible && form.WindowState != FormWindowState.Minimized)
            UiSound.Play(UiSound.Kind.Snap);  // (the dust's own crackle, made in code: UiSound.cs)
        Bitmap shot = null;
        try
        {
            if (!Enabled || form.WindowState == FormWindowState.Minimized || !form.Visible)
            {
                done();
                return;
            }
            var b = form.Bounds;
            shot = new Bitmap(b.Width, b.Height, PixelFormat.Format32bppArgb);
            // (tests off the screen, MGSTT_OFFSCREEN=1: the window's own drawing instead of the screen)
            if (Environment.GetEnvironmentVariable("MGSTT_OFFSCREEN") == "1")
                form.DrawToBitmap(shot, new Rectangle(0, 0, b.Width, b.Height));
            else
                using (var g = Graphics.FromImage(shot)) g.CopyFromScreen(b.Location, Point.Empty, b.Size);
        }
        catch
        {
            shot?.Dispose();
            done();
            return;
        }
        Play(form, shot, done);
    }

    const int Cell = 4, PadR = 260, PadU = 180;

    // the window in cells of 4 pixels: when each one leaves, how fast and for how long it is seen
    sealed class Grains
    {
        public int Columns;
        public float[] Start, Vx, Vy, Life;
    }

    static Grains Scatter(int w, int h)
    {
        int cw = (w + Cell - 1) / Cell, ch = (h + Cell - 1) / Cell, n = cw * ch;
        var g = new Grains { Columns = cw, Start = new float[n], Vx = new float[n], Vy = new float[n],
                             Life = new float[n] };
        var rnd = new Random(1998);
        for (int j = 0; j < ch; j++)
            for (int i = 0; i < cw; i++)
            {
                int k = j * cw + i;
                // left to right, in noisy clumps (a coarse noise per 24 px cell), so the window crumbles in patches
                double clump = Hash(i / 6, j / 6);
                g.Start[k] = (float)(0.55 * i / cw + 0.30 * clump + 0.08 * rnd.NextDouble());
                g.Vx[k] = (float)(70 + 170 * rnd.NextDouble());
                g.Vy[k] = (float)(-(25 + 120 * rnd.NextDouble()));
                g.Life[k] = (float)(0.35 + 0.30 * rnd.NextDouble());
            }
        return g;
    }

    // one frame at t seconds: each cell of the window's picture (src, w x h) where it is by then (buf, W x H)
    static void DrawGrains(Grains g, double t, int[] src, int w, int h, int[] buf, int W, int H)
    {
        Array.Clear(buf, 0, buf.Length);
        for (int k = 0; k < g.Start.Length; k++)
        {
            float a = (float)(t - g.Start[k]);
            int ox = 0, oy = 0;
            float alpha = 1f;
            if (a > 0)
            {
                alpha = 1f - a / g.Life[k];
                if (alpha <= 0f) continue;
                ox = (int)(g.Vx[k] * a + 40f * a * a);
                oy = (int)(g.Vy[k] * a - 30f * a * a);
            }
            int ci = k % g.Columns, cj = k / g.Columns, x0 = ci * Cell, y0 = cj * Cell;
            int ax = (int)(alpha * 255f);
            for (int yy = 0; yy < Cell; yy++)
            {
                int sy = y0 + yy;
                if (sy >= h) break;
                int dy = sy + PadU + oy;
                if (dy < 0 || dy >= H) continue;
                int srow = sy * w, drow = dy * W;
                for (int xx = 0; xx < Cell; xx++)
                {
                    int sx = x0 + xx;
                    if (sx >= w) break;
                    int dx = sx + ox;
                    if (dx < 0 || dx >= W) continue;
                    int p = src[srow + sx];
                    if (ax >= 255)
                        buf[drow + dx] = p | unchecked((int)0xFF000000);
                    else
                    {
                        int rr = ((p >> 16) & 255) * ax / 255, gg = ((p >> 8) & 255) * ax / 255,
                            bb = (p & 255) * ax / 255;
                        buf[drow + dx] = (ax << 24) | (rr << 16) | (gg << 8) | bb;
                    }
                }
            }
        }
    }

    static void Play(Form form, Bitmap shot, Action done)
    {
        int w = shot.Width, h = shot.Height, W = w + PadR, H = h + PadU;
        var r0 = form.Bounds;
        int[] src = new int[w * h];
        {
            var bd = shot.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
            Marshal.Copy(bd.Scan0, src, 0, src.Length);
            shot.UnlockBits(bd);
            shot.Dispose();
        }
        var grains = Scatter(w, h);
        var dust = new Dust { Bounds = new Rectangle(r0.X, r0.Y - PadU, W, H) };
        IntPtr screen = IntPtr.Zero, mdc = IntPtr.Zero, dib = IntPtr.Zero, old = IntPtr.Zero, bits;
        var buf = new int[W * H];
        try
        {
            var bi = new BitmapInfoHeader { Size = 40, Width = W, Height = -H, Planes = 1, BitCount = 32 };
            screen = GetDC(IntPtr.Zero);
            mdc = CreateCompatibleDC(screen);
            dib = CreateDIBSection(screen, ref bi, 0, out bits, IntPtr.Zero, 0);
            if (dib == IntPtr.Zero) throw new Exception("dib");
            old = SelectObject(mdc, dib);
            dust.Show();
            form.Opacity = 0;  // (hidden at once: the dust takes its place)
            var clock = Stopwatch.StartNew();
            string frames = Environment.GetEnvironmentVariable("MGSTT_SNAP_FRAMES");
            int saved = 0;
            const double Total = 1.25;
            // (a WinForms Timer starved behind pending paints froze the dust on its first frame and the window
            // never closed; the effect now runs in its own short loop on this thread: the window is already hidden)
            dust.Update();
            while (true)
            {
                double t = clock.Elapsed.TotalSeconds;
                bool end = t >= Total;
                try
                {
                    if (!end)
                    {
                        DrawGrains(grains, t, src, w, h, buf, W, H);
                        Marshal.Copy(buf, 0, bits, buf.Length);
                        if (frames != null && saved < 4 &&
                            t >= 0.25 * (saved + 1))  // (MGSTT_SNAP_FRAMES=<prefix>: tests)
                            try
                            {
                                using (var bm = new Bitmap(W, H, W * 4, PixelFormat.Format32bppPArgb, bits))
                                    bm.Save(frames + "-" + saved + ".png");
                                saved++;
                            }
                            catch
                            {
                                saved++;
                            }
                        var dst = new Pt(dust.Left, dust.Top);
                        var sz = new Sz(W, H);
                        var sp = new Pt(0, 0);
                        var blend = new Blend { Op = 0, Flags = 0, Alpha = 255, Format = 1 /* AC_SRC_ALPHA */ };
                        UpdateLayeredWindow(dust.Handle, screen, ref dst, ref sz, mdc, ref sp, 0, ref blend,
                                            2 /* ULW_ALPHA */);
                    }
                }
                catch
                {
                    end = true;
                }
                if (!end)
                {
                    System.Threading.Thread.Sleep(8);
                    continue;
                }
                try
                {
                    SelectObject(mdc, old);
                    DeleteObject(dib);
                    DeleteDC(mdc);
                    ReleaseDC(IntPtr.Zero, screen);
                }
                catch (Exception ignored)
                {
                    Err.Ignore(ignored);
                }
                try
                {
                    dust.Close();
                    dust.Dispose();
                }
                catch (Exception ignored)
                {
                    Err.Ignore(ignored);
                }
                done();
                break;
            }
        }
        catch
        {
            try
            {
                if (old != IntPtr.Zero) SelectObject(mdc, old);
                if (dib != IntPtr.Zero) DeleteObject(dib);
                if (mdc != IntPtr.Zero) DeleteDC(mdc);
                if (screen != IntPtr.Zero) ReleaseDC(IntPtr.Zero, screen);
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
            try
            {
                dust.Dispose();
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
            done();
        }
    }

    static double Hash(int x, int y)
    {
        unchecked
        {
            uint h = (uint)(x * 374761393 + y * 668265263);
            h = (h ^ (h >> 13)) * 1274126177u;
            return ((h ^ (h >> 16)) & 0xFFFF) / 65535.0;
        }
    }
}
