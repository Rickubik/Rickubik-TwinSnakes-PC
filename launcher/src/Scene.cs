// MGSTT 2.1 - the animated backdrop (a GDI DIB section) and the hit areas of the window's controls.
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows.Forms;

// ---------------------------------------------------------------------------------------------------------------------
// animated backdrop: a double helix (the title's snakes), Shadow Moses snow, a tactical grid, a scan line. Half resolution.
// ---------------------------------------------------------------------------------------------------------------------
sealed class Scene : IDisposable
{
    Bitmap frame, vignette;
    // the frame lives in a GDI DIB section: the window stretches it with StretchBlt (GDI+'s DrawImage took 75-81
    // ms a frame to scale it at 1680x990 - the installer's "1 fps")
    IntPtr dib = IntPtr.Zero;
    public IntPtr Dib => dib;
    public int FrameW => frame?.Width ?? 0;
    public int FrameH => frame?.Height ?? 0;
    [StructLayout(LayoutKind.Sequential)]
    struct BitmapInfoHeader
    {
        public int biSize, biWidth, biHeight;
        public short biPlanes, biBitCount;
        public int biCompression, biSizeImage, biXPelsPerMeter, biYPelsPerMeter, biClrUsed, biClrImportant;
    }
    [DllImport("gdi32.dll")]
    static extern IntPtr CreateDIBSection(IntPtr hdc, ref BitmapInfoHeader bmi, uint usage, out IntPtr bits,
                                          IntPtr section, uint offset);
    [DllImport("gdi32.dll")]
    internal static extern bool DeleteObject(IntPtr h);
    TextureBrush scan;
    readonly float[] snowX = new float[90], snowY = new float[90], snowZ = new float[90];
    public static readonly Color Red = Color.FromArgb(196, 22, 34), Teal = Color.FromArgb(42, 214, 200),
                                 Ink = Color.FromArgb(226, 236, 232);

    public Scene()
    {
        var ph = HelixTable.Phase;
        for (int i = 0; i < snowX.Length; i++)
        {
            snowX[i] = (ph[i % ph.Length] - 0.5f) * 2f;
            snowY[i] = (ph[(i * 7 + 3) % ph.Length] - 0.5f) * 2f;
            snowZ[i] = ph[(i * 13 + 5) % ph.Length] * 2f - 1f;
        }
        var sb = new Bitmap(1, 3);
        sb.SetPixel(0, 0, Color.FromArgb(0, 0, 0, 0));
        sb.SetPixel(0, 1, Color.FromArgb(0, 0, 0, 0));
        sb.SetPixel(0, 2, Color.FromArgb(38, 0, 0, 0));
        scan = new TextureBrush(sb);
    }

    void Ensure(int w, int h)
    {
        if (frame != null && frame.Width == w && frame.Height == h) return;
        frame?.Dispose();
        vignette?.Dispose();
        if (dib != IntPtr.Zero) DeleteObject(dib);
        var bi = new BitmapInfoHeader { biSize = 40, biWidth = w, biHeight = -h, biPlanes = 1, biBitCount = 32 };
        dib = CreateDIBSection(IntPtr.Zero, ref bi, 0, out IntPtr bits, IntPtr.Zero, 0);
        frame = dib != IntPtr.Zero ? new Bitmap(w, h, w * 4, System.Drawing.Imaging.PixelFormat.Format32bppPArgb, bits)
                                   : new Bitmap(w, h, System.Drawing.Imaging.PixelFormat.Format32bppPArgb);
        vignette = new Bitmap(w, h, System.Drawing.Imaging.PixelFormat.Format32bppPArgb);
        using var g = Graphics.FromImage(vignette);
        using var path = new GraphicsPath();
        path.AddEllipse(-w * 0.25f, -h * 0.35f, w * 1.5f, h * 1.7f);
        using var br = new PathGradientBrush(path) { CenterColor = Color.FromArgb(0, 0, 0, 0),
                                                     SurroundColors = new[] { Color.FromArgb(148, 2, 5, 7) } };
        g.Clear(Color.FromArgb(148, 2, 5, 7));
        g.FillPath(br, path);
        g.FillRectangle(scan, 0, 0, w, h);  // (the scan lines baked in)
    }

    // t: seconds; focus: the window is active (full motion) or not (slower)
    public Bitmap Render(int w, int h, double t, float hueShift)
    {
        Ensure(Math.Max(64, w), Math.Max(48, h));
        w = frame.Width;
        h = frame.Height;
        using var g = Graphics.FromImage(frame);
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.CompositingQuality = CompositingQuality.HighSpeed;
        using (var bg = new LinearGradientBrush(new Rectangle(0, 0, w, h), Color.FromArgb(17, 34, 40),
                                                Color.FromArgb(6, 12, 16), 90f)) g.FillRectangle(bg, 0, 0, w, h);
        // tactical grid with a slow drift
        using (var gp = new Pen(Color.FromArgb(14, 120, 200, 190), 1f))
        {
            float step = h / 9f, off = (float)(t * 4 % step);
            for (float x = -off; x < w; x += step) g.DrawLine(gp, x, 0, x, h);
            for (float y = off; y < h; y += step) g.DrawLine(gp, 0, y, w, y);
        }
        // the double helix: two strands around a horizontal axis, depth by the cosine
        float cy = h * 0.56f, amp = h * 0.27f, k = 2f * (float)Math.PI / (w * 0.62f);
        double spin = t * 0.55;
        var ph = HelixTable.Phase;
        for (int pass = 0; pass < 2; pass++)  // back halves first, then the front ones
            for (int s = 0; s < 2; s++)
            {
                Color c = s == 0 ? Shift(Red, hueShift) : Shift(Teal, -hueShift);
                float prevX = 0, prevY = 0, prevZ = 0;
                for (int i = 0; i <= 120; i++)
                {
                    float x = -w * 0.05f + i * (w * 1.1f / 120f);
                    double a = x * k + spin + s * Math.PI;
                    float y = cy + (float)Math.Sin(a) * amp * (0.86f + 0.14f * (float)Math.Sin(t * 0.3 + i * 0.05));
                    float z = (float)Math.Cos(a);
                    if (i > 0 && ((z + prevZ) * 0.5f < 0) == (pass == 0))
                    {
                        float depth = ((z + prevZ) * 0.5f + 1f) * 0.5f;
                        float width = 2.2f + depth * h * 0.032f;
                        int alpha = (int)(46 + depth * 174);
                        using var pen = new Pen(Color.FromArgb(alpha, c), width) { StartCap = LineCap.Round,
                                                                                   EndCap = LineCap.Round };
                        g.DrawLine(pen, prevX, prevY, x, y);
                        // scales: offsets from the helix phase table
                        float sc = ph[(i + s * 64) % ph.Length];
                        if (sc > 0.82f)
                        {
                            using var dot = new SolidBrush(Color.FromArgb((int)(40 + depth * 170), Lighten(c, 0.45f)));
                            float r = 0.8f + depth * h * 0.008f;
                            g.FillEllipse(dot, x - r, y - r + (sc - 0.91f) * width, r * 2, r * 2);
                        }
                    }
                    prevX = x;
                    prevY = y;
                    prevZ = z;
                }
            }
        // snow (Shadow Moses): slow fall, parallax by depth
        using (var snow = new SolidBrush(Color.FromArgb(150, 220, 235, 240))) for (int i = 0; i < snowX.Length; i++)
        {
            float d = (snowZ[i] + 1f) * 0.5f;
            float yy = (float)(((snowY[i] + 1) * 0.5 + t * (0.02 + 0.05 * d)) % 1.0);
            float xx = (float)(((snowX[i] + 1) * 0.5 + Math.Sin(t * 0.4 + i) * 0.006 + t * 0.004) % 1.0);
            float r = 0.5f + d * 1.3f;
            snow.Color = Color.FromArgb((int)(40 + d * 120), 220, 235, 240);
            g.FillEllipse(snow, xx * w - r, yy * h - r, r * 2, r * 2);
        }
        // radar sweep (bottom-right)
        float rx = w * 0.9f, ry = h * 0.84f, rr = h * 0.12f;
        using (var rp = new Pen(Color.FromArgb(40, 90, 230, 150), 1f))
        {
            g.DrawEllipse(rp, rx - rr, ry - rr, rr * 2, rr * 2);
            g.DrawEllipse(rp, rx - rr / 2, ry - rr / 2, rr, rr);
        }
        float sw = (float)(t * 70 % 360);
        using (var sweep = new GraphicsPath())
        {
            sweep.AddPie(rx - rr, ry - rr, rr * 2, rr * 2, sw - 40, 40);
            using var sb = new SolidBrush(Color.FromArgb(34, 90, 230, 150));
            g.FillPath(sb, sweep);
        }
        g.DrawImageUnscaled(vignette, 0, 0);
        return frame;
    }

    static Color Lighten(Color c, float f) => Color.FromArgb(c.A, (int)(c.R + (255 - c.R) * f),
                                                             (int)(c.G + (255 - c.G) * f),
                                                             (int)(c.B + (255 - c.B) * f));
    static Color Shift(Color c, float f) => f == 0 ? c
                                                   : Color.FromArgb(c.A, Clamp(c.R + f * 40), Clamp(c.G + f * 10),
                                                                    Clamp(c.B - f * 30));
    static int Clamp(float v) => (int)Math.Max(0, Math.Min(255, v));

    public void Dispose()
    {
        frame?.Dispose();
        vignette?.Dispose();
        scan?.Dispose();
        if (dib != IntPtr.Zero) DeleteObject(dib);
        dib = IntPtr.Zero;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// window: everything drawn by hand (no WinForms controls), buttons with an animated hover
// ---------------------------------------------------------------------------------------------------------------------
sealed class Hit
{
    public RectangleF R;
    public string Id;
    public bool Enabled = true;
}
