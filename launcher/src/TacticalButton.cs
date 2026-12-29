// MGSTT 2.1 - the launcher's button: flat, drawn by hand, with the tactical look and the hover animation.
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Windows.Forms;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Collections.Generic;
using System.Linq;

class TacticalButton : Button
{
    public bool Selected, Primary = false;
    public Color Accent = Color.FromArgb(148, 211, 200);
    bool hover;
    public int NavIndex = -1;
    public bool RoundPlay, AudioIcon, Muted, BookStyle;
    public float Pulse, Reveal = 1f;
    public void ShapeCircle()
    {
        using (var path = new GraphicsPath())
        {
            path.AddEllipse(0, 0, Width, Height);
            var old = Region;
            Region = new Region(path);
            if (old != null) old.Dispose();
        }
    }

    float hoverAmount, activeAmount;
    public bool AnimateNav()
    {
        if (NavIndex < 0) return false;
        float h = hover ? 1f : 0f, a = Selected ? 1f : 0f;
        if (Math.Abs(h - hoverAmount) < .012f && Math.Abs(a - activeAmount) < .012f) return false;
        hoverAmount += (h - hoverAmount) * .16f;
        activeAmount += (a - activeAmount) * .18f;
        Invalidate();
        return true;
    }
    static Color Mix(Color a, Color b, float t)
    {
        t = Math.Max(0, Math.Min(1, t));
        return Color.FromArgb((int)(a.R + (b.R - a.R) * t), (int)(a.G + (b.G - a.G) * t), (int)(a.B + (b.B - a.B) * t));
    }
    void NavIcon(Graphics g, int id, float x, float y, float z, Color c)
    {
        var state = g.Save();
        g.TranslateTransform(x, y);
        g.ScaleTransform(z, z);
        using (var p = new Pen(c, 1.35f))
        {
            p.StartCap = LineCap.Round;
            p.EndCap = LineCap.Round;
            p.LineJoin = LineJoin.Round;
            switch (id)
            {
            case 0:
                g.DrawLines(p, new[] { new PointF(1, 8), new PointF(9, 1), new PointF(17, 8) });
                g.DrawLines(p, new[] { new PointF(3, 7), new PointF(3, 17), new PointF(7, 17), new PointF(7, 11),
                                       new PointF(11, 11), new PointF(11, 17), new PointF(15, 17), new PointF(15, 7) });
                break;
            case 1:
                for (int i = 0; i < 3; i++)
                {
                    float yy = 3 + i * 6, xx = i == 1 ? 12 : 6;
                    g.DrawLine(p, 1, yy, 17, yy);
                    using (var b = new SolidBrush(Color.FromArgb(14, 24, 29))) g.FillEllipse(b, xx - 2, yy - 2, 4, 4);
                    g.DrawEllipse(p, xx - 2, yy - 2, 4, 4);
                }
                break;
            case 2:
                g.DrawLines(p, new[] { new PointF(1, 4), new PointF(7, 4), new PointF(9, 6), new PointF(17, 6),
                                       new PointF(17, 16), new PointF(1, 16), new PointF(1, 4) });
                g.DrawLine(p, 3, 9, 15, 9);
                break;
            case 3:
                g.DrawEllipse(p, 1, 1, 16, 16);
                g.DrawEllipse(p, 5, 1, 8, 16);
                g.DrawLine(p, 2, 9, 16, 9);
                break;
            case 4:
                g.DrawEllipse(p, 1, 1, 16, 16);
                g.DrawLine(p, 9, 8, 9, 13);
                g.DrawLine(p, 9, 5, 9, 5.5f);
                break;
            case 5:
                g.DrawLines(p, new[] { new PointF(8, 2), new PointF(2, 2), new PointF(2, 16), new PointF(8, 16) });
                g.DrawLine(p, 6, 9, 17, 9);
                g.DrawLines(p, new[] { new PointF(13, 5), new PointF(17, 9), new PointF(13, 13) });
                break;
            case 6:
                g.DrawLine(p, 2, 9, 17, 9);
                g.DrawLines(p, new[] { new PointF(7, 4), new PointF(2, 9), new PointF(7, 14) });
                break;
            case 7:
                g.DrawPolygon(p, new[] { new PointF(1, 6), new PointF(5, 6), new PointF(10, 2), new PointF(10, 16),
                                         new PointF(5, 12), new PointF(1, 12) });
                g.DrawArc(p, 7, 4, 8, 10, -65, 130);
                break;
            case 8:
                g.DrawLines(p, new[] { new PointF(1, 12), new PointF(5, 12), new PointF(8, 4), new PointF(11, 15),
                                       new PointF(14, 8), new PointF(17, 8) });
                break;
            case 9:
                g.DrawPolygon(p, new[] { new PointF(3, 1), new PointF(12, 1), new PointF(15, 4), new PointF(15, 17),
                                         new PointF(3, 17) });
                g.DrawLine(p, 6, 1, 6, 5);
                g.DrawLine(p, 9, 1, 9, 5);
                g.DrawRectangle(p, 6, 10, 6, 4);
                break;  // memory card (SAVES)
            }
        }
        g.Restore(state);
    }
    void PaintNav(Graphics g)
    {
        float z = Height / 43f;
        float f = activeAmount, h = hoverAmount;
        var r = new Rectangle(0, 0, Width, Height);
        Color baseColor = Color.FromArgb(13, 22, 27);
        float strength = Math.Max(f, h * .65f);
        g.Clear(baseColor);
        if (strength > .01f)
        {
            using (var path = new GraphicsPath())
            {
                path.AddPolygon(new[] { new PointF(0, 4 * z), new PointF(Width - 13 * z, 4 * z),
                                        new PointF(Width - 2 * z, 15 * z), new PointF(Width - 2 * z, Height - 4 * z),
                                        new PointF(0, Height - 4 * z) });
                using (var br = new LinearGradientBrush(r, Color.FromArgb((int)(strength * 175), 36, 86, 86),
                                                        Color.FromArgb((int)(strength * 50), 25, 49, 55), 0f))
                    g.FillPath(br, path);
                using (var pen = new Pen(Color.FromArgb((int)(strength * 110), 119, 206, 193))) g.DrawPath(pen, path);
            }
            using (var pen = new Pen(Color.FromArgb((int)(strength * 205), Accent), 1.4f * z))
                g.DrawLine(pen, 5 * z, 7 * z, 32 * z, 7 * z);
        }
        Color c = Mix(Color.FromArgb(147, 167, 170), Color.FromArgb(230, 247, 242), Math.Max(f, h * .8f));
        Color icon = Mix(Color.FromArgb(105, 140, 145), Accent, Math.Max(f, h));
        float dx = 4 * z * Math.Max(h, f);
        NavIcon(g, NavIndex, 12 * z + dx, 12 * z, z, icon);
        string label = Text;
        using (var ft = new Font("Segoe UI Semibold", 14 * z, FontStyle.Regular, GraphicsUnit.Pixel)) using (
            var br = new SolidBrush(c)) using (var fmt = new StringFormat { LineAlignment = StringAlignment.Center,
                                                                            Trimming = StringTrimming.EllipsisCharacter,
                                                                            FormatFlags = StringFormatFlags.NoWrap })
        {
            TextFit.Box(g, label, ft, new SizeF(Width - 67 * z, Height), fmt);
            g.DrawString(label, ft, br, new RectangleF(42 * z + dx, 0, Width - 67 * z, Height), fmt);
        }

        if (f > .02f)
            using (var p = new Pen(Color.FromArgb((int)(f * 230), Accent), 1.4f * z))
                g.DrawLines(p, new[] { new PointF(Width - 19 * z, 17 * z), new PointF(Width - 14 * z, 21 * z),
                                       new PointF(Width - 19 * z, 25 * z) });
        if (Reveal < .99f)
            using (var b = new SolidBrush(Color.FromArgb((int)((1 - Reveal) * 240), 15, 24, 29))) g.FillRectangle(b, r);
        if (Focused && ShowFocusCues) ControlPaint.DrawFocusRectangle(g, Rectangle.Inflate(r, -3, -3), c, baseColor);
    }
    public TacticalButton()
    {
        FlatStyle = FlatStyle.Flat;
        FlatAppearance.BorderSize = 0;
        Cursor = Cursors.Hand;
        TabStop = true;
        SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer,
                 true);
        ForeColor = Color.White;
    }
    public static Action HoverSound;
    protected override void OnMouseDown(MouseEventArgs e) { base.OnMouseDown(e); }
    protected override void OnMouseUp(MouseEventArgs e) { base.OnMouseUp(e); }
    protected override void OnClick(EventArgs e) { base.OnClick(e); }
    protected override void OnMouseEnter(EventArgs e)
    {
        hover = true;
        if (Enabled && HoverSound != null) HoverSound();
        Invalidate();
        base.OnMouseEnter(e);
    }
    protected override void OnMouseLeave(EventArgs e)
    {
        hover = false;
        Invalidate();
        base.OnMouseLeave(e);
    }
    protected override void OnEnabledChanged(EventArgs e)
    {
        Invalidate();
        base.OnEnabledChanged(e);
    }
    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;
        if (NavIndex >= 0)
        {
            PaintNav(g);
            return;
        }
        if (AudioIcon)
        {
            g.Clear(Color.FromArgb(8, 13, 16));
            float z = Math.Min(Width, Height) / 28f;
            NavIcon(g, 7, Width / 2f - 9 * z, Height / 2f - 9 * z, z, Muted ? Color.FromArgb(100, 116, 118) : Accent);
            if (Muted)
                using (var p = new Pen(Color.FromArgb(225, 120, 109), 1.6f * z))
                    g.DrawLine(p, Width * .28f, Height * .76f, Width * .72f, Height * .24f);
            if (hover || Focused) using (var p = new Pen(Accent)) g.DrawRectangle(p, 1, 1, Width - 3, Height - 3);
            return;
        }
        if (BookStyle)
        {
            g.Clear(Color.FromArgb(16, 28, 33));
            float z = Height / 36f, y = Height / 2f;
            var bookColor = hover ? Color.FromArgb(229, 255, 245) : Accent;
            using (var pn = new Pen(bookColor, 1.35f * z))
            {
                pn.LineJoin = LineJoin.Round;
                g.DrawLines(pn, new[] { new PointF(9 * z, y - 8 * z), new PointF(17 * z, y - 6 * z),
                                        new PointF(25 * z, y - 8 * z), new PointF(25 * z, y + 7 * z),
                                        new PointF(17 * z, y + 9 * z), new PointF(9 * z, y + 7 * z),
                                        new PointF(9 * z, y - 8 * z) });
                g.DrawLine(pn, 17 * z, y - 6 * z, 17 * z, y + 9 * z);
                g.DrawLine(pn, 8 * z, Height - 3, Width - 10 * z, Height - 3);
                g.DrawLines(pn, new[] { new PointF(Width - 16 * z, y - 3 * z), new PointF(Width - 12 * z, y),
                                        new PointF(Width - 16 * z, y + 3 * z) });
            }
            const TextFormatFlags book =
                TextFormatFlags.VerticalCenter | TextFormatFlags.Left | TextFormatFlags.EndEllipsis;
            var room = new Rectangle((int)(31 * z), 0, Width - (int)(52 * z), Height);
            TextFit.Label(g, Text, Font, room.Size, book);
            TextRenderer.DrawText(g, Text, Font, room, bookColor, book);
            return;
        }
        if (RoundPlay)
        {
            g.Clear(Color.FromArgb(14, 23, 28));
            float d = Math.Min(Width, Height) - 4, cx = Width / 2f, cy = Height / 2f;
            var r0 = new RectangleF(cx - d / 2, cy - d / 2, d, d);
            using (var b = new LinearGradientBrush(r0, Color.FromArgb(54, 94, 99), Color.FromArgb(22, 42, 49), 65f))
                g.FillEllipse(b, r0);
            float pulse = .5f + .5f * (float)Math.Sin(Pulse);
            using (var p = new Pen(Color.FromArgb((int)(100 + 85 * pulse), 121, 223, 212), 1.8f)) g.DrawEllipse(p, r0);
            using (var p = new Pen(Color.FromArgb(55, 166, 224, 217), 1f))
                g.DrawEllipse(p, cx - d * .39f, cy - d * .39f, d * .78f, d * .78f);
            using (var p = new Pen(Color.FromArgb((int)(145 + 95 * pulse), 158, 238, 218), 2.5f))
                g.DrawArc(p, r0, -90 + Pulse * 34, 82);
            if (Enabled && hover)
                using (var b = new SolidBrush(Color.FromArgb(35, 160, 241, 220))) g.FillEllipse(b, r0);
            using (var b = new SolidBrush(Enabled ? Color.FromArgb(225, 255, 247) : Color.FromArgb(168, 202, 199)))
                g.FillPolygon(b, new[] { new PointF(cx - d * .11f, cy - d * .19f), new PointF(cx + d * .21f, cy),
                                         new PointF(cx - d * .11f, cy + d * .19f) });
            if (Focused && ShowFocusCues)
                using (var p = new Pen(Accent)) g.DrawEllipse(p, cx - d * .3f, cy - d * .3f, d * .6f, d * .6f);
            return;
        }
        var r = new Rectangle(0, 0, Width - 1, Height - 1);
        Color fill = Primary    ? (Enabled ? Color.FromArgb(140, 209, 194) : Color.FromArgb(48, 70, 71))
                     : Selected ? Color.FromArgb(35, 62, 66)
                     : hover    ? Color.FromArgb(32, 44, 48)
                                : Color.FromArgb(17, 27, 31);
        using (var br = new SolidBrush(fill)) g.FillRectangle(br, r);
        using (var pn = new Pen(Selected || Primary || hover ? Accent : Color.FromArgb(53, 70, 73)))
            g.DrawRectangle(pn, r);
        if (Selected && !Primary) using (var br = new SolidBrush(Accent)) g.FillRectangle(br, 0, 0, 3, Height);
        Color c = Primary   ? (Enabled ? Color.FromArgb(10, 24, 25) : Color.FromArgb(182, 202, 199))
                  : Enabled ? Color.FromArgb(222, 233, 229)
                            : Color.FromArgb(136, 151, 151);
        const TextFormatFlags centre = TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter |
                                       TextFormatFlags.NoPadding | TextFormatFlags.EndEllipsis;
        TextFit.Label(g, Text, Font, r.Size, centre);
        TextRenderer.DrawText(g, Text, Font, r, c, centre);
        if (Focused && ShowFocusCues) ControlPaint.DrawFocusRectangle(g, Rectangle.Inflate(r, -4, -4), c, fill);
    }
}
