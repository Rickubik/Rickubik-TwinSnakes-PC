// MGSTT 2.1 - the launcher's window: layout, sections, graphics choices, starting the game, painting.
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
partial class LauncherVisual : Form
{
    const int W = 1120, H = 680;
    readonly Color bg = Color.FromArgb(10, 15, 19), muted = Color.FromArgb(140, 161, 165),
                   teal = Color.FromArgb(153, 218, 205), white = Color.FromArgb(231, 239, 235),
                   red = Color.FromArgb(191, 76, 67);
    readonly bool preview;
    Installed installation;
    string message;
    int section = 0, backend = 0;
    bool running = false;
    float k = 1;
    Image cover;
    float navY = 193;
    int[] navPositions = { 193, 400, 253, 193, 385, 313 };
    bool preferences = false, reduceMotion = false, sidebarTarget = false;
    int lastMain = 0, sidebarPhase = 0;
    float sidebarOffset = 0;
    long lastPulse = 0;
    Stopwatch sidebarTransition = Stopwatch.StartNew(), pulseClock = Stopwatch.StartNew();
    TacticalButton exitNav, backNav, renderNav, audioNav, motionNav, soundPref, motionPref, maxButton;
    TacticalButton[] gfx = new TacticalButton[10];
    string[] gfxLabels = { "PRESET GR\u00c1FICO",
                           "RESOLU\u00c7\u00c3O INTERNA",
                           "MSAA",
                           "ANISOTR\u00d3PICO",
                           "QUADROS",
                           "JANELA DO JOGO",
                           "VSYNC",
                           "SHADERS ANTECIPADOS",
                           "TEXTURAS HD / CACHE",
                           "PROPOR\u00c7\u00c3O" };
    string[][] gfxOptions = { new[] { "CUSTOM", "GAMECUBE", "NEXT GEN", "PSX HD", "VANILLA HD" },
                              new[] { "JANELA", "480p", "960p", "1440p", "2160p / 4K" },
                              new[] { "OFF", "2x", "4x", "8x BETA" },
                              new[] { "OFF", "2x", "4x", "8x", "16x" },
                              new[] { "NATIVO / 30", "60 FPS" },
                              new[] { "AUTO", "1280x720", "1920x1080", "2560x1440", "3840x2160", "TELA CHEIA" },
                              new[] { "OFF", "ON" },
                              new[] { "OFF", "ON" },
                              new[] { "OFF", "ON" },
                              new[] { "4:3", "16:9", "JANELA" } };
    int[] values = { 0, 4, 2, 4, 1, 0, 1, 1, 1, 1 };
    bool gfxChanged = false;
    bool[] dirty = new bool[10];
    System.Collections.Generic.Dictionary<Control, Rectangle> logical =
        new System.Collections.Generic.Dictionary<Control, Rectangle>();
    float ox = 0, oy = 0, sceneTime = 0;
    bool maximized = false;
    Image[] snakeFrames;
    long lastScene;
    bool artReady = false;
    Bitmap overlayCache;
    string overlayKey = "";
    Rectangle exactNormal;
    bool pendingRestore = false;
    const int WM_SYSCOMMAND = 0x112, SC_MINIMIZE = 0xF020, SC_MAXIMIZE = 0xF030, SC_RESTORE = 0xF120, SC_CLOSE = 0xF060;
    [DllImport("user32.dll")]
    static extern IntPtr SendMessage(IntPtr hwnd, int msg, IntPtr w, IntPtr l);
    protected override CreateParams CreateParams
    {
        get {
            var p = base.CreateParams;
            p.Style |= 0x00CF0000;
            return p;
        }
    }
    [StructLayout(LayoutKind.Sequential)] struct NativeRect
    {
        public int Left, Top, Right, Bottom;
    }
    protected override void WndProc(ref Message m)
    {
        if (m.Msg == 0x83)
        { // keep custom client title, retain the standard resizable system window
            if (m.WParam != IntPtr.Zero && WindowState == FormWindowState.Maximized)
            {
                var work = System.Windows.Forms.Screen.FromHandle(Handle).WorkingArea;
                Marshal.StructureToPtr(
                    new NativeRect { Left = work.Left, Top = work.Top, Right = work.Right, Bottom = work.Bottom },
                    m.LParam, false);
            }
            m.Result = IntPtr.Zero;
            return;
        }
        if (m.Msg == 0x84 && IsHandleCreated)
        {
            long lp = m.LParam.ToInt64();
            var q = PointToClient(new Point((short)(lp & 65535), (short)((lp >> 16) & 65535)));
            int e = 8, hit = 1;
            if (WindowState == FormWindowState.Normal)
            {
                bool l = q.X < e, r = q.X >= ClientSize.Width - e, t = q.Y < e, b = q.Y >= ClientSize.Height - e;
                hit = t ? (l ? 13 : r ? 14 : 12) : b ? (l ? 16 : r ? 17 : 15) : l ? 10 : r ? 11 : 1;
            }
            if (hit == 1 && q.Y >= oy && q.Y < oy + 54 * k && q.X < ox + 930 * k) hit = 2;
            m.Result = (IntPtr)hit;
            return;
        }
        if (m.Msg == WM_SYSCOMMAND)
        {
            int cmd = (int)m.WParam.ToInt64() & 0xfff0;
            if (cmd == SC_MAXIMIZE && WindowState == FormWindowState.Normal) exactNormal = Bounds;
            if (cmd == SC_RESTORE && WindowState == FormWindowState.Maximized && exactNormal.Width > 0)
            {
                pendingRestore = true;
                base.WndProc(ref m);
                if (!IsDisposed && IsHandleCreated)
                    BeginInvoke(new Action(() =>
                                           {
                                               if (!IsDisposed && WindowState == FormWindowState.Normal)
                                               {
                                                   Bounds = exactNormal;
                                                   pendingRestore = false;
                                                   Relayout();
                                               }
                                           }));
                return;
            }
        }
        base.WndProc(ref m);
    }
    void Sys(int cmd)
    {
        SendMessage(Handle, WM_SYSCOMMAND, (IntPtr)cmd, IntPtr.Zero);
    }
    void ToggleMax() { Sys(WindowState == FormWindowState.Maximized ? SC_RESTORE : SC_MAXIMIZE); }
    protected override void OnLocationChanged(EventArgs e)
    {
        base.OnLocationChanged(e);
        if (maxButton != null && WindowState == FormWindowState.Normal && !pendingRestore && !maximized)
            exactNormal = Bounds;
    }

    protected override void OnResize(EventArgs e)
    {
        base.OnResize(e);
        if (maxButton == null || play == null || WindowState == FormWindowState.Minimized) return;
        maximized = WindowState == FormWindowState.Maximized;
        maxButton.Text = maximized ? "\u2750" : "\u25a1";
        Relayout();
    }
    void Relayout()
    {
        if (logical.Count == 0) return;
        float prior = k;
        k = Math.Max(.25f, Math.Min(ClientSize.Width / (float)W, ClientSize.Height / (float)H));
        ox = (ClientSize.Width - W * k) * .5f;
        oy = (ClientSize.Height - H * k) * .5f;
        foreach (var kv in logical)
        {
            var r = kv.Value;
            var b = kv.Key;
            b.SetBounds((int)(ox + r.X * k), (int)(oy + r.Y * k), (int)(r.Width * k), (int)(r.Height * k));
            if (Math.Abs(prior - k) > .015f)
            {
                var old = b.Font;
                float pt;
                if (!fontPt.TryGetValue(b, out pt)) pt = 10;
                b.Font = new Font("Segoe UI Semibold", Math.Max(pt < 10 ? 6.5f : 8, pt * k));
                old.Dispose();
            }
        }
        play.ShapeCircle();
        Invalidate();
    }
    // CUSTOM's own choices: what settings.ini has while no preset is on, else what was kept when one was chosen
    // (settings-custom.ini, by the game's menu or by this launcher: Core.KeepCustom). null: nothing kept
    int[] ownValues = null;
    bool presetOn = false;  // settings.ini has a preset on

    void CycleGfx(int i)
    {
        values[i] = (values[i] + 1) % gfxOptions[i].Length;
        gfxChanged = true;
        dirty[i] = true;
        if (i == 0)
        {
            int p = values[0];
            int w = values[5], vs = values[6], sh = values[7];  // (no preset sets the window, V-Sync or the shaders)
            if (p != 0 || ownValues != null)
                values = p == 0   ? new[] { 0, ownValues[1], ownValues[2], ownValues[3], ownValues[4],
                                            w, vs, sh, ownValues[8], ownValues[9] }
                         : p == 1 ? new[] { 1, 1, 0, 0, 0, w, vs, sh, 0, 0 }
                         : p == 3 ? new[] { 3, 4, 3, 4, 1, w, vs, sh, 1, 0 }
                         : p == 4 ? new[] { 4, 4, 2, 4, 1, w, vs, sh, 1, 1 }
                                  : new[] { 2, 4, 2, 4, 1, w, vs, sh, 1, 1 };
            // (all the way round to CUSTOM: the last preset's numbers are not the player's)
            foreach (int j in new[] { 1, 2, 3, 4, 8, 9 }) dirty[j] = p != 0 || ownValues == null;
        }
        else if (i != 5 && i != 6 && i != 7)
            values[0] = 0;
        PlaySound();
        RefreshSection();
    }
    static int IniInt(System.Collections.Generic.Dictionary<string, string> d, string key, int fallback)
    {
        string q;
        int n;
        return d.TryGetValue(key, out q) && int.TryParse(q, out n) ? n : fallback;
    }
    // the page's options as a settings file has them
    static int[] GraphicsOf(System.Collections.Generic.Dictionary<string, string> d)
    {
        int preset = IniInt(d, "preset", 0), msaa = IniInt(d, "msaa", 4), aspect = IniInt(d, "aspect", 1);
        return new[] { preset == 1 || preset == 2 ? preset
                       : preset == 4 ? 3
                       : preset == 5 ? 4
                                     : 0,  // (preset 4 = PSX HD, option 3; 5 = VANILLA HD, option 4)
                       Math.Max(0, Math.Min(4, IniInt(d, "resolution", 4))),
                       msaa >= 8 ? 3 : msaa >= 4 ? 2 : msaa >= 2 ? 1 : 0,
                       Math.Max(0, Array.IndexOf(new[] { 1, 2, 4, 8, 16 }, IniInt(d, "anisotropy", 16))),
                       IniInt(d, "fps", 60) == 30 ? 0 : 1,
                       IniInt(d, "fullscreen", 0) != 0 ? 5 : 0,
                       IniInt(d, "vsync", 1) != 0 ? 1 : 0,
                       IniInt(d, "precompile_shaders", 1) != 0 ? 1 : 0,
                       IniInt(d, "custom_textures", 1) != 0 && IniInt(d, "prefetch_textures", 1) != 0 ? 1 : 0,
                       aspect == 0 ? 0 : aspect == 5 ? 2 : 1 };
    }
    void LoadGraphics()
    {
        if (installation == null) return;
        try
        {
            string ini = Core.Safe(Core.Root, installation.profile + "\\settings.ini");
            var d = Core.ReadIni(ini);
            values = GraphicsOf(d);
            presetOn = values[0] != 0;
            var kept = presetOn ? Core.ReadIni(Core.CustomPath(ini)) : d;
            ownValues = kept.Count > 0 ? GraphicsOf(kept) : null;
            if (values[5] == 0) try
                {
                    foreach (var l in File.ReadAllLines(Core.Safe(Core.Root, installation.profile + "\\launcher.ini")))
                    {
                        int w;
                        if (l.StartsWith("launcher_window=") && int.TryParse(l.Substring(16), out w) && w > 0 && w < 5)
                            values[5] = w;
                    }
                }
                catch (Exception ignored)
                {
                    Err.Ignore(ignored);
                }
            backend = IniInt(d, "backend", 1) == 2 ? 1 : 0;
            string lang;
            if (d.TryGetValue("language", out lang))
            {
                int j = Array.IndexOf(codes, lang);
                if (j >= 0) locale = j;
                if (j >= 0) gameLanguage = lang;
            }
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
    }
    string GraphicsArgs()
    {
        string[] pairs = { "",
                           "resolution=" + values[1],
                           "msaa=" + new[] { 1, 2, 4, 8 }[values[2]],
                           "anisotropy=" + new[] { 1, 2, 4, 8, 16 }[values[3]],
                           "fps=" + (values[4] == 0 ? 30 : 60),
                           "fullscreen=" + (values[5] == 5 ? 1 : 0),
                           "vsync=" + values[6],
                           "precompile_shaders=" + values[7],
                           "custom_textures=" + values[8] + ";prefetch_textures=" + values[8],
                           "aspect=" + new[] { 0, 1, 5 }[values[9]] };
        var list = new System.Collections.Generic.List<string>();
        for (int i = 1; i < 10; i++)
            if (dirty[i]) list.Add(pairs[i]);
  // a chosen preset goes to the game whole (apply_preset: vanilla rest, mods, sides...), not only these keys
        if (values[0] != 0 && dirty[0])
        {
            int pv = values[0] == 3 ? 4 : values[0] == 4 ? 5 : values[0];
            list.Add("preset=" + pv);
            list.Add("apply_preset=" + pv);
        }
        // CUSTOM over a preset: the game puts the player's own settings back (Core.Launch adds what was changed here)
        else if (values[0] == 0 && dirty[0] && presetOn && ownValues != null)
            list.Add("apply_preset=custom");
        else if (dirty[1] || dirty[2] || dirty[3] || dirty[4] || dirty[8] || dirty[9])
            list.Add("preset=0");
        return String.Join(";", list.ToArray());
    }

    void DrawSnakeBackdrop(Graphics g)
    {
        if (snakeFrames == null || snakeFrames[0] == null) return;
        int a = reduceMotion ? 0 : ((int)sceneTime) % 4;
        int[] seq = { 0, 1, 2, 1, 0 };
        float mix = reduceMotion ? 0 : sceneTime - (int)sceneTime;
        var dst = new Rectangle(0, 54, W, 571);
        g.DrawImage(snakeFrames[seq[a]], dst);
        if (mix > .01f)
        {
            using (var attrs = new System.Drawing.Imaging.ImageAttributes())
            {
                var m = new System.Drawing.Imaging.ColorMatrix();
                m.Matrix33 = mix;
                attrs.SetColorMatrix(m);
                var im = snakeFrames[seq[a + 1]];
                g.DrawImage(im, dst, 0, 0, im.Width, im.Height, GraphicsUnit.Pixel, attrs);
            }
        }
        Fill(g, dst, Color.FromArgb(108, 7, 16, 19));
    }
    // the background snakes: 214 frames at 24/s, decoded and scaled on SnakeReel's own thread; the window only
    // copies the ready picture
    SnakeReel reel;
    int reelSeen = -1;
    Bitmap baseCache;
    Size baseSize;
    Rectangle ReelRect()
    {
        return new Rectangle((int)Math.Round(ox), (int)Math.Round(oy + 54 * k), (int)Math.Round(W * k),
                             (int)Math.Round(571 * k));
    }
    void EnsureBase()
    {
        var cs = ClientSize;
        if (baseCache != null && baseSize == cs) return;
        if (baseCache != null) baseCache.Dispose();
        baseSize = cs;
        baseCache = new Bitmap(Math.Max(1, cs.Width), Math.Max(1, cs.Height),
                               System.Drawing.Imaging.PixelFormat.Format32bppPArgb);
        using (var g = Graphics.FromImage(baseCache))
        {
            g.Clear(bg);
            g.TranslateTransform(ox, oy);
            g.ScaleTransform(k, k);
            using (var b = new LinearGradientBrush(new Rectangle(0, 0, W, H), Color.FromArgb(19, 34, 39), bg, 28))
                g.FillRectangle(b, 0, 0, W, H);
        }
    }
    void Radio(Graphics g, float x, float y)
    {
        T(g, "SIGNAL / LOCAL", x, y, 9, muted, FontStyle.Regular, "Consolas");
        for (int i = 0; i < 26; i++)
        {
            float a = reduceMotion
                          ? .3f
                          : (float)Math.Abs(Math.Sin(i * .62 + sceneTime * 1.9) * Math.Cos(i * .29 - sceneTime));
            float h = 3 + 12 * a;
            Fill(g, new RectangleF(x + i * 4, y + 21 - h / 2, 2, h),
                 Color.FromArgb(95 + (int)(100 * a), 107, 201, 186));
        }
    }

    ToolTip hints = new ToolTip();
    TacticalButton[] SideItems()
    {
        return new[] { nav[0],  nav[1],  nav[2],    nav[3],   nav[4],   nav[5],
                       exitNav, backNav, renderNav, audioNav, motionNav };
    }
    void SwitchSidebar(bool show)
    {
        if (preferences == show || sidebarPhase == 1) return;
        sidebarTarget = show;
        PlaySound();
        if (reduceMotion)
        {
            ApplySidebar(show);
            return;
        }
        sidebarPhase = 1;
        sidebarTransition.Restart();
    }
    void ApplySidebar(bool show)
    {
        if (show) lastMain = section;
        preferences = show;
        section = show ? 1 : lastMain;
        sidebarPhase = reduceMotion ? 0 : 2;
        sidebarTransition.Restart();
        transition.Restart();
        RefreshSection();
    }

    void ToggleSound()
    {
        sound = !sound;
        UiSound.Muted = !sound;
        Lang.SetIni(profDir, "ui_sound", sound ? "1" : "0");
        soundButton.Muted = !sound;
        soundButton.AccessibleName = sound ? "Silenciar sons" : "Ativar sons";
        soundButton.Invalidate();
        if (sound) PlaySound();
        RefreshSection();
    }
    void ToggleMotion()
    {
        reduceMotion = !reduceMotion;
        Lang.SetIni(profDir, "ui_motion", reduceMotion ? "0" : "1");
        if (reduceMotion)
        {
            play.Pulse = 0;
            play.Invalidate();
        }
        RefreshSection();
    }
    float SelectedRow()
    {
        if (!preferences) return section == 2 ? 253 : section == 7 ? 313 : 193;
        return section == 3 ? 193 : section == 5 ? 289 : section == 6 ? 337 : section == 4 ? 385 : 241;
    }

    TacticalButton[] nav = new TacticalButton[6];
    TacticalButton dx, vk, play, open, directBtn, uninstallBtn, reportBtn, close, min;

    string[] names = { "01   IN\u00cdCIO", "02   CONFIGURA\u00c7\u00d5ES", "03   ARQUIVOS", "04   IDIOMA", "05   SOBRE",
                       "06   SAVES" };
    string[] codes = { "pt-br", "en", "fr", "de", "es", "it", "ja", "ko" };
    string[] languageNames = { "PORTUGU\u00caS BR", "ENGLISH",  "FRAN\u00c7AIS",      "DEUTSCH",
                               "ESPA\u00d1OL",      "ITALIANO", "\u65e5\u672c\u8a9e", "\ud55c\uad6d\uc5b4" };
    int[] editions = { -1, 0, 1, 2, 3, 4, 5, -1 };
    int locale = 0, art = 0, page = 0;
    string gameLanguage;  // settings.ini language= (LoadGraphics), when it is one of codes
    bool manual = false, turning = false, sound = true;
    float angle = 0, targetAngle = 0;
    int lastX;
    Image back, spine, manualFront, manualBack, manualPage;
    TacticalButton[] languages = new TacticalButton[8];
    TacticalButton manualButton, previous, next, soundButton;
    // first start: the language picker (Lang.cs); the choice goes to Profile\launcher.ini ui_language= and to the game
    bool askLang = false;
    TacticalButton[] firstLang = new TacticalButton[8];
    string profDir, ver = Updater.CurrentVersion;
    readonly Color amber = Color.FromArgb(225, 174, 91);
    System.Windows.Forms.Timer motion = new System.Windows.Forms.Timer { Interval = 16 };
    System.Diagnostics.Stopwatch transition = System.Diagnostics.Stopwatch.StartNew();
    System.Media.SoundPlayer clickSound, backSound;
    string[] artifactNames = { "USA / EN", "PAL / FR", "PAL / DE", "PAL / ES", "PAL / IT", "JAP / JA" };
    string[] headings = { "IN\u00cdCIO", "CONFIGURA\u00c7\u00d5ES", "ARQUIVOS", "IDIOMA", "SOBRE" };
    string[][] translatedNav = {
        new[] { "IN\u00cdCIO", "CONFIGURA\u00c7\u00d5ES", "ARQUIVOS", "IDIOMA", "SOBRE", "SAVES" },
        new[] { "HOME", "SETTINGS", "FILES", "LANGUAGE", "ABOUT", "SAVES" },
        new[] { "ACCUEIL", "PARAM\u00c8TRES", "FICHIERS", "LANGUE", "\u00c0 PROPOS", "SAUVEGARDES" },
        new[] { "START", "OPTIONEN", "DATEIEN", "SPRACHE", "INFO", "SPIELST\u00c4NDE" },
        new[] { "INICIO", "AJUSTES", "ARCHIVOS", "IDIOMA", "ACERCA DE", "PARTIDAS" },
        new[] { "HOME", "IMPOSTAZIONI", "FILE", "LINGUA", "INFO", "SALVATAGGI" },
        new[] { "\u30db\u30fc\u30e0", "\u8a2d\u5b9a", "\u30d5\u30a1\u30a4\u30eb", "\u8a00\u8a9e", "\u60c5\u5831",
                "\u30bb\u30fc\u30d6" },
        new[] { "\ud648", "\uc124\uc815", "\ud30c\uc77c", "\uc5b8\uc5b4", "\uc815\ubcf4", "\uc138\uc774\ube0c" }
    };
    void PlaySound(bool back = false)
    {
        if (!sound) return;
        try
        {
            if (back && backSound == null) backSound = Audio("ui_exit.wav");
            if (!back && clickSound == null) clickSound = Audio("ui_cursor.wav");
            var p = back ? backSound : clickSound;
            if (p != null) p.Play();
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
    }
    System.Media.SoundPlayer Audio(string name)
    {
        try
        {
            var s = LauncherArt.Open(name);
            if (s == null) return null;
            var p = new System.Media.SoundPlayer(s);
            p.Load();
            return p;
        }
        catch
        {
            return null;
        }
    }
    void Swap(ref Image image, string name)
    {
        if (image != null) image.Dispose();
        image = LoadArt(name);
    }
    int InstalledArt()
    {
        if (installation != null && (installation.region == "JAP" || installation.region == "KO")) return 5;
        return 0;
    }
    // the launcher's choice is the game's too: launcher.ini ui_language= and settings.ini language= together
    // (Lang.Pick reads settings.ini first, where the game's own menu writes)
    void SaveLanguage(string code)
    {
        Lang.SetIni(profDir, "ui_language", code);
        if (installation == null) return;
        try
        {
            Core.WriteIni(Core.Safe(Core.Root, installation.profile + "\\settings.ini"),
                          new System.Collections.Generic.Dictionary<string, string> { ["language"] = code });
            gameLanguage = code;
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
    }
    void PickLocale(int i)
    {
        locale = i;
        Lang.Code = codes[i];
        art = editions[i] < 0 ? InstalledArt() : editions[i];
        foreach (var im in new[] { cover, back, spine, manualFront, manualBack, manualPage })
            if (im != null) im.Dispose();
        cover = back = spine = manualFront = manualBack = manualPage = null;
        manual = false;
        page = 0;
        targetAngle = angle = 0;
        if (artReady) cover = LoadArt(art + "-front");
        transition.Restart();
        if (artReady) PlaySound();
        RefreshSection();
    }
    void UpdatePage()
    {
        if (manual)
        {
            if (art == 0)
                Swap(ref manualPage, "usa-page-" + page.ToString("00"));
            else if (page == 0 && manualFront == null)
                manualFront = LoadArt(art + "-manualfront");
            else if (page == 1 && manualBack == null)
                manualBack = LoadArt(art + "-manualback");
        }
        else if (manualPage != null)
        {
            manualPage.Dispose();
            manualPage = null;
        }
        overlayKey = "";
        RefreshSection();
    }
    void ChangeSection(int i)
    {
        if (section == i || sidebarPhase == 1) return;
        section = i;
        transition.Restart();
        PlaySound();
        RefreshSection();
    }
    void Cube(Graphics g, float x, float y)
    {
        Color[] colors = { Color.FromArgb(42, 218, 212), Color.FromArgb(94, 225, 126), Color.FromArgb(159, 92, 235) };
        PointF[][] faces = { new[] { new PointF(x, y + 8), new PointF(x + 15, y), new PointF(x + 30, y + 8),
                                     new PointF(x + 15, y + 16) },
                             new[] { new PointF(x, y + 8), new PointF(x + 15, y + 16), new PointF(x + 15, y + 33),
                                     new PointF(x, y + 25) },
                             new[] { new PointF(x + 15, y + 16), new PointF(x + 30, y + 8), new PointF(x + 30, y + 25),
                                     new PointF(x + 15, y + 33) } };
        for (int f = 0; f < 3; f++)
        {
            var q = faces[f];
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++)
                {
                    Func<float, float, PointF> pt = (a, b) =>
                        new PointF(q[0].X + (q[1].X - q[0].X) * a + (q[3].X - q[0].X) * b,
                                   q[0].Y + (q[1].Y - q[0].Y) * a + (q[3].Y - q[0].Y) * b);
                    var r = new[] { pt((i + .04f) / 3, (j + .04f) / 3), pt((i + .96f) / 3, (j + .04f) / 3),
                                    pt((i + .96f) / 3, (j + .96f) / 3), pt((i + .04f) / 3, (j + .96f) / 3) };
                    using (var br = new SolidBrush(Color.FromArgb(205 + ((i + j) % 2) * 50, colors[f])))
                        g.FillPolygon(br, r);
                }
        }
    }
    void DrawCase(Graphics g)
    {
        if (manual)
        {
            Image im = art == 0 ? manualPage : (page == 0 ? manualFront : manualBack);
            if (im != null)
            {
                float h = 408, w = Math.Min(340, im.Width * h / im.Height);
                g.DrawImage(im, 905 - w / 2, 101, w, h);
            }
            return;
        }
        if (cover == null) return;
        double a = angle * Math.PI / 180;
        float co = (float)Math.Cos(a), si = (float)Math.Sin(a);
        float h2 = 392, w2 = Math.Min(288, cover.Width * h2 / cover.Height);
        if (co < 0 && back == null) back = LoadArt(art + "-back");
        if (Math.Abs(si) > .05f && spine == null) spine = LoadArt(art + "-spine");
        float half = w2 / 2, depth = 15;
        float cx = 905, top = 112;
        float dx = co * half, ds = si * depth;
        bool front = co >= 0;
        Image face = front ? cover : back;
        float lo = cx - Math.Abs(dx), hi = cx + Math.Abs(dx);
        using (var shadow = new SolidBrush(Color.FromArgb(65, 0, 0, 0))) g.FillEllipse(shadow, 765, 490, 280, 29);
        if (spine != null && Math.Abs(ds) > 1)
        {
            float edge = si >= 0 ? hi : lo;
            float outer = edge + (si >= 0 ? Math.Abs(ds) : -Math.Abs(ds));
            float left = Math.Min(edge, outer);
            g.DrawImage(spine, new PointF[] { new PointF(left, top + 4), new PointF(left + Math.Abs(ds), top),
                                              new PointF(left, top + h2 + 4) });
        }
        if (face != null && hi - lo > 1)
            g.DrawImage(face, new PointF[] { new PointF(lo, top), new PointF(hi, top), new PointF(lo, top + h2) });
        using (var pn = new Pen(Color.FromArgb(185, 140, 163, 162)))
            g.DrawRectangle(pn, lo, top, Math.Max(1, hi - lo), h2);
    }

    public LauncherVisual(bool preview)
    {
        this.preview = preview;
        Text = "MGSTT 2.1 | Launcher";
        FormBorderStyle = FormBorderStyle.None;
        MaximizeBox = true;
        MinimizeBox = true;
        MinimumSize = new Size(760, 460);
        StartPosition = FormStartPosition.CenterScreen;
        AutoScaleMode = AutoScaleMode.None;
        DoubleBuffered = true;
        BackColor = bg;
        Rectangle wa = System.Windows.Forms.Screen.FromPoint(Cursor.Position).WorkingArea;
        k = Math.Min(1.15f, Math.Min((wa.Width - 40f) / W, (wa.Height - 40f) / H));
        k = Math.Max(.55f, k);
        ClientSize = new Size((int)(W * k), (int)(H * k));
        StartPosition = FormStartPosition.Manual;
        Location = new Point(wa.Left + (wa.Width - Width) / 2, wa.Top + (wa.Height - Height) / 2);
        try
        {
            Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
        // Audio loaded on first interaction.
        message =
            preview ? "PR\u00c9VIA VISUAL  /  INICIALIZA\u00c7\u00c3O DESABILITADA" : "INSTALA\u00c7\u00c3O LOCAL";
        if (!preview) try
            {
                installation = Core.VerifyLayout(Core.Root);
            }
            catch (Exception ex)
            {
                message = Core.Friendly(ex);
            }
        if (installation != null) try
            {
                profDir = Core.Safe(Core.Root, installation.profile);
                ver = Updater.InstalledVersion(Core.Root);
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
        // (2.1.4) Windows' Installed apps lists the game (installs made before had no entry); tests off screen leave it alone
        if (installation != null && Environment.GetEnvironmentVariable("MGSTT_OFFSCREEN") != "1" &&
            !Uninstaller.Registered(Core.Root))
            Uninstaller.Register(Core.Root, installation);
        for (int i = 0; i < 6; i++)
        {
            int j = i;
            nav[i] = Btn(names[i], 29, navPositions[i], 215, 43,
                         () =>
                         {
                             if (j == 1)
                                 SwitchSidebar(true);
                             else
                                 ChangeSection(j == 5 ? 7 : j);
                         });
            nav[i].NavIndex = i == 5 ? 9 : i;
        }
        // SAVES: GameCube saves from any region, converted on import to the installed edition
        scanSaves = Btn("PROCURAR NO DOLPHIN", 292, 192, 200, 42, ScanDolphin);
        Small(scanSaves, 7.6f);
        pickSaves = Btn("ESCOLHER ARQUIVO", 500, 192, 200, 42, PickSaveFiles);
        Small(pickSaves, 7.6f);
        for (int i = 0; i < 6; i++)
        {
            int j = i;
            saveRows[i] = Btn("", 292, 244 + i * 40, 408, 36, () => ToggleSave(j));
            Small(saveRows[i], 8f);
        }
        savesPrev = Btn("<", 618, 486, 38, 28,
                        () =>
                        {
                            if (savesPage > 0)
                            {
                                savesPage--;
                                PlaySound();
                                RefreshSection();
                            }
                        });
        savesNext = Btn(">", 662, 486, 38, 28,
                        () =>
                        {
                            if ((savesPage + 1) * 6 < found.Count)
                            {
                                savesPage++;
                                PlaySound();
                                RefreshSection();
                            }
                        });
        importSaves = Btn("IMPORTAR", 292, 524, 408, 46, ImportSelected);
        importSaves.Primary = true;
        AllowDrop = true;
        DragEnter += (s, e) =>
        {
            if (!askLang && !preview && installation != null && e.Data.GetDataPresent(DataFormats.FileDrop))
                e.Effect = DragDropEffects.Copy;
        };
        DragDrop += (s, e) =>
        {
            if (!(e.Data.GetData(DataFormats.FileDrop) is string[] f)) return;
            var disc = f.OrderByDescending(x => x.EndsWith(".cue", StringComparison.OrdinalIgnoreCase))
                           .FirstOrDefault(IsPlayStationImage);
            if (disc != null) ImportVoices(disc);
            else if (f.Any(IsFanDub)) InstallFanDub(f.First(IsFanDub));
            else LoadSaves(f, true);
        };
        exitNav = Btn("SAIR", 29, 450, 215, 40,
                      () =>
                      {
                          Close();
                      });
        exitNav.NavIndex = 5;
        backNav = Btn("VOLTAR", 29, 450, 215, 40, () => SwitchSidebar(false));
        backNav.NavIndex = 6;
        renderNav = Btn("GR\u00c1FICOS", 29, 241, 215, 43, () => ChangeSection(1));
        renderNav.NavIndex = 1;
        audioNav = Btn("SOM", 29, 289, 215, 43, () => ChangeSection(5));
        audioNav.NavIndex = 7;
        motionNav = Btn("ANIMA\u00c7\u00d5ES", 29, 337, 215, 43, () => ChangeSection(6));
        motionNav.NavIndex = 8;
        soundPref = Btn("SOM ATIVADO", 292, 305, 354, 48, ToggleSound);
        motionPref = Btn("ANIMA\u00c7\u00d5ES SUAVES", 292, 305, 354, 48, ToggleMotion);
        KeyPreview = true;
        KeyDown += (s, e) =>
        {
            if (e.KeyCode == Keys.Escape && preferences)
            {
                SwitchSidebar(false);
                e.Handled = true;
            }
        };

        dx = Btn("DIRECTX 12", 292, 438, 173, 48,
                 () =>
                 {
                     backend = 0;
                     RefreshSection();
                 });
        vk = Btn("VULKAN", 473, 438, 173, 48,
                 () =>
                 {
                     backend = 1;
                     RefreshSection();
                 });
        play = Btn("JOGAR", 1010, 509, 72, 72, StartGame);
        play.RoundPlay = true;
        play.ShapeCircle();
        hints.SetToolTip(play, "Jogar");
        open = Btn("ABRIR PASTA", 292, 503, 354, 38,
                   () =>
                   {
                       if (installation != null) Process.Start("explorer.exe", Core.Root);
                   });
        // a desktop shortcut that starts the game without this window (MGSTT.exe --play), and the uninstaller
        directBtn = Btn("ATALHO: JOGAR DIRETO", 292, 417, 354, 38,
                        () =>
                        {
                            if (installation == null) return;
                            try
                            {
                                Core.DirectShortcut(Core.Root);
                                message = "ATALHO CRIADO NA \u00c1REA DE TRABALHO";
                                UiSound.Play(UiSound.Kind.Choose);
                            }
                            catch (Exception ex)
                            {
                                message = Core.Friendly(ex);
                            }
                            Invalidate();
                        });
        reportBtn = Btn("RELATAR PROBLEMA", 292, 374, 354, 38, () => AskReport(ReportWizard.From.Launcher));
        fanDubBtn = Btn("INSTALAR FANDUB", 292, 331, 354, 38, FanDubMenu);
        voicesBtn = Btn("FALAS DO OTACON EM ESPANHOL", 292, 288, 354, 38, PickSpanishDisc);
        Small(voicesBtn, 8f);
        uninstallBtn = Btn("DESINSTALAR", 292, 460, 354, 38,
                           () =>
                           {
                               if (installation == null || running) return;
                               try
                               {
                                   Uninstaller.StartFromTemp(Core.Root);
                                   snapDone = true;
                                   Close();
                               }
                               catch (Exception ex)
                               {
                                   message = Core.Friendly(ex);
                                   Invalidate();
                               }
                           });
        updateBtn = Btn("ATUALIZAR", 292, 590, 354, 38, ApplyUpdate);
        updateBtn.Visible = false;
        updateBtn.Primary = true;
        close = Btn("X", 1065, 15, 35, 30,
                    () =>
                    {
                        Close();
                    });
        maxButton = Btn("\u25a1", 1022, 15, 35, 30, ToggleMax);
        min = Btn("-", 979, 15, 35, 30,
                  () =>
                  { WindowState = FormWindowState.Minimized; });
        for (int i = 0; i < 8; i++)
        {
            int j = i;
            languages[i] = Btn(languageNames[i], 292 + (i % 2) * 181, 205 + (i / 2) * 51, 173, 43,
                               () =>
                               {
                                   PickLocale(j);
                                   SaveLanguage(codes[j]);
                               });
        }
        for (int i = 0; i < 8; i++)
        {
            int j = i;
            firstLang[i] =
                Btn(Lang.Names[i], 338 + (i % 2) * 226, 242 + (i / 2) * 58, 218, 48, () => ChooseFirstLanguage(j));
            firstLang[i].Visible = false;
        }
        manualButton = Btn("MANUAL", 737, 534, 170, 35,
                           () =>
                           {
                               manual = !manual;
                               page = 0;
                               UpdatePage();
                               PlaySound();
                           });
        manualButton.BookStyle = true;
        previous = Btn("<", 908, 527, 48, 40,
                       () =>
                       {
                           if (page > 0) page--;
                           UpdatePage();
                           PlaySound();
                       });
        next = Btn(">", 968, 527, 48, 40,
                   () =>
                   {
                       if (page < (art == 0 ? 39 : 1)) page++;
                       UpdatePage();
                       PlaySound();
                   });
        soundButton = Btn("Som", 936, 14, 35, 30, ToggleSound);
        soundButton.AudioIcon = true;
        hints.SetToolTip(soundButton, "Ativar ou silenciar som do launcher");
        for (int i = 0; i < 10; i++)
        {
            int j = i;
            gfx[i] = Btn("", 292 + (i % 2) * 181, 180 + (i / 2) * 77, 173, 43, () => CycleGfx(j));
            hints.SetToolTip(gfx[i], "Clique para alternar a op\u00e7\u00e3o");
        }
        // Media is deferred until the native window has appeared.
        LoadGraphics();
        {
            // the language the game's own menu chose (GAME > Language writes settings.ini only) wins over the
            // launcher's saved one: PLAY writes the launcher's to settings.ini, and a Spanish chosen in the game went
            // back to the launcher's language at the next start
            string saved = Lang.Saved(profDir);
            string pick = Lang.Pick(gameLanguage, saved);
            if (pick != null)
            {
                locale = Math.Max(0, Array.IndexOf(codes, pick));
                if (pick != saved) Lang.SetIni(profDir, "ui_language", pick);
            }
            else
                askLang = true;
        }
        Lang.Code = codes[locale];  // the texts drawn with Lang.S (SAVES, notes, errors) follow the chosen language too
        try
        {
            foreach (var l in File.ReadAllLines(Path.Combine(profDir, "launcher.ini")))
            {
                if (l == "ui_sound=0") sound = false;
                if (l == "ui_motion=0") reduceMotion = true;
            }
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
        soundButton.Muted = !sound;
        UiSound.Muted = !sound;
        TacticalButton.HoverSound = () => UiSound.Play(UiSound.Kind.Hover);
        Shown += (s, e) => BeginInvoke(
            new Action(() =>
                       {
                           if (IsDisposed) return;
                           artReady = true;
                           cover = LoadArt(art + "-front");
                           snakeFrames = new[] { LoadArt("snake-0"), LoadArt("snake-1"), LoadArt("snake-2") };
                           StartUpdateCheck();
                           AskReportAfterCrash();
                           ShowReportNotice();
                           {
                               reel = SnakeReel.FromResources("snake-motion-", 24, Color.FromArgb(108, 7, 16, 19));
                               if (reel != null)
                               {
                                   reel.Resize(ReelRect().Size);
                                   reel.Still = reduceMotion;
                                   reel.Start();
                               }
                           }
                           Invalidate();
                       }));
        motion.Tick += (s, e) =>
        {
            if (WindowState == FormWindowState.Minimized || !Visible) return;
            ContentTick();
            foreach (var item in nav)
                if (item != null && item.Visible) item.AnimateNav();
            foreach (var item in new[] { exitNav, backNav, renderNav, audioNav, motionNav })
                if (item.Visible) item.AnimateNav();
            float row = SelectedRow(), ny = row - navY;
            bool redraw = false;
            if (Math.Abs(ny) > .15f)
            {
                navY += reduceMotion ? ny : ny * .24f;
                redraw = true;
            }
            else if (navY != row)
            {
                navY = row;
                redraw = true;
            }
            if (sidebarPhase != 0)
            {
                float progress =
                    reduceMotion
                        ? 1
                        : Math.Min(1, sidebarTransition.ElapsedMilliseconds / (sidebarPhase == 1 ? 155f : 270f));
                bool outgoing = sidebarPhase == 1;
                float reveal = outgoing ? 1 - progress : 1 - (1 - progress) * (1 - progress);
                sidebarOffset = (outgoing ? -12 : 12) * (1 - reveal);
                foreach (var item in SideItems())
                    if (item.Visible)
                    {
                        item.Left = (int)(ox + (29 + sidebarOffset) * k);
                        item.Reveal = reveal;
                        item.Invalidate();
                    }
                if (progress >= 1)
                {
                    if (outgoing)
                        ApplySidebar(sidebarTarget);
                    else
                    {
                        sidebarPhase = 0;
                        sidebarOffset = 0;
                    }
                }
                redraw = true;
            }
            if (play.Visible && WindowState != FormWindowState.Minimized && !reduceMotion &&
                pulseClock.ElapsedMilliseconds - lastPulse >= 32)
            {
                lastPulse = pulseClock.ElapsedMilliseconds;
                play.Pulse = (float)(pulseClock.Elapsed.TotalSeconds * 1.9);
                play.Invalidate();
            }

            float d = targetAngle - angle;
            if (Math.Abs(d) > .15f)
            {
                angle += reduceMotion ? d : d * .20f;
                redraw = true;
            }
            if (reel != null)
            {
                reel.Paused = WindowState == FormWindowState.Minimized;
                reel.Slow = Form.ActiveForm != this;
                reel.Still = reduceMotion;
                int v = reel.Version;
                if (v != reelSeen)
                {
                    reelSeen = v;
                    sceneTime = (float)(pulseClock.Elapsed.TotalSeconds * .65);
                    redraw = true;
                }
            }
            else if (!reduceMotion && WindowState != FormWindowState.Minimized &&
                     pulseClock.ElapsedMilliseconds - lastScene >= 83)
            {
                lastScene = pulseClock.ElapsedMilliseconds;
                sceneTime = (float)(pulseClock.Elapsed.TotalSeconds * .65);
                redraw = true;
            }
            if (redraw || (!reduceMotion && transition.ElapsedMilliseconds < 330)) Invalidate();
        };
        motion.Start();
        MouseDown += (s, e) =>
        {
            if (e.Button == MouseButtons.Left && !askLang && StatusRect().Contains(e.Location))
            {
                ForceUpdateCheck();
                return;
            }
            if (e.Button == MouseButtons.Left && !askLang && !manual && e.X - ox > 716 * k && e.X - ox < 1094 * k &&
                e.Y - oy > 78 * k && e.Y - oy < 510 * k)
            {
                turning = true;
                lastX = e.X;
                Capture = true;
            }
        };
        MouseMove += (s, e) =>
        {
            if (Capture && turning && e.Button == MouseButtons.Left)
            {
                targetAngle += (e.X - lastX) / k * .75f;
                lastX = e.X;
                Invalidate();
            }
        };
        MouseUp += (s, e) =>
        {
            turning = false;
            Capture = false;
        };
        MouseMove += (s, e) =>
        {
            if (!Capture)
                Cursor = !askLang && CanCheck() && StatusRect().Contains(e.Location) ? Cursors.Hand : Cursors.Default;
        };
        PickLocale(locale);
    }
    static Image LoadArt(string n)
    {
        using (var stream = LauncherArt.Open(n))
        {
            if (stream == null) return null;
            using (var im = Image.FromStream(stream)) return new Bitmap(im);
        }
    }
    TacticalButton Btn(string text, int x, int y, int w, int h, Action action)
    {
        var b = new TacticalButton {
            Text = text, Location = new Point((int)(x * k), (int)(y * k)), Size = new Size((int)(w * k), (int)(h * k)),
            Font = new Font("Segoe UI Semibold", Math.Max(8, 10 * k), FontStyle.Regular, GraphicsUnit.Point),
            AccessibleName = text
        };
        b.Click += (s, e) => action();
        Controls.Add(b);
        logical[b] = new Rectangle(x, y, w, h);
        return b;
    }
    void RefreshSection()
    {
        for (int i = 0; i < 6; i++)
        {
            nav[i].Text = translatedNav[locale][i];
            nav[i].AccessibleName = nav[i].Text;
            nav[i].Visible = preferences ? (i == 3 || i == 4) : (i == 0 || i == 1 || i == 2 || i == 5);
            nav[i].Selected = i == 5 ? section == 7 : i == section;
            nav[i].Invalidate();
        }
        RefreshSaves();
        RefreshVoices();
        RefreshFanDub();
        exitNav.Text = Lang.S("SAIR");
        backNav.Text = Lang.S("VOLTAR");
        renderNav.Text = Lang.S("GR\u00c1FICOS");
        audioNav.Text = Lang.S("SOM");
        motionNav.Text = Lang.S("ANIMA\u00c7\u00d5ES");
        open.Text = Lang.S("ABRIR PASTA");
        directBtn.Text = Lang.S("ATALHO: JOGAR DIRETO");
        uninstallBtn.Text = Lang.S("DESINSTALAR");
        reportBtn.Text = Lang.S("RELATAR PROBLEMA");
        foreach (var b in new[] { exitNav, backNav, renderNav, audioNav, motionNav, open, directBtn, uninstallBtn,
                                  reportBtn })
            b.AccessibleName = b.Text;
        hints.SetToolTip(
            directBtn,
            Lang.S("Cria na Área de Trabalho um atalho que abre o jogo sem o launcher, com as escolhas daqui."));
        hints.SetToolTip(
            reportBtn,
            Lang.S("Junta os logs e, se quiser, um save state, e abre o formulário do GitHub já preenchido."));
        hints.SetToolTip(uninstallBtn, Lang.S("Remove o jogo deste computador (os saves podem ser guardados)."));
        hints.SetToolTip(play, Lang.S("Jogar"));
        hints.SetToolTip(soundButton, Lang.S("Ativar ou silenciar som do launcher"));
        exitNav.Visible = !preferences;
        backNav.Visible = renderNav.Visible = audioNav.Visible = motionNav.Visible = preferences;
        nav[0].TabIndex = 0;
        nav[2].TabIndex = 1;
        nav[5].TabIndex = 2;
        nav[4].TabIndex = 2;
        nav[1].TabIndex = 3;
        exitNav.TabIndex = 4;
        nav[3].TabIndex = 0;
        renderNav.TabIndex = 1;
        audioNav.TabIndex = 2;
        motionNav.TabIndex = 3;
        backNav.TabIndex = 4;
        dx.TabIndex = 10;
        vk.TabIndex = 11;
        play.TabIndex = 12;
        manualButton.TabIndex = 13;
        for (int i = 0; i < 8; i++) languages[i].TabIndex = 10 + i;
        renderNav.Selected = section == 1;
        audioNav.Selected = section == 5;
        motionNav.Selected = section == 6;
        soundPref.Visible = preferences && section == 5;
        motionPref.Visible = preferences && section == 6;
        soundPref.Text = Lang.S(sound ? "SOM ATIVADO" : "SOM DESATIVADO");
        motionPref.Text = Lang.S(reduceMotion ? "MOVIMENTO REDUZIDO" : "ANIMA\u00c7\u00d5ES SUAVES");
        soundPref.Selected = sound;
        motionPref.Selected = !reduceMotion;
        soundPref.Invalidate();
        motionPref.Invalidate();
        for (int i = 0; i < 8; i++)
        {
            languages[i].Visible = section == 3;
            languages[i].Selected = i == locale;
            languages[i].Invalidate();
        }
        manualButton.Text = Lang.S(manual ? "CAPA" : "MANUAL");
        previous.Visible = next.Visible = manual;
        previous.Enabled = page > 0;
        next.Enabled = page < (art == 0 ? 39 : 1);
        for (int i = 0; i < 10; i++)
        {
            gfx[i].Visible = preferences && section == 1;
            gfx[i].Text = Lang.S(gfxOptions[i][values[i]]) + "  >";
            gfx[i].Invalidate();
        }
        bool inGraphics = preferences && section == 1;
        dx.Visible = vk.Visible = section == 0 || inGraphics;
        logical[dx] = inGraphics ? new Rectangle(475, 116, 79, 30) : new Rectangle(292, 438, 173, 48);
        logical[vk] = inGraphics ? new Rectangle(560, 116, 86, 30) : new Rectangle(473, 438, 173, 48);
        dx.Text = inGraphics ? "DX12" : "DIRECTX 12";
        vk.Text = "VULKAN";
        foreach (var item in new[] { dx, vk })
        {
            var r = logical[item];
            item.SetBounds((int)(ox + r.X * k), (int)(oy + r.Y * k), (int)(r.Width * k), (int)(r.Height * k));
        }
        dx.Selected = backend == 0;
        vk.Selected = backend == 1;
        dx.Invalidate();
        vk.Invalidate();
        play.Visible = !preferences && section == 0 && !manual;
        play.Enabled = !preview && installation != null && !running && !importingVoices;
        open.Visible = section == 2;
        open.Enabled = installation != null;
        directBtn.Visible = uninstallBtn.Visible = reportBtn.Visible = section == 2;
        directBtn.Enabled = reportBtn.Enabled = installation != null && !preview;
        uninstallBtn.Enabled = installation != null && !preview && !running && !importingVoices && !updating;
        bool program = pendingUpdate != null && !syncing;
        updateBtn.Visible = (program || pendingContent != null || syncing) && !preferences && section == 0 && !manual;
        updateBtn.Enabled = program ? !updating && !running && !importingVoices : !checking && !importingVoices;
        if (program)
            updateBtn.Text =
                updating ? Lang.S("ATUALIZANDO\u2026") : Lang.F("ATUALIZAR PARA {0}", pendingUpdate.version);
        else if (updateBtn.Visible)
            updateBtn.Text = ContentButton();
        // the first-start picker: only its buttons and the window's own
        foreach (var b in firstLang) b.Visible = askLang;
        if (!askLang)
        {
            soundButton.Visible = true;
            manualButton.Visible = true;
        }
        if (askLang)
            foreach (Control c in Controls)
                if (Array.IndexOf(firstLang, c) < 0 && c != close && c != min && c != maxButton) c.Visible = false;
        Invalidate();
    }
    // the problem report (GameReport.cs): asked for in FILES, and offered once after a session that did not close
    // normally (not while the first-start language picker is up)
    // the player's reduced motion (launcher.ini), for the windows that open without the launcher
    public static bool StillIn(string profileDir)
    {
        try
        {
            string p = Path.Combine(profileDir, "launcher.ini");
            return File.Exists(p) && File.ReadAllLines(p).Contains("ui_motion=0");
        }
        catch (IOException ignored)
        {
            Err.Ignore(ignored);
            return false;
        }
    }
    void AskReport(ReportWizard.From how)
    {
        if (preview || installation == null) return;
        using (var f = new ReportWizard(Core.Root, installation, how, reduceMotion, k))
        {
            f.ShowDialog(this);
            if (f.Made == null) return;
            message = "RELAT\u00d3RIO CRIADO";
            UiSound.Play(UiSound.Kind.Choose);
            Invalidate();
        }
    }
    // once per installation, and never over the language picker or a running game (tests: MGSTT_REPORT_NOTICE=1 shows it)
    ReportNotice notice;
    void ShowReportNotice()
    {
        bool asked = Environment.GetEnvironmentVariable("MGSTT_REPORT_NOTICE") == "1";
        if (preview || installation == null || askLang || running || notice != null || offscreen && !asked) return;
        try
        {
            string p = Path.Combine(profDir, "launcher.ini");
            if (!asked && File.Exists(p) && File.ReadAllLines(p).Contains("report_notice=1")) return;
        }
        catch (IOException ignored)
        {
            Err.Ignore(ignored);
            return;
        }
        Lang.SetIni(profDir, "report_notice", "1");
        notice = new ReportNotice(new Rectangle((int)(ox + 716 * k), (int)(oy + 62 * k), (int)(ReportNotice.W * k),
                                                (int)(ReportNotice.H * k)),
                                  k, reduceMotion, () => BeginInvoke(new Action(() => AskReport(ReportWizard.From.Tour))));
        notice.Disposed += (s, e) => notice = null;
        Controls.Add(notice);
        notice.BringToFront();
    }
    void AskReportAfterCrash()
    {
        if (preview || installation == null || askLang || running || offscreen) return;
        if (GameReport.AskAboutLast(Core.Root, installation)) AskReport(ReportWizard.From.Crash);
    }
    void StartGame()
    {
        if (preview || installation == null || running || importingVoices) return;
        running = true;
        if (checking) contentStop.Cancel();  // (the disk is the game's now; asked again at the next start)
        RefreshSection();
        try
        {
            // the window size is the launcher's own (kept in launcher.ini, sent each start); the graphics keys go once:
            // after a start they are the game's again (before, every PLAY wrote them back over what was changed in the game)
            string win = values[5] > 0 && values[5] < 5 ? gfxOptions[5][values[5]] : "";
            Lang.SetIni(profDir, "launcher_window",
                        values[5].ToString());  // (the other keys stay: ui_language, ui_sound, ui_motion)
            UiSound.Play(UiSound.Kind.Launch);
            var process = Core.Launch(installation, backend == 0 ? "1" : "2", gfxChanged ? GraphicsArgs() : "", win,
                                      codes[locale]);
            gfxChanged = false;
            Array.Clear(dirty, 0, dirty.Length);
            process.Exited += (s, e) =>
            {
                try
                {
                    if (!IsDisposed && IsHandleCreated)
                        BeginInvoke(new Action(() =>
                                               {
                                                   running = false;
                                                   message = "JOGO ENCERRADO";
                                                   LoadGraphics();
                                                   RefreshSection();
                                                   AskReportAfterCrash();
                                               }));
                }
                catch (InvalidOperationException ignored)
                {
                    Err.Ignore(ignored);
                }
                process.Dispose();
            };
            process.EnableRaisingEvents = true;
            message = "OPERA\u00c7\u00c3O INICIADA";
            Invalidate();
        }
        catch (Exception ex)
        {
            running = false;
            message = Core.Friendly(ex);
            RefreshSection();
        }
    }
    void TW(Graphics g, string t, float x, float y, float w, float h, float size, Color c)
    {
        if (string.IsNullOrEmpty(t)) return;
        using (var f = new Font("Segoe UI", size, FontStyle.Regular, GraphicsUnit.Pixel)) using (
            var br = new SolidBrush(c)) g.DrawString(t, f, br, new RectangleF(x, y, w, h));
    }
    void T(Graphics g, string t, float x, float y, float size, Color c, FontStyle style = FontStyle.Regular,
           string face = "Segoe UI")
    {
        using (var f = new Font(face, size, style, GraphicsUnit.Pixel)) using (var br = new SolidBrush(c))
            g.DrawString(t, f, br, x, y, StringFormat.GenericTypographic);
    }
    void Line(Graphics g, float x, float y, float xx, float yy, Color c)
    { using (var p = new Pen(c, 1)) g.DrawLine(p, x, y, xx, yy); }
    void Fill(Graphics g, RectangleF r, Color c) { using (var b = new SolidBrush(c)) g.FillRectangle(b, r); }
    void Panel(Graphics g, Rectangle r, Color c)
    {
        Fill(g, r, c);
        using (var p = new Pen(Color.FromArgb(58, 76, 77))) g.DrawRectangle(p, r);
    }
    protected override void OnPaint(PaintEventArgs e)
    {
        if (IsDisposed || Disposing || snapDone) return;
        try
        {
            PaintAll(e);
        }
        catch (ArgumentException ignored)
        {
            Err.Ignore(ignored);
        }
        catch (ObjectDisposedException ignored)
        {
            Err.Ignore(ignored);
        }
        catch (InvalidOperationException ignored)
        {
            Err.Ignore(ignored);
        }
    }
    void PaintAll(PaintEventArgs e)
    {
        base.OnPaint(e);
        var g = e.Graphics;
        // every layer is kept at the window's own pixel size, so a picture is three plain copies (no scaling on
        // the window's thread): the backdrop gradient, the reel's frame (opaque) and the overlay (rebuilt only when it changes)
        EnsureBase();
        g.CompositingMode = CompositingMode.SourceCopy;
        g.InterpolationMode = InterpolationMode.NearestNeighbor;
        g.PixelOffsetMode = PixelOffsetMode.Half;
        g.DrawImageUnscaled(baseCache, 0, 0);
        var rr = ReelRect();
        if (reel != null)
        {
            if (reel.Size != rr.Size) reel.Resize(rr.Size);
            reel.Draw(g, rr.Location);
        }
        g.CompositingMode = CompositingMode.SourceOver;
        if (reel == null)
        {
            var st = g.Save();
            g.PixelOffsetMode = PixelOffsetMode.Default;
            g.InterpolationMode = InterpolationMode.Bilinear;
            g.TranslateTransform(ox, oy);
            g.ScaleTransform(k, k);
            DrawSnakeBackdrop(g);
            g.Restore(st);
        }
        int fade = (!reduceMotion && transition.ElapsedMilliseconds < 280)
                       ? (int)(135 * Math.Pow(1 - transition.ElapsedMilliseconds / 280.0, 2))
                       : 0;
        var cs = ClientSize;
        string key = String.Join("|", new[] { saveStamp.ToString(), section.ToString(), preferences.ToString(),
                                              locale.ToString(), art.ToString(), manual.ToString(), page.ToString(),
                                              artReady.ToString(),
                                              angle.ToString("F2", System.Globalization.CultureInfo.InvariantCulture),
                                              navY.ToString("F2", System.Globalization.CultureInfo.InvariantCulture),
                                              message, fade.ToString(), reduceMotion.ToString(), askLang.ToString(),
                                              ver, cs.Width.ToString(), cs.Height.ToString() });
        if (overlayCache == null || overlayKey != key)
        {
            if (overlayCache == null || overlayCache.Width != cs.Width || overlayCache.Height != cs.Height)
            {
                if (overlayCache != null) overlayCache.Dispose();
                overlayCache = new Bitmap(Math.Max(1, cs.Width), Math.Max(1, cs.Height),
                                          System.Drawing.Imaging.PixelFormat.Format32bppPArgb);
            }
            using (var layer = Graphics.FromImage(overlayCache))
            {
                layer.Clear(Color.Transparent);
                layer.SmoothingMode = SmoothingMode.AntiAlias;
                layer.InterpolationMode = InterpolationMode.HighQualityBicubic;
                layer.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
                layer.TranslateTransform(ox, oy);
                layer.ScaleTransform(k, k);
                DrawOverlay(layer, fade);
            }
            overlayKey = key;
        }
        g.DrawImageUnscaled(overlayCache, 0, 0);
        g.PixelOffsetMode = PixelOffsetMode.Default;
        g.TranslateTransform(ox, oy);
        g.ScaleTransform(k, k);
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
        Radio(g, 781, 8);
        if (askLang)
            DrawLangTitle(g);
        else
            DrawStatus(g);
    }
    // tests: MGSTT_OFFSCREEN=1 opens the window off the screen without taking the focus (never over a game the
    // user plays); MGSTT_SNAPSHOT=<file prefix> saves two pictures 0.7 s apart after 4 s and closes
    static readonly bool offscreen = Environment.GetEnvironmentVariable("MGSTT_OFFSCREEN") == "1";
    protected override bool ShowWithoutActivation
    {
        get {
            return offscreen || base.ShowWithoutActivation;
        }
    }
    // tests: MGSTT_SAVES_TEST=<file;file> opens SAVES with them (MGSTT_SAVES_NOW=1: imports at once, as a drop does)
    protected override void OnShown(EventArgs e)
    {
        base.OnShown(e);
        if (offscreen)
        {
            Location = new Point(-6000, -6000);
            ShowInTaskbar = false;
        }
        string savesTest = Environment.GetEnvironmentVariable("MGSTT_SAVES_TEST");
        if (savesTest == "aba")
            BeginInvoke(new Action(() => ChangeSection(7)));  // (the tab alone, empty)
        else if (!String.IsNullOrEmpty(savesTest))
            BeginInvoke(new Action(
                () => LoadSaves(savesTest.Split(';'), Environment.GetEnvironmentVariable("MGSTT_SAVES_NOW") == "1")));
        // tests: MGSTT_SECTION=<n> opens that section (2 = FILES: open folder, play directly, uninstall)
        int sec;
        if (int.TryParse(Environment.GetEnvironmentVariable("MGSTT_SECTION"), out sec))
            BeginInvoke(new Action(() => ChangeSection(sec)));
        // tests: MGSTT_VOICES_TEST=<image> imports the Spanish lines of that disc, as a drop does
        string voicesTest = Environment.GetEnvironmentVariable("MGSTT_VOICES_TEST");
        if (!String.IsNullOrEmpty(voicesTest)) BeginInvoke(new Action(() => ImportVoices(voicesTest)));
        // tests: MGSTT_FANDUB_TEST=<package> installs it, as a drop does
        string fanDubTest = Environment.GetEnvironmentVariable("MGSTT_FANDUB_TEST");
        if (!String.IsNullOrEmpty(fanDubTest)) BeginInvoke(new Action(() => InstallFanDub(fanDubTest)));
        string snap = Environment.GetEnvironmentVariable("MGSTT_SNAPSHOT");
        if (String.IsNullOrEmpty(snap)) return;
        int n = 0;
        var t = new System.Windows.Forms.Timer { Interval = 4000 };
        t.Tick += (s, a) =>
        {
            t.Interval = 700;
            try
            {
                using (var bm = new Bitmap(Width, Height))
                {
                    DrawToBitmap(bm, new Rectangle(0, 0, Width, Height));
                    bm.Save(snap + "-" + n + ".png");
                }
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
            if (++n >= 2)
            {
                t.Stop();
                Close();
            }
        };
        t.Start();
    }
    // closing turns the window to dust (SnapClose.cs, our own: no Windows mod needed); MGSTT_SNAP=0: plain close
    bool snapDone = false, snapping = false;
    protected override void OnFormClosing(FormClosingEventArgs e)
    {
        if (ContentUpdater.Swapping && e.CloseReason == CloseReason.UserClosing)
        {
            e.Cancel = true;  // (a few seconds: the files are changing places)
            return;
        }
        if (!snapDone &&
            (e.CloseReason == CloseReason.UserClosing ||
             Environment.GetEnvironmentVariable("MGSTT_SNAP_FRAMES") != null) &&
            SnapClose.Enabled)
        {
            if (snapping)
            {
                snapDone = true;
                base.OnFormClosing(e);
                return;
            }  // (a second X while the dust plays: close now)
            e.Cancel = true;
            snapping = true;
            try
            {
                motion.Stop();
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
            if (reel != null) reel.Paused = true;
            // the dust runs after this close request has returned (never inside it: a Close from inside the closing
            // was ignored and the window never closed); then the real close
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
                                                             })));
            return;
        }
        base.OnFormClosing(e);
    }
    protected override void OnFormClosed(FormClosedEventArgs e)
    {
        contentStop.Cancel();
        if (reel != null) reel.Dispose();
        base.OnFormClosed(e);
    }
    protected override void Dispose(bool disposing)
    {
        if (disposing)
        {
            motion.Stop();
            motion.Dispose();
            hints.Dispose();
            if (overlayCache != null) overlayCache.Dispose();
            foreach (var im in new[] { cover, back, spine, manualFront, manualBack, manualPage })
                if (im != null) im.Dispose();
            if (clickSound != null) clickSound.Dispose();
            if (backSound != null) backSound.Dispose();
            if (snakeFrames != null)
                foreach (var im in snakeFrames)
                    if (im != null) im.Dispose();
        }
        base.Dispose(disposing);
    }
}
