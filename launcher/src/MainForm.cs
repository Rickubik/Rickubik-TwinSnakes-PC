// MGSTT 2.1 - the window shared by the installer, the launcher and the uninstaller: state, frame loop,
// painting, widgets, input and the actions.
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

sealed partial class MainForm : Form
{
    const int W = 1120, H = 660;
    readonly bool setup;
    readonly Scene scene = new Scene();
    readonly System.Windows.Forms.Timer tick = new System.Windows.Forms.Timer();
    Bitmap bgBmp;
    [DllImport("gdi32.dll")]
    static extern IntPtr CreateCompatibleDC(IntPtr hdc);
    [DllImport("gdi32.dll")]
    static extern bool DeleteDC(IntPtr hdc);
    [DllImport("gdi32.dll")]
    static extern IntPtr SelectObject(IntPtr hdc, IntPtr h);
    [DllImport("gdi32.dll")]
    static extern int SetStretchBltMode(IntPtr hdc, int mode);
    [DllImport("gdi32.dll")]
    static extern bool SetBrushOrgEx(IntPtr hdc, int x, int y, IntPtr old);
    [DllImport("gdi32.dll")]
    static extern bool StretchBlt(IntPtr d, int dx, int dy, int dw, int dh, IntPtr s, int sx, int sy, int sw, int sh,
                                  uint rop);
    double bgT = -1;
    readonly Stopwatch clock = Stopwatch.StartNew();
    readonly List<Hit> hits = new List<Hit>();
    readonly Dictionary<string, float> hover = new Dictionary<string, float>();
    PointF mouse = new PointF(-1, -1);
    string pressed;
    float scale = 1f, baseScale = 1f, ox, oy;  // (the layout scaled and centred in the window: maximize)
    protected override CreateParams CreateParams
    {
        get {
            var p = base.CreateParams;
            p.Style |= 0x00020000 /* MINIMIZEBOX */ | 0x00010000 /* MAXIMIZEBOX */ |
                       0x00080000 /* SYSMENU */;  // (taskbar click, Win+arrows)
            return p;
        }
    }
    protected override void OnResize(EventArgs e)
    {
        base.OnResize(e);
        if (WindowState == FormWindowState.Minimized || ClientSize.Width <= 0) return;
        scale = Math.Min(ClientSize.Width / (float)W, ClientSize.Height / (float)H);
        ox = (ClientSize.Width - W * scale) / 2;
        oy = (ClientSize.Height - H * scale) / 2;
        bgBmp = null;
        Invalidate();
    }
    void ToggleMax()
    {
        if (WindowState == FormWindowState.Maximized)
            WindowState = FormWindowState.Normal;
        else
        {
            MaximizedBounds = Screen.FromHandle(Handle).WorkingArea;
            WindowState = FormWindowState.Maximized;
        }
    }
    double introT = 0, lastT = 0, stepAnim = 0;
    Point dragFrom;
    bool dragging;
    readonly Font fTitle, fHead, fBody, fSmall, fMono, fBig, fBtn;

    // installer state
    int step = 0;                       // 0 discs, 1 destination, 2 installing, 3 done
    string disc1, disc2, dest, regionGuess, message = "", error = "";
    // the report (Report.cs): the last file that failed counts too, beside the two discs
    string lastFailed;
    Task<string> reportJob;
    Progress reportPr;
    string reportNote = "";
    Progress progress;
    CancellationTokenSource cancel;
    Task<Installed> job;
    Installed done;
    bool shortcut = true;
    double speedMBs;
    long speedBytes;
    double speedT;
    Bundle bundle;
    double? fixedT;

    // launcher state
    Installed inst;
    string root = Core.Root;
    Process game;
    string backend = "1", language = "pt-br";
    static readonly string[] LangCodes = { "pt-br", "en", "fr", "de", "it", "es", "ja", "ko" };
    static readonly string[] LangNames = { "PORTUGUÊS (BR)", "ENGLISH", "FRANÇAIS", "DEUTSCH",
                                           "ITALIANO",       "ESPAÑOL", "日本語",   "한국어" };

    // uninstaller state (Uninstall.cs): the installer's window, its own three steps
    string unRoot, unKept;
    Installed unInst;
    long unSize;
    bool keepSaves = true;
    int unStep;
    Task<string> unJob;

    public MainForm(bool setupMode, string uninstallRoot = null)
    {
        setup = setupMode || uninstallRoot != null;
        unRoot = uninstallRoot;
        Text = unRoot != null ? "MGSTT 2.1 | " + Lang.S("Desinstalar") : setup ? "MGSTT 2.1 | Instalador" : "MGSTT 2.1";
        FormBorderStyle = FormBorderStyle.None;
        StartPosition = FormStartPosition.CenterScreen;
        DoubleBuffered = true;
        SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.OptimizedDoubleBuffer |
                     ControlStyles.ResizeRedraw,
                 true);
        BackColor = Color.FromArgb(5, 10, 13);
        AllowDrop = true;
        KeyPreview = true;
        using (var g = CreateGraphics()) scale = baseScale = g.DpiX / 96f;
        ClientSize = new Size((int)(W * scale), (int)(H * scale));
        try
        {
            Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
        string head = FontExists("Bahnschrift") ? "Bahnschrift" : "Segoe UI";
        fBig = new Font(head, 40f, FontStyle.Bold, GraphicsUnit.Pixel);
        fTitle = new Font(head, 26f, FontStyle.Bold, GraphicsUnit.Pixel);
        fHead = new Font(head, 15f, FontStyle.Bold, GraphicsUnit.Pixel);
        fBtn = new Font(head, 14f, FontStyle.Bold, GraphicsUnit.Pixel);
        fBody = new Font("Segoe UI", 13f, FontStyle.Regular, GraphicsUnit.Pixel);
        fSmall = new Font("Segoe UI", 11f, FontStyle.Regular, GraphicsUnit.Pixel);
        fMono = new Font("Consolas", 11f, FontStyle.Regular, GraphicsUnit.Pixel);
        tick.Interval = 33;  // (30 a second; the motion is time-based, so it stays as fast)
        tick.Tick += (s, e) => Frame();
        tick.Start();
        if (unRoot != null)
        {
            step = 9;  // (none of the installer's steps: no drop, no Enter)
            try
            {
                unInst = Uninstaller.Check(unRoot);
                string prof = Core.Safe(unRoot, unInst.profile);
                var ini = Core.ReadIni(Path.Combine(prof, "settings.ini"));
                Lang.Code = Lang.Saved(prof) ??
                            (ini.TryGetValue("language", out var ul) && Lang.Codes.Contains(ul) ? ul : "pt-br");
                Text = "MGSTT 2.1 | " + Lang.S("Desinstalar");
                unSize = Uninstaller.Size(unRoot);
            }
            catch (Exception e)
            {
                error = Core.Friendly(e);
            }
        }
        else if (setup)
        {
            try
            {
                bundle = Core.LoadBundle();
            }
            catch (Exception e)
            {
                error = e.Message;
            }
            dest = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "Games", "MGSTT-2.1");
            // first screen: the language (the launcher's and the game's); MGSTT_UI_LANG=<code> skips it (tests)
            string forced = Lang.Saved(null);
            if (forced != null) { Lang.Code = language = forced; }
            else
                step = -1;
        }
        else
        {
            try
            {
                inst = Core.VerifyLayout(root);
                Core.Tidy(root);  // (2.1.3) installs from 2.1.0-2.1.2: shown again, readable names, README
                var ini = Core.ReadIni(Core.Safe(root, inst.profile + "\\settings.ini"));
                if (ini.TryGetValue("backend", out var b) && (b == "1" || b == "2")) backend = b;
                if (ini.TryGetValue("language", out var l) && LangCodes.Contains(l)) Lang.Code = language = l;
            }
            catch (Exception e)
            {
                error = e.Message;
            }
        }
    }

    static bool FontExists(string n)
    {
        using var f = new Font(n, 10f);
        return f.Name == n;
    }

    // ---------------- loop ----------------
    void Frame()
    {
        if (WindowState == FormWindowState.Minimized) return;
        double t = clock.Elapsed.TotalSeconds, dt = Math.Min(0.1, t - lastT);
        bool active = ActiveForm == this;
        if (!active && t - lastT < 0.08) return;  // ~12 fps in the background: light
        lastT = t;
        introT = Math.Min(1, introT + dt * 1.6);
        stepAnim += (step - stepAnim) * Math.Min(1, dt * 7);
        foreach (var h in hits)
        {
            bool over = h.Enabled && h.R.Contains(mouse);
            hover.TryGetValue(h.Id, out var v);
            hover[h.Id] = v + ((over ? 1f : 0f) - v) * (float)Math.Min(1, dt * 12);
        }
        if (job != null && progress != null)
        {
            if (t - speedT > 0.5)
            {
                long d = Interlocked.Read(ref progress.Done);
                speedMBs = speedT > 0 ? (d - speedBytes) / (t - speedT) / (1 << 20) : 0;
                speedBytes = d;
                speedT = t;
            }
            if (job.IsCompleted) FinishJob();
        }
        if (unJob != null && unJob.IsCompleted) FinishUninstall();
        if (game != null && game.HasExited)
        {
            game = null;
            message = "Jogo encerrado.";
            WindowState = FormWindowState.Normal;
            Activate();
        }
        Invalidate();
    }

    // ---------------- paint ----------------
    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        double t = fixedT ?? clock.Elapsed.TotalSeconds;
        // the soft background at a third of the window, rendered at most 30 times a second and copied over
        // without blending; everything sharp (text, buttons) is drawn at full size over it
        if (bgBmp == null || t - bgT >= 1.0 / 30 || fixedT != null)
        {
            bgBmp = scene.Render(Math.Max(1, ClientSize.Width / 3), Math.Max(1, ClientSize.Height / 3), t, 0f);
            bgT = t;
        }
        if (scene.Dib != IntPtr.Zero)
        {
            IntPtr hdc = g.GetHdc(), mdc = CreateCompatibleDC(hdc), old = SelectObject(mdc, scene.Dib);
            SetStretchBltMode(hdc, 4 /* HALFTONE: smooth */);
            SetBrushOrgEx(hdc, 0, 0, IntPtr.Zero);
            StretchBlt(hdc, 0, 0, ClientSize.Width, ClientSize.Height, mdc, 0, 0, scene.FrameW, scene.FrameH,
                       0x00CC0020 /* SRCCOPY */);
            SelectObject(mdc, old);
            DeleteDC(mdc);
            g.ReleaseHdc(hdc);
        }
        else
        {
            g.CompositingMode = CompositingMode.SourceCopy;
            g.InterpolationMode = InterpolationMode.Low;
            g.DrawImage(bgBmp, new Rectangle(0, 0, ClientSize.Width, ClientSize.Height));
            g.CompositingMode = CompositingMode.SourceOver;
        }
        g.CompositingQuality = CompositingQuality.HighSpeed;
        g.TranslateTransform(ox, oy);
        g.ScaleTransform(scale, scale);
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
        hits.Clear();
        float ease = (float)(1 - Math.Pow(1 - introT, 3));
        DrawChrome(g, t, ease);
        DrawHero(g, ease);
        if (setup)
            DrawInstaller(g, t, ease);
        else
            DrawLauncher(g, t, ease);
        DrawFooter(g);
    }

    void DrawChrome(Graphics g, double t, float ease)
    {
        using (var top = new SolidBrush(Color.FromArgb(150, 4, 9, 12))) g.FillRectangle(top, 0, 0, W, 58);
        using (var line = new Pen(Color.FromArgb(60, Scene.Teal), 1f)) g.DrawLine(line, 0, 58, W, 58);
        using (var red = new SolidBrush(Scene.Red)) g.FillRectangle(red, 0, 0, 4, H);
        Cube(g, 26, 12, 1.05f, t);
        Txt(g, "RICKUBIK", fTitle, Color.White, 74, 9);
        Txt(g, "MGSTT 2.1  ·  THE TWIN SNAKES  ·  PC", fMono, Color.FromArgb(160, Scene.Teal), 76, 37);
        Button(g, "min", new RectangleF(W - 140, 12, 38, 32), "—", false, true);
        Button(g, "max", new RectangleF(W - 96, 12, 38, 32), WindowState == FormWindowState.Maximized ? "❐" : "☐",
               false, true);
        Button(g, "close", new RectangleF(W - 52, 12, 38, 32), "✕", false, true, Scene.Red);
    }

    void DrawHero(Graphics g, float ease)
    {
        float x = 54 - (1 - ease) * 40;
        int a = (int)(255 * ease);
        Txt(g, "TACTICAL ESPIONAGE ACTION", fMono, Color.FromArgb(a * 2 / 3, Scene.Teal), x + 2, 104);
        Txt(g, "METAL GEAR", fBig, Color.FromArgb(a, 240, 244, 242), x, 122);
        Txt(g, "SOLID", fBig, Color.FromArgb(a, 240, 244, 242), x, 168);
        Txt(g, "THE TWIN SNAKES", fTitle, Color.FromArgb(a, Scene.Teal), x + 2, 222);
        using (var p = new Pen(Color.FromArgb(a, Scene.Red), 3f)) g.DrawLine(p, x + 2, 262, x + 2 + 80 * ease, 262);
        Txt(g,
            Lang.S(unRoot != null ? "ENCERRAR OPERAÇÃO"
                   : setup        ? "PREPARAR OPERAÇÃO"
                                  : "CENTRAL DE OPERAÇÕES"),
            fHead, Color.FromArgb(a * 3 / 4, Color.White), x + 2, 276);
    }

    void DrawFooter(Graphics g)
    {
        using (var b = new SolidBrush(Color.FromArgb(160, 3, 7, 9))) g.FillRectangle(b, 0, H - 34, W, 34);
        string left = !string.IsNullOrEmpty(error)
                          ? "■ " + Lang.S(error)
                          : (!string.IsNullOrEmpty(message) ? "■ " + Lang.S(message) : Lang.S("■ Pronto."));
        // one line here (cut with "…"); the installer's panel shows a long error whole
        using (
            var fb = new SolidBrush(
                string.IsNullOrEmpty(error)
                    ? Color.FromArgb(190, Scene.Ink)
                    : Color.FromArgb(255, 255, 110, 110))) using (var sf = new StringFormat(StringFormatFlags.NoWrap) {
            Trimming = StringTrimming.EllipsisCharacter
        }) g.DrawString(left, fSmall, fb, new RectangleF(22, H - 25, W - 200, 20), sf);
        TextRight(g, "LOCAL · 2.1", fMono, Color.FromArgb(120, Scene.Teal), W - 22, H - 24);
    }

    // glass panel on the right
    RectangleF Panel(Graphics g, float ease)
    {
        var r = new RectangleF(W - 520 + (1 - ease) * 60, 86, 486, H - 150);
        using (var path = Round(r, 10))
        {
            using (var b = new SolidBrush(Color.FromArgb((int)(170 * ease), 8, 16, 20))) g.FillPath(b, path);
            using (var p = new Pen(Color.FromArgb((int)(70 * ease), Scene.Teal), 1f)) g.DrawPath(p, path);
        }
        using (var red = new Pen(Color.FromArgb((int)(220 * ease), Scene.Red), 2f))
            g.DrawLine(red, r.X + 18, r.Y, r.X + 90, r.Y);
        return r;
    }

    // ---------------- widgets ----------------
    // the size of a chosen disc file (a split dump: all its parts), read once and not on every frame
    readonly Dictionary<string, long> slotBytes = new Dictionary<string, long>(StringComparer.OrdinalIgnoreCase);

    void Field(Graphics g, string s, float x, float y, float w)
    {
        using (var path = Round(new RectangleF(x, y, w, 28), 4))
        {
            using (var b = new SolidBrush(Color.FromArgb(130, 6, 14, 17))) g.FillPath(b, path);
            using (var p = new Pen(Color.FromArgb(50, Scene.Teal), 1f)) g.DrawPath(p, path);
        }
        var fmt = new StringFormat { Trimming = StringTrimming.EllipsisPath, FormatFlags = StringFormatFlags.NoWrap };
        using var br = new SolidBrush(Scene.Ink);
        g.DrawString(s, fBody, br, new RectangleF(x + 8, y + 5, w - 14, 20), fmt);
    }

    void Toggle(Graphics g, string id, string label, bool on, float x, float y)
    {
        var box = new RectangleF(x, y, 20, 20);
        hits.Add(new Hit { R = new RectangleF(x, y - 4, 300, 28), Id = id });
        using (var p = new Pen(Scene.Teal, 1.5f)) g.DrawRectangle(p, box.X, box.Y, box.Width, box.Height);
        if (on) using (var b = new SolidBrush(Scene.Teal)) g.FillRectangle(b, box.X + 4, box.Y + 4, 12, 12);
        Txt(g, label, fBody, Scene.Ink, x + 30, y + 1);
    }

    void Segment(Graphics g, string id, string label, bool on, float x, float y, float w)
    {
        var r = new RectangleF(x, y, w, 42);
        hits.Add(new Hit { R = r, Id = id });
        hover.TryGetValue(id, out var hv);
        using (var path = Round(r, 6))
        {
            using (var b = new SolidBrush(on ? Color.FromArgb(200, 18, 58, 60)
                                             : Color.FromArgb((int)(110 + 60 * hv), 10, 22, 26))) g.FillPath(b, path);
            using (var p = new Pen(on ? Scene.Teal : Color.FromArgb(60, Scene.Teal), on ? 2f : 1f)) g.DrawPath(p, path);
        }
        TextCenter(g, label, fBtn, on ? Color.White : Color.FromArgb(180, Scene.Ink), x + w / 2, y + 12);
    }

    void Button(Graphics g, string id, RectangleF r, string label, bool primary, bool enabled, Color? accent = null)
    {
        hits.Add(new Hit { R = r, Id = id, Enabled = enabled });
        hover.TryGetValue(id, out var hv);
        Color ac = accent ?? Scene.Teal;
        float down = pressed == id && r.Contains(mouse) ? 1 : 0;
        var rr = new RectangleF(r.X + down, r.Y + down, r.Width - 2 * down, r.Height - 2 * down);
        using (var path = Round(rr, 6))
        {
            Color fill = !enabled ? Color.FromArgb(70, 20, 30, 34)
                         : primary && accent.HasValue
                             ? Color.FromArgb((int)(170 + 70 * hv), (int)(ac.R * (0.6 + 0.3 * hv)),
                                              (int)(ac.G * (0.6 + 0.3 * hv)), (int)(ac.B * (0.6 + 0.3 * hv)))
                         : primary ? Color.FromArgb((int)(170 + 70 * hv), (int)(16 + 20 * hv), (int)(110 + 60 * hv),
                                                    (int)(104 + 60 * hv))
                                   : Color.FromArgb((int)(120 + 80 * hv), 12, 26, 30);
            using (var b = new SolidBrush(fill)) g.FillPath(b, path);
            using (var p = new Pen(enabled ? Color.FromArgb((int)(90 + 160 * hv), ac) : Color.FromArgb(40, ac), 1.2f))
                g.DrawPath(p, path);
        }
        TextCenter(g, label, primary ? fHead : fBtn, enabled ? Color.White : Color.FromArgb(90, 200, 200, 200),
                   rr.X + rr.Width / 2, rr.Y + rr.Height / 2 - (primary ? 9 : 8));
    }

    static void Cube(Graphics g, float x, float y, float s, double t)
    {
        Color[] colors = { Color.FromArgb(42, 218, 212), Color.FromArgb(94, 225, 126), Color.FromArgb(159, 92, 235) };
        PointF[][] faces = { new[] { new PointF(x, y + 8 * s), new PointF(x + 15 * s, y),
                                     new PointF(x + 30 * s, y + 8 * s), new PointF(x + 15 * s, y + 16 * s) },
                             new[] { new PointF(x, y + 8 * s), new PointF(x + 15 * s, y + 16 * s),
                                     new PointF(x + 15 * s, y + 33 * s), new PointF(x, y + 25 * s) },
                             new[] { new PointF(x + 15 * s, y + 16 * s), new PointF(x + 30 * s, y + 8 * s),
                                     new PointF(x + 30 * s, y + 25 * s), new PointF(x + 15 * s, y + 33 * s) } };
        for (int f = 0; f < 3; f++)
        {
            var q = faces[f];
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++)
                {
                    PointF Pt(float a, float b) => new PointF(q[0].X + (q[1].X - q[0].X) * a + (q[3].X - q[0].X) * b,
                                                              q[0].Y + (q[1].Y - q[0].Y) * a + (q[3].Y - q[0].Y) * b);
                    var r = new[] { Pt((i + .06f) / 3, (j + .06f) / 3), Pt((i + .94f) / 3, (j + .06f) / 3),
                                    Pt((i + .94f) / 3, (j + .94f) / 3), Pt((i + .06f) / 3, (j + .94f) / 3) };
                    // a light sweep travels over the stickers
                    double wave = Math.Sin(t * 1.6 - (f * 3 + i + j) * 0.55);
                    int alpha = (int)(185 + 60 * Math.Max(0, wave) + ((i + j) % 2) * 10);
                    using var br = new SolidBrush(Color.FromArgb(Math.Min(255, alpha), colors[f]));
                    g.FillPolygon(br, r);
                }
        }
    }

    static GraphicsPath Round(RectangleF r, float rad)
    {
        var p = new GraphicsPath();
        float d = rad * 2;
        p.AddArc(r.X, r.Y, d, d, 180, 90);
        p.AddArc(r.Right - d, r.Y, d, d, 270, 90);
        p.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90);
        p.AddArc(r.X, r.Bottom - d, d, d, 90, 90);
        p.CloseFigure();
        return p;
    }

    static void Txt(Graphics g, string s, Font f, Color c, float x, float y)
    {
        using var b = new SolidBrush(c);
        g.DrawString(s, f, b, x, y);
    }
    // (texto longo: quebra dentro da largura do painel)
    static void TxtBox(Graphics g, string s, Font f, Color c, float x, float y, float w)
    {
        using var b = new SolidBrush(c);
        g.DrawString(s, f, b, new RectangleF(x, y, w, 200));
    }
    static void TextRight(Graphics g, string s, Font f, Color c, float x, float y)
    {
        var sz = g.MeasureString(s, f);
        Txt(g, s, f, c, x - sz.Width, y);
    }
    static void TextCenter(Graphics g, string s, Font f, Color c, float x, float y)
    {
        var sz = g.MeasureString(s, f);
        Txt(g, s, f, c, x - sz.Width / 2, y);
    }

    // ---------------- input ----------------
    PointF Logical(Point p) => new PointF((p.X - ox) / scale, (p.Y - oy) / scale);

    protected override void OnMouseMove(MouseEventArgs e)
    {
        mouse = Logical(e.Location);
        if (dragging)
        {
            var s = PointToScreen(e.Location);
            Location = new Point(s.X - dragFrom.X, s.Y - dragFrom.Y);
        }
        Cursor = hits.Any(h => h.Enabled && h.R.Contains(mouse)) ? Cursors.Hand : Cursors.Default;
    }
    protected override void OnMouseLeave(EventArgs e) { mouse = new PointF(-1, -1); }
    protected override void OnMouseDown(MouseEventArgs e)
    {
        mouse = Logical(e.Location);
        var h = hits.LastOrDefault(x => x.R.Contains(mouse));
        if (h != null)
        {
            pressed = h.Enabled ? h.Id : null;
            return;
        }
        if (mouse.Y < 58 && e.Clicks >= 2)
        {
            ToggleMax();
            return;
        }  // (double click on the bar)
        if (mouse.Y < 58 && WindowState == FormWindowState.Normal)
        {
            dragging = true;
            dragFrom = e.Location;
        }
    }
    protected override void OnMouseUp(MouseEventArgs e)
    {
        dragging = false;
        mouse = Logical(e.Location);
        var h = hits.LastOrDefault(x => x.R.Contains(mouse));
        string id = pressed;
        pressed = null;
        if (h != null && h.Enabled && h.Id == id) Act(id);
    }
    protected override void OnKeyDown(KeyEventArgs e)
    {
        if (e.KeyCode == Keys.Escape)
        {
            if (job == null) Close();
        }
        else if (e.KeyCode == Keys.Enter)
        {
            if (setup && step >= 0 && step <= 1)
                Act("install");
            else if (!setup)
                Act("play");
            else if (step == 3)
                Act("openlauncher");
        }
    }
    protected override void OnDragEnter(DragEventArgs e)
    {
        e.Effect = setup && step >= 0 && step <= 1 && e.Data.GetDataPresent(DataFormats.FileDrop)
                       ? DragDropEffects.Copy
                       : DragDropEffects.None;
    }
    protected override void OnDragDrop(DragEventArgs e)
    {
        foreach (var f in (string[])e.Data.GetData(DataFormats.FileDrop))
            if (Directory.Exists(f))
                TakeFolder(f);
            else
                TakeDisc(f);
    }
    bool snapDone, snapping;
    protected override void OnFormClosing(FormClosingEventArgs e)
    {
        if (unJob != null && !unJob.IsCompleted)
        {
            e.Cancel = true;
            return;
        }  // (the files half gone: it ends first)
        if (job != null && !job.IsCompleted)
        {
            if (MessageBox.Show(this, Lang.S("Cancelar a instalação em andamento?"), "MGSTT 2.1",
                                MessageBoxButtons.YesNo) != DialogResult.Yes)
            {
                e.Cancel = true;
                return;
            }
            cancel.Cancel();
            try
            {
                job.Wait(5000);
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
        }
        // closing turns the window to dust (SnapClose.cs, our own); MGSTT_SNAP=0: plain close
        if (!snapDone && e.CloseReason == CloseReason.UserClosing && SnapClose.Enabled)
        {
            if (snapping)
            {
                snapDone = true;
                base.OnFormClosing(e);
                return;
            }  // (a second close while the dust plays: close now)
            e.Cancel = true;
            snapping = true;
            try
            {
                tick.Stop();
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
            BeginInvoke(new Action(() => SnapClose.Run(this, () =>
                                                             {
                                                                 snapDone = true;
                                                                 try
                                                                 {
                                                                     Close();
                                                                 }
                                                                 catch (Exception ignored)
                                                                 {
                                                                     Err.Ignore(ignored);
                                                                 }
                                                             })));  // (after this close request returns)
            return;
        }
        base.OnFormClosing(e);
    }

    void Act(string id)
    {
        if (id == "report")
        {
            StartReport();
            return;
        }
        error = "";
        try
        {
            switch (id)
            {
            case "close":
            case "close2":
                Close();
                break;
            case "min":
                WindowState = FormWindowState.Minimized;
                break;
            case "max":
                ToggleMax();
                break;
            case "pick1":
            case "pick2":
                using (var d = new OpenFileDialog {
                    Filter = Lang.S("Imagens de disco") +
                             " (*.iso;*.gcm;*.rvz;*.wia;*.gcz;*.ciso)|*.iso;*.gcm;*.rvz;*.wia;*.gcz;*.ciso|" +
                             Lang.S("Todos os arquivos") + "|*.*",
                    Title = Lang.S(id == "pick1" ? "Disco 1" : "Disco 2")
                }) if (d.ShowDialog(this) == DialogResult.OK) TakeDisc(d.FileName);
                break;
            case "pickdest":
                using (var d = new FolderBrowserDialog {
                    Description = Lang.S("Onde instalar (uma pasta MGSTT-2.1 nova é criada dentro)")
                }) if (d.ShowDialog(this) == DialogResult.OK)
                    dest = Core.InstalledAt(d.SelectedPath) != null ? d.SelectedPath : Path.Combine(d.SelectedPath, "MGSTT-2.1");
                break;
            case "shortcut":
                shortcut = !shortcut;
                break;
            case "optionalart":
                DataPacks.WithOptional = !DataPacks.WithOptional;
                break;
            case "keepsaves":
                keepSaves = !keepSaves;
                break;
            case "uncancel":
                Close();
                break;
            case "uninstall":
                if (unInst == null || unJob != null || unStep != 0) break;
                if (Uninstaller.GameRunning(unRoot)) throw Err.E(207, Lang.S("Feche o jogo antes de desinstalar."));
                progress = new Progress();
                string ur = unRoot;
                bool ks = keepSaves;
                var upr = progress;
                unJob = Task.Run(() => Uninstaller.Run(ur, ks, upr, CancellationToken.None));
                unStep = 1;
                break;
            case "unsaves":
                if (unKept != null && Directory.Exists(unKept)) Process.Start("explorer.exe", "\"" + unKept + "\"");
                break;
            case "install":
                if (disc1 == null || disc2 == null)
                {
                    error = "Escolha os dois discos";
                    break;
                }
                progress = new Progress();
                cancel = new CancellationTokenSource();
                speedBytes = 0;
                speedT = 0;
                speedMBs = 0;
                string d1 = disc1, d2 = disc2, to = dest;
                bool over = Core.InstalledAt(to) != null;  // (as the screen says: the player's Profile goes along)
                job = Task.Run(() => Core.Install(to, d1, d2, progress, cancel.Token, over));
                step = 2;
                break;
            case "cancel":
                cancel?.Cancel();
                message = "Cancelando…";
                break;
            case "lang0":
            case "lang1":
            case "lang2":
            case "lang3":
            case "lang4":
            case "lang5":
            case "lang6":
            case "lang7":
                Lang.Code = language = Lang.Codes[id[4] - '0'];
                step = 0;
                UiSound.Play(UiSound.Kind.Choose);
                break;
            case "openlauncher":
                Process.Start(new ProcessStartInfo(Path.Combine(dest, "MGSTT.exe")) { WorkingDirectory = dest,
                                                                                      UseShellExecute = true });
                Close();
                break;
            case "dx12":
                backend = "1";
                break;
            case "vk":
                backend = "2";
                break;
            case "langprev":
                language = LangCodes[(Array.IndexOf(LangCodes, language) + LangCodes.Length - 1) % LangCodes.Length];
                break;
            case "langnext":
                language = LangCodes[(Array.IndexOf(LangCodes, language) + 1) % LangCodes.Length];
                break;
            case "saves":
                string sv = Core.Safe(root, inst.profile + "\\saves");
                Directory.CreateDirectory(sv);
                Process.Start("explorer.exe", "\"" + sv + "\"");
                break;
            case "licenses":
                string lic = Path.Combine(root, "LICENCAS");
                if (Directory.Exists(lic))
                    Process.Start("explorer.exe", "\"" + lic + "\"");
                else
                    error = Lang.S("Pasta LICENCAS não encontrada");
                break;
            case "play":
                if (inst == null || game != null) break;
                game = Core.Launch(root, inst, backend, language);
                message = "Em operação. O launcher volta quando o jogo fechar.";
                WindowState = FormWindowState.Minimized;
                break;
            }
        }
        catch (Exception ex)
        {
            error = Core.Friendly(ex);
        }
    }

    // (review) render one picture off screen: --snapshot <png> <setup|launcher> <seconds> [disc1 disc2 | progress]
    public void Snapshot(string png, double t, string[] extra)
    {
        fixedT = t;
        introT = 1;
        stepAnim = step;
        if (unRoot != null)  // (the uninstaller: its three steps, nothing deleted)
        {
            if (extra.Length >= 2 && extra[1] == "progress")
            {
                unStep = 1;
                progress = new Progress { Total = 5210, Done = 2084 };
            }
            if (extra.Length >= 2 && extra[1] == "done")
            {
                unStep = 2;
                unKept = Path.Combine(Uninstaller.SavesCopyDir(), "2026-12-14_14-00");
            }
            extra = new string[0];
        }
        // (tutorials) MGSTT_SHOT_DEST=<folder>: the destination shown (default: the user's folder, so no personal path in pictures)
        string shotDest = Environment.GetEnvironmentVariable("MGSTT_SHOT_DEST");
        if (!string.IsNullOrEmpty(shotDest)) dest = shotDest;
        if (extra.Length >= 2 && File.Exists(extra[0]))
        {
            TakeDisc(extra[0]);
            TakeDisc(extra[1]);
            stepAnim = step;
        }
        if (extra.Length >= 1 && Directory.Exists(extra[0]))
        {
            TakeFolder(extra[0]);
            stepAnim = step;
        }  // (tests: a dropped folder)
        if (extra.Length >= 1 && extra[0] == "progress")
        {
            progress = new Progress { Total = 14L << 30, Done = 6L << 30, Phase = "Instalando a edição USA" };
            speedMBs = 412;
            step = 2;
            stepAnim = 2;
        }
        if (extra.Length >= 1 && extra[0] == "done")
        {
            done = new Installed { region = "USA" };
            step = 3;
            stepAnim = 3;
        }
        if (extra.Length >= 1 && extra[0] == "hover") mouse = new PointF(W - 300, H - 130);
        using var bmp = new Bitmap(ClientSize.Width, ClientSize.Height);
        CreateControl();
        DrawToBitmap(bmp, new Rectangle(Point.Empty, ClientSize));
        bmp.Save(png, System.Drawing.Imaging.ImageFormat.Png);
    }

    protected override void Dispose(bool disposing)
    {
        if (disposing)
        {
            tick.Dispose();
            scene.Dispose();
        }
        base.Dispose(disposing);
    }
}
