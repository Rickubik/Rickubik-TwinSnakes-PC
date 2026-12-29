// MGSTT 2.1 - drawing for the problem report's window and its notice: a painter that fades everything it draws together,
// and the small animated pictures that show how a report is made.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Windows.Forms;

sealed class Brushwork : IDisposable
{
    public static readonly Color Back = Color.FromArgb(10, 15, 19), Panel = Color.FromArgb(14, 24, 29),
                                 Edge = Color.FromArgb(54, 78, 81), Muted = Color.FromArgb(146, 167, 171),
                                 Teal = Color.FromArgb(153, 218, 205), Glow = Color.FromArgb(88, 226, 206),
                                 White = Color.FromArgb(231, 239, 235), Red = Color.FromArgb(226, 104, 92),
                                 Amber = Color.FromArgb(225, 174, 91), Dark = Color.FromArgb(10, 24, 25);

    public Graphics G;
    public float A = 1;  // how visible all that is drawn now is

    readonly Dictionary<string, Font> fonts = new Dictionary<string, Font>();
    static readonly StringFormat Plain =
        new StringFormat(StringFormat.GenericTypographic) { FormatFlags = StringFormatFlags.NoWrap |
                                                                          StringFormatFlags.MeasureTrailingSpaces };
    static readonly StringFormat Wrapped =
        new StringFormat(StringFormat.GenericTypographic) { Trimming = StringTrimming.EllipsisWord };

    public Font F(float size, bool bold = false, string face = "Segoe UI")
    {
        // Japanese and Korean have their own fonts, and small bold strokes run together in them
        bool asian = Lang.Code == "ja" || Lang.Code == "ko";
        if (asian && face == "Segoe UI") face = Lang.Code == "ja" ? "Yu Gothic UI" : "Malgun Gothic";
        if (asian && size < 13.5f) bold = false;
        string key = face + size.ToString("F1") + bold;
        if (!fonts.TryGetValue(key, out var f))
            fonts[key] = f = new Font(face, size, bold ? FontStyle.Bold : FontStyle.Regular, GraphicsUnit.Pixel);
        return f;
    }
    public void Dispose()
    {
        foreach (var f in fonts.Values) f.Dispose();
        fonts.Clear();
    }

    Color C(Color c) => Color.FromArgb(Math.Max(0, Math.Min(255, (int)(c.A * A))), c);
    public static Color Alpha(float a, Color c) => Color.FromArgb((int)(255 * Clamp(a)), c);
    public static float Clamp(float x) => x < 0 ? 0 : x > 1? 1 : x;
    public static float Out(float x) => 1 - (1 - Clamp(x)) * (1 - Clamp(x)) * (1 - Clamp(x));
    public static float InOut(float x)
    {
        x = Clamp(x);
        return x * x * (3 - 2 * x);
    }
    // from a to b while t goes through [t0, t1]
    public static float Move(float a, float b, float t, float t0, float t1) => a +
                                                                               (b - a) * InOut((t - t0) / (t1 - t0));

    public void Fill(RectangleF r, Color c) { using (var b = new SolidBrush(C(c))) G.FillRectangle(b, r); }
    public void Box(RectangleF r, Color c, float w = 1)
    { using (var p = new Pen(C(c), w)) G.DrawRectangle(p, r.X, r.Y, r.Width, r.Height); }
    public void Dashed(RectangleF r, Color c, float offset)
    {
        using (var p = new Pen(C(c), 1.4f) { DashStyle = DashStyle.Dash, DashOffset = offset })
            G.DrawRectangle(p, r.X, r.Y, r.Width, r.Height);
    }
    public void Line(float x, float y, float xx, float yy, Color c, float w = 1)
    {
        using (var p = new Pen(C(c), w) { StartCap = LineCap.Round, EndCap = LineCap.Round })
            G.DrawLine(p, x, y, xx, yy);
    }
    public void Lines(Color c, float w, params PointF[] pts)
    {
        using (var p = new Pen(C(c), w) { StartCap = LineCap.Round, EndCap = LineCap.Round, LineJoin = LineJoin.Round })
            G.DrawLines(p, pts);
    }
    public void Poly(Color c, params PointF[] pts) { using (var b = new SolidBrush(C(c))) G.FillPolygon(b, pts); }
    public void Disc(float x, float y, float r, Color c)
    { using (var b = new SolidBrush(C(c))) G.FillEllipse(b, x - r, y - r, 2 * r, 2 * r); }
    public void Ring(float x, float y, float r, Color c, float w = 1)
    {
        if (r <= 0) return;
        using (var p = new Pen(C(c), w)) G.DrawEllipse(p, x - r, y - r, 2 * r, 2 * r);
    }
    public void Shade(RectangleF r, Color from, Color to, float angle)
    {
        if (r.Width <= 0 || r.Height <= 0) return;
        using (var b = new LinearGradientBrush(r, C(from), C(to), angle) { WrapMode = WrapMode.TileFlipXY })
            G.FillRectangle(b, r);
    }
    public float Width(string s, float size, bool bold = false, string face = "Segoe UI")
    { return G.MeasureString(s, F(size, bold, face), PointF.Empty, Plain).Width; }
    public void Text(string s, float x, float y, float size, Color c, bool bold = false, string face = "Segoe UI")
    {
        if (string.IsNullOrEmpty(s)) return;
        using (var b = new SolidBrush(C(c))) G.DrawString(s, F(size, bold, face), b, x, y, Plain);
    }
    // one line made to fit in w: a smaller font, then "..."
    public void Fit(string s, float x, float y, float w, float size, Color c, bool bold = false, float align = 0)
    {
        if (string.IsNullOrEmpty(s)) return;
        float z = size, tw = Width(s, z, bold);
        while (tw > w && z > size * .74f) tw = Width(s, z -= .5f, bold);
        TextFit.Line(G, s, F(z, bold), x, w);
        while (tw > w && s.Length > 4) tw = Width(s = s.Substring(0, s.Length - 4) + "...", z, bold);
        Text(s, x + (w - tw) * align, y + (size - z) * .6f, z, c, bold);
    }
    public void Para(string s, RectangleF r, float size, Color c, bool bold = false)
    {
        TextFit.Box(G, s, F(size, bold), r.Size, Wrapped);
        using (var b = new SolidBrush(C(c))) G.DrawString(s, F(size, bold), b, r, Wrapped);
    }
    public float ParaHeight(string s, float w, float size, bool bold = false)
    { return G.MeasureString(s, F(size, bold), new SizeF(w, 2000), Wrapped).Height; }

    // ---- the small pictures --------------------------------------------------------------------------------------

    public void Cursor(float x, float y, bool pressed)
    {
        float z = pressed ? .86f : 1;
        var p = new[] { new PointF(0, 0),        new PointF(0, 17),       new PointF(4, 13.2f), new PointF(7, 19.5f),
                        new PointF(9.8f, 18.2f), new PointF(6.9f, 12.2f), new PointF(12, 12) };
        for (int i = 0; i < p.Length; i++) p[i] = new PointF(x + p[i].X * z, y + p[i].Y * z);
        Poly(Color.White, p);
        var q = new List<PointF>(p) { p[0] };
        Lines(Color.FromArgb(20, 30, 34), 1.2f, q.ToArray());
        if (pressed) Ring(x, y, 9, Alpha(.7f, Glow), 1.4f);
    }
    public void Check(float x, float y, float z, float t, Color c, float w)
    {
        t = Clamp(t);
        var a = new PointF(x - 7 * z, y + .5f * z);
        var b = new PointF(x - 2 * z, y + 5.5f * z);
        var e = new PointF(x + 8 * z, y - 6 * z);
        if (t <= 0) return;
        float s = Math.Min(1, t / .4f);
        var m = new PointF(a.X + (b.X - a.X) * s, a.Y + (b.Y - a.Y) * s);
        if (t <= .4f)
        {
            Lines(c, w, a, m);
            return;
        }
        s = (t - .4f) / .6f;
        Lines(c, w, a, b, new PointF(b.X + (e.X - b.X) * s, b.Y + (e.Y - b.Y) * s));
    }
    // the report's file
    public void Zip(float x, float y, float z)
    {
        var o = new[] { new PointF(x - 17 * z, y - 22 * z), new PointF(x + 8 * z, y - 22 * z),
                        new PointF(x + 17 * z, y - 13 * z), new PointF(x + 17 * z, y + 22 * z),
                        new PointF(x - 17 * z, y + 22 * z), new PointF(x - 17 * z, y - 22 * z) };
        Poly(Color.FromArgb(24, 52, 56), o);
        Lines(Glow, 1.5f * z, o);
        Lines(Glow, 1.2f * z, new PointF(x + 8 * z, y - 22 * z), new PointF(x + 8 * z, y - 13 * z),
              new PointF(x + 17 * z, y - 13 * z));
        for (int i = 0; i < 4; i++)
            Fill(new RectangleF(x - 4 * z + (i % 2) * 4 * z, y - 19 * z + i * 4.5f * z, 4 * z, 2.6f * z), Teal);
        string s = ".zip";
        Text(s, x - Width(s, 10 * z, true) / 2, y + 5 * z, 10 * z, White, true);
    }

    public const float Loop = 4.6f;
    // which: 0 choose the session, 1 the game keeps the moment, 2 the file into the form; t: seconds, r: where
    public void Picture(int which, RectangleF r, float t)
    {
        t %= Loop;
        var st = G.Save();
        float z = Math.Min(r.Width / 480, r.Height / 200);
        G.TranslateTransform(r.X + (r.Width - 480 * z) / 2, r.Y + (r.Height - 200 * z) / 2);
        G.ScaleTransform(z, z);
        if (which == 0)
            PictureSessions(t);
        else if (which == 1)
            PictureMoment(t);
        else
            PictureSend(t);
        G.Restore(st);
    }
    void PictureSessions(float t)
    {
        var lit = new RectangleF(90, Move(24, 120, t, 1.3f, 2.1f), 300, 42);
        for (int i = 0; i < 3; i++)
        {
            float a = Out((t - .12f * i) / .4f), y = 24 + i * 48;
            float old = A;
            A *= a;
            var row = new RectangleF(90 + 24 * (1 - a), y, 300, 42);
            Fill(row, Color.FromArgb(17, 29, 34));
            Box(row, Edge);
            Fill(new RectangleF(row.X + 14, y + 12, 118 - i * 14, 6), Muted);
            Fill(new RectangleF(row.X + 14, y + 25, 74 + i * 10, 5), Color.FromArgb(78, 100, 104));
            Disc(row.Right - 22, y + 21, 5, i == 2 ? Red : Glow);
            A = old;
        }
        if (t > .6f)
        {
            Box(lit, Glow, 2);
            Fill(new RectangleF(lit.X, lit.Y, 4, lit.Height), Glow);
        }
        bool click = t > 2.3f && t < 2.55f;
        Cursor(Move(430, 320, t, .8f, 2.1f), Move(182, 146, t, .8f, 2.1f), click);
        Check(lit.Right - 46, 141, 1, (t - 2.5f) / .5f, Glow, 3);
    }
    void PictureMoment(float t)
    {
        // the game's picture; the moment goes wrong; the menu; the state is kept
        var scr = new RectangleF(26, 22, 216, 150);
        Shade(scr, Color.FromArgb(18, 44, 50), Color.FromArgb(8, 16, 20), 70);
        Fill(new RectangleF(26, 132, 216, 40), Color.FromArgb(14, 28, 32));
        float jolt = t > .9f && t < 1.5f ? (float)Math.Sin(t * 90) * 3 : 0;
        Poly(Color.FromArgb(60, 96, 100), new PointF(104 + jolt, 150), new PointF(116 + jolt, 84),
             new PointF(134 + jolt, 76), new PointF(152 + jolt, 84), new PointF(164 + jolt, 150));
        Disc(134 + jolt, 66, 14, Color.FromArgb(60, 96, 100));
        if (t > .9f && t < 1.6f)
            for (int i = 0; i < 5; i++)
                Fill(new RectangleF(30 + (i * 53 + t * 400) % 170, 34 + i * 26, 44, 5),
                     Alpha(.75f, i % 2 == 0 ? Red : Glow));
        if (t > .9f) Text("!", 127, 26, 30, Alpha(Math.Min(1, (t - .9f) * 6), Red), true);
        float menu = Out((t - 1.6f) / .35f) * (1 - Clamp((t - 2.75f) / .25f));
        if (menu > 0)
        {
            float old = A;
            A *= menu;
            var m = new RectangleF(52 - 14 * (1 - menu), 58, 164, 78);
            Fill(m, Color.FromArgb(235, 10, 20, 24));
            Box(m, Edge);
            for (int i = 0; i < 3; i++)
                Fill(new RectangleF(m.X + 12, m.Y + 14 + i * 22, 92 - i * 9, 6),
                     i == 1 ? White : Color.FromArgb(84, 108, 112));
            Box(new RectangleF(m.X + 5, m.Y + 28, 154, 22), Glow, 1.6f);
            A = old;
        }
        if (t > 2.6f) Fill(scr, Alpha(.85f * (1 - Clamp((t - 2.6f) / .45f)), Color.White));
        Box(scr, Color.FromArgb(90, 130, 134), 1.4f);
        float go = InOut((t - 2.8f) / .7f);
        if (go <= 0) return;
        float x = 150 + (368 - 150) * go, y = 97 - (float)Math.Sin(go * Math.PI) * 34, w = 66 + 40 * go,
              h = 46 + 26 * go;
        var card = new RectangleF(x - w / 2, y - h / 2, w, h);
        Fill(card, Color.FromArgb(22, 50, 55));
        Box(card, Glow, 2);
        Text("R1", x - Width("R1", 24 * (.6f + .4f * go), true) / 2, y - 17 * (.6f + .4f * go), 24 * (.6f + .4f * go),
             White, true);
        Check(card.Right - 2, card.Bottom - 2, 1.1f, (t - 3.5f) / .4f, Glow, 3.4f);
        if (t > 3.5f)
            Ring(x, y, 40 + 60 * Clamp((t - 3.5f) / .7f), Alpha(.6f * (1 - Clamp((t - 3.5f) / .7f)), Glow), 2);
    }
    void PictureSend(float t)
    {
        // the folder with the file, the form in the browser, and the file dragged into it
        var folder = new RectangleF(12, 40, 150, 120);
        Fill(folder, Color.FromArgb(17, 29, 34));
        Box(folder, Edge);
        Fill(new RectangleF(12, 40, 150, 16), Color.FromArgb(28, 46, 52));
        var web = new RectangleF(214, 12, 254, 176);
        Fill(web, Color.FromArgb(17, 25, 31));
        Box(web, Edge);
        Fill(new RectangleF(214, 12, 254, 18), Color.FromArgb(30, 44, 50));
        for (int i = 0; i < 3; i++) Disc(226 + i * 12, 21, 3, i == 0 ? Red : i == 1 ? Amber : Glow);
        for (int i = 0; i < 2; i++)
        {
            Fill(new RectangleF(230, 42 + i * 24, 60, 4), Color.FromArgb(84, 108, 112));
            Box(new RectangleF(230, 49 + i * 24, 222, 11), Color.FromArgb(54, 74, 80));
            Fill(new RectangleF(234, 53 + i * 24, (118 - i * 30) * Out((t - .1f) / .5f), 3), Teal);
        }
        bool held = t > 1.15f && t < 2.65f, done = t >= 2.65f;
        var drop = new RectangleF(230, 98, 222, 60);
        bool over = held && t > 2.2f;
        Fill(drop, over || done ? Color.FromArgb(22, 54, 56) : Color.FromArgb(14, 21, 26));
        Dashed(drop, over || done ? Glow : Color.FromArgb(96, 122, 126), -t * 9);
        float fx = Move(87, 341, t, 1.25f, 2.5f),
              fy = Move(110, 128, t, 1.25f, 2.5f) - (float)Math.Sin(InOut((t - 1.25f) / 1.25f) * Math.PI) * 22;
        Zip(done ? 341 - 40 * Out((t - 2.65f) / .4f) : fx, done ? 128 : fy, 1);
        if (done)
        {
            Check(352, 128, 1.5f, (t - 2.85f) / .45f, Glow, 4);
            float p = Clamp((t - 2.65f) / .6f);
            Ring(341, 128, 20 + 70 * p, Alpha(.6f * (1 - p), Glow), 2);
        }
        var send = new RectangleF(386, 166, 66, 15);
        bool pressed = t > 4.0f && t < 4.2f;
        Fill(send, done ? pressed ? White : Teal : Color.FromArgb(40, 58, 62));
        float cx = t < 1.15f ? Move(180, 96, t, .3f, 1.05f) : t < 2.65f ? fx + 8 : Move(349, 418, t, 3.2f, 3.9f);
        float cy = t < 1.15f ? Move(180, 120, t, .3f, 1.05f) : t < 2.65f ? fy + 10 : Move(138, 173, t, 3.2f, 3.9f);
        Cursor(cx, cy, held || pressed);
    }
}
