// MGSTT 2.1 - the launcher's notice: reporting a problem is now a few clicks. It comes down from the top once per
// installation (the first start after an update or an install), plays the picture of how it works, and goes away by
// itself; a click opens the animated pages (ReportWizard, Tour). Kept in Profile\launcher.ini as report_notice=1.
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Windows.Forms;

sealed class ReportNotice : Control
{
    public const int W = 378, H = 132;
    const float Stay = 16;  // seconds, while the mouse is not on it

    readonly Brushwork b = new Brushwork();
    readonly Timer clock = new Timer { Interval = 15 };
    readonly System.Diagnostics.Stopwatch life = System.Diagnostics.Stopwatch.StartNew();
    readonly Action open;
    readonly bool still;
    readonly float k;
    readonly int full;
    double last;
    float at, rest = Stay, warm;  // at: 0 above the window, 1 in place
    bool over, overX, leaving;

    public ReportNotice(Rectangle place, float k, bool still, Action open)
    {
        this.k = k;
        this.still = still;
        this.open = open;
        full = place.Height;
        SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer,
                 true);
        Bounds = new Rectangle(place.X, place.Y, place.Width, still ? place.Height : 1);
        at = still ? 1 : 0;
        Cursor = Cursors.Hand;
        TabStop = false;
        AccessibleRole = AccessibleRole.Alert;
        AccessibleName = Lang.S("Relatar um bug ficou fácil");
        clock.Tick += (s, e) => Step();
        clock.Start();
        UiSound.Play(UiSound.Kind.Alert);
    }

    void Step()
    {
        double now = life.Elapsed.TotalSeconds;
        float dt = (float)Math.Min(.1, now - last);
        last = now;
        if (!over && at >= 1) rest -= dt;
        if (rest <= 0) leaving = true;
        at = still ? leaving ? 0 : 1 : Brushwork.Clamp(at + dt / (leaving ? .28f : .46f) * (leaving ? -1 : 1));
        if (leaving && at <= 0)
        {
            clock.Stop();
            var p = Parent;
            p?.Controls.Remove(this);
            p?.Invalidate();
            Dispose();
            return;
        }
        warm += ((over && !overX ? 1 : 0) - warm) * (still ? 1 : .2f);
        // it unrolls from under the title bar
        int h = Math.Max(1, (int)(full * Brushwork.Out(at)));
        if (Height != h) Height = h;
        if (!still || over) Invalidate();
    }

    RectangleF CloseAt => new RectangleF(W - 30, 8, 22, 22);

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = b.G = e.Graphics;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
        g.ScaleTransform(k, k);
        // the whole card slides with the unrolling edge
        g.TranslateTransform(0, Height / k - H);
        float t = (float)life.Elapsed.TotalSeconds;
        b.A = 1;
        b.Shade(new RectangleF(0, 0, W, H),
                Color.FromArgb(22 + (int)(8 * warm), 50 + (int)(16 * warm), 55 + (int)(16 * warm)),
                Color.FromArgb(10, 20, 24), 20);
        b.Picture(2, new RectangleF(8, 14, 152, 104), still ? 3.4f : t);
        b.Line(168, 16, 168, H - 16, Color.FromArgb(54, 84, 86));
        float tx = 180, tw = W - 180 - 34;
        string tag = Lang.S("NOVIDADE");
        float gw = b.Width(tag, 10, true) + 14;
        b.Fill(new RectangleF(tx, 12, gw, 17),
               Brushwork.Alpha(still ? 1 : .78f + .22f * (float)Math.Sin(t * 4), Brushwork.Glow));
        b.Text(tag, tx + 7, 13.5f, 10, Brushwork.Dark, true);
        b.Para(Lang.S("Relatar um bug ficou fácil"), new RectangleF(tx, 34, tw + 24, 40), 15, Brushwork.White, true);
        float y = 36 + Math.Min(40, b.ParaHeight(Lang.S("Relatar um bug ficou fácil"), tw + 24, 15, true));
        b.Para(Lang.S("O launcher monta tudo, com save state e registro."), new RectangleF(tx, y, tw + 24, 102 - y), 12,
               Brushwork.Muted);
        string see = Lang.S("VER COMO FUNCIONA") + "  ›";
        b.Fit(see, tx + 3 * warm, 105, tw + 24, 12, warm > .4f ? Brushwork.White : Brushwork.Teal, true);
        b.Fill(new RectangleF(tx, 121, (b.Width(see, 12, true)) * warm, 1.5f), Brushwork.Glow);
        if (overX) b.Fill(CloseAt, Color.FromArgb(150, Brushwork.Red));
        b.Line(W - 23, 15, W - 15, 23, Brushwork.White, 1.5f);
        b.Line(W - 15, 15, W - 23, 23, Brushwork.White, 1.5f);
        // the time left, along the lower edge
        b.Fill(new RectangleF(0, H - 3, W, 3), Color.FromArgb(34, 58, 62));
        b.Fill(new RectangleF(0, H - 3, W * Brushwork.Clamp(rest / Stay), 3), Brushwork.Glow);
        b.Box(new RectangleF(.5f, .5f, W - 1.5f, H - 1.5f), Color.FromArgb(120 + (int)(100 * warm), Brushwork.Teal));
    }

    protected override void OnMouseMove(MouseEventArgs e)
    {
        base.OnMouseMove(e);
        over = true;
        overX = CloseAt.Contains(e.X / k, e.Y / k);
    }
    protected override void OnMouseLeave(EventArgs e)
    {
        base.OnMouseLeave(e);
        over = overX = false;
    }
    protected override void OnMouseClick(MouseEventArgs e)
    {
        base.OnMouseClick(e);
        if (leaving || e.Button != MouseButtons.Left) return;
        leaving = true;
        if (!CloseAt.Contains(e.X / k, e.Y / k)) open();
    }
    protected override void Dispose(bool disposing)
    {
        if (disposing)
        {
            clock.Dispose();
            b.Dispose();
        }
        base.Dispose(disposing);
    }
}
