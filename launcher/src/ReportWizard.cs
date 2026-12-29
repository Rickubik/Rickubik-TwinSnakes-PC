// MGSTT 2.1 - the problem report's window: which session, which save state (optional), what happened, and the .zip with
// the form to drag it into. Drawn by hand like the launcher, with its own animations (none with the launcher's
// reduced motion). From HOW IT WORKS, or from the launcher's notice, three animated pages show the steps.
// ReportWizard.Paint.cs draws it.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using System.Windows.Forms;

sealed partial class ReportWizard : Form
{
    public enum From
    {
        Launcher,
        Crash,
        Game,
        Tour
    }

    const int W = 880, H = 600, Side = 236, X0 = 264, CW = 588;  // the window, the left column, the contents
    static bool Test => Environment.GetEnvironmentVariable("MGSTT_OFFSCREEN") == "1";

    readonly string root, profile;
    readonly Installed inst;
    readonly From origin;
    readonly bool still;
    readonly float k = 1;
    readonly Brushwork b = new Brushwork();
    readonly Timer clock = new Timer { Interval = 15 };
    readonly System.Diagnostics.Stopwatch life = System.Diagnostics.Stopwatch.StartNew();
    readonly TextBox story = new TextBox();
    float T => (float)life.Elapsed.TotalSeconds;

    ReportData data;
    string stamp = "";
    float stampAt;
    bool stampBusy, stateTouched;

    enum Step
    {
        Session,
        State,
        Story,
        Send
    }
    Step step = Step.Session;
    bool tour;
    int page;  // the tour's
    float stepAt, way = 1;  // when this step (or page) came in, and from which side
    float railY;  // the left column's light, following the step
    readonly Roll sessions = new Roll(), states = new Roll();
    bool cards, making;
    int
        where = -1, often = -1;
    float madeAt, shownProgress;
    double progress;
    string failed = "";
    public GameReport.Result Made;

    // a list with its own scrolling and selection, both moving smoothly
    sealed class Roll
    {
        public int Sel, Count;
        public float At, Scroll, Target;  // At: where the selection's frame is (in rows)
        public RectangleF Area;
        public float RowH = 64;
        public float Limit => Math.Max(0, Count *RowH - Area.Height);
        public void Show()
        {
            float y = Sel * RowH;
            if (y < Target) Target = y;
            if (y + RowH > Target + Area.Height) Target = y + RowH - Area.Height;
            Target = Math.Max(0, Math.Min(Limit, Target));
        }
        public bool Run(bool jump)
        {
            float a = Sel - At, s = Target - Scroll;
            if (Math.Abs(a) < .002f && Math.Abs(s) < .2f)
            {
                At = Sel;
                Scroll = Target;
                return false;
            }
            At += jump ? a : a * .26f;
            Scroll += jump ? s : s * .24f;
            return true;
        }
    }

    // what the mouse can press: made again at each painting
    sealed class Zone
    {
        public RectangleF R;
        public string Id;
        public Action Do;
    }
    readonly List<Zone> zones = new List<Zone>();
    readonly Dictionary<string, float> warm = new Dictionary<string, float>();  // how lit by the mouse each one is
    string over = "", down = "";
    Point grab;
    bool dragging;

    // the report form's own options (the first texts are the launcher's)
    static readonly string[][] Wheres = {
        new[] { "Fechou ou travou", "Crash or freeze / Fechou ou travou" },
        new[] { "Imagem", "Graphics / Gráficos" },
        new[] { "Som", "Audio / Áudio" },
        new[] { "Durante o jogo", "Gameplay" },
        new[] { "Cenas", "Cutscenes / Cenas" },
        new[] { "Codec", "Codec" },
        new[] { "Controle", "Controller / Controle" },
        new[] { "Lentidão", "Performance / Desempenho" },
        new[] { "Menus e saves", "Title, menus and save screen / Título, menus e tela de save" },
        new[] { "Tradução", "Translation / Tradução" },
    };
    static readonly string[][] Oftens = {
        new[] { "Sempre", "Every time / Sempre" },
        new[] { "Às vezes", "Sometimes / Às vezes" },
        new[] { "Uma vez", "Once / Uma vez" },
    };

    public ReportWizard(string root, Installed inst, From origin, bool still, float scale = 0)
    {
        this.root = root;
        this.inst = inst;
        this.origin = origin;
        this.still = still;
        profile = Core.Safe(root, inst.profile);
        tour = origin == From.Tour;
        Text = "MGSTT 2.1 | " + Lang.S("Relatar um problema");
        FormBorderStyle = FormBorderStyle.None;
        AutoScaleMode = AutoScaleMode.None;
        StartPosition = FormStartPosition.Manual;
        DoubleBuffered = true;
        KeyPreview = true;
        BackColor = Brushwork.Back;
        var wa = System.Windows.Forms.Screen.FromPoint(Cursor.Position).WorkingArea;
        if (scale <= 0) using (var g = CreateGraphics()) scale = g.DpiX / 96f;
        k = Math.Max(.6f, Math.Min(scale, Math.Min((wa.Width - 40f) / W, (wa.Height - 40f) / H)));
        ClientSize = new Size((int)(W * k), (int)(H * k));
        Location = Test ? new Point(-6000, -6000)
                        : new Point(wa.Left + (wa.Width - Width) / 2, wa.Top + (wa.Height - Height) / 2);
        ShowInTaskbar = !Test && origin == From.Game;
        try
        {
            Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
        story.Multiline = true;
        story.BorderStyle = BorderStyle.None;
        story.BackColor = Color.FromArgb(14, 24, 29);
        story.ForeColor = Brushwork.White;
        story.MaxLength = 500;
        story.Font = new Font("Segoe UI", 14 * k, FontStyle.Regular, GraphicsUnit.Pixel);
        story.SetBounds((int)((X0 + 12) * k), (int)(292 * k), (int)((CW - 32) * k), (int)(96 * k));
        story.Visible = false;
        story.AccessibleName = Lang.S("O que aconteceu?");
        Controls.Add(story);
        states.RowH = 60;
        if (origin == From.Game) step = Step.State;
        railY = RailY();
        if (!still && !Test) Opacity = 0;
        clock.Tick += (s, e) => Tick();
        clock.Start();
    }

    protected override bool ShowWithoutActivation => Test || base.ShowWithoutActivation;

    protected override void OnShown(EventArgs e)
    {
        base.OnShown(e);
        Reload();
    }

    protected override void Dispose(bool disposing)
    {
        if (disposing)
        {
            clock.Dispose();
            b.Dispose();
            story.Font.Dispose();
        }
        base.Dispose(disposing);
    }

    // ---- the data ------------------------------------------------------------------------------------------------

    void Post(Action a)
    {
        try
        {
            if (!IsDisposed && IsHandleCreated) BeginInvoke(a);
        }
        catch (InvalidOperationException ignored)
        {
            Err.Ignore(ignored);
        }
    }

    void Reload()
    {
        bool open = GameReport.GameRunning(root, inst);
        Task.Run(() =>
                 {
                     string s = ReportData.StatesStamp(profile);
                     return new Tuple<string, ReportData>(s, ReportData.Load(profile, open));
                 })
            .ContinueWith(t =>
                          {
                              if (t.IsFaulted) Err.Ignore(t.Exception.GetBaseException());
                              var r = t.IsFaulted ? new Tuple<string, ReportData>("", new ReportData()) : t.Result;
                              Post(() => Take(r.Item1, r.Item2));
                          });
    }

    void Take(string s, ReportData d)
    {
        bool first = data == null;
        var was = StatePicked;
        data = d;
        stamp = s;
        if (first) stepAt = T;
        // the moment the player has just marked in the game comes chosen; nothing else does
        int i = was != null ? d.States.FindIndex(x => x.Path == was.Path && x.Saved == was.Saved) : -1;
        if (i < 0 && !stateTouched && origin == From.Game)
            i = d.States.FindIndex(x => x.IsReport && x.Saved > DateTime.Now.AddMinutes(-3));
        states.Sel = i + 1;
        states.Count = d.States.Count + 1;
        sessions.Count = d.Sessions.Count;
        sessions.Sel = Math.Max(0, Math.Min(sessions.Sel, d.Sessions.Count - 1));
        Invalidate();
    }

    PlaySession SessionPicked =>
        data != null && sessions.Sel < data.Sessions.Count ? data.Sessions[sessions.Sel] : null;
    StateFile StatePicked =>
        data != null && states.Sel > 0 && states.Sel <= data.States.Count? data.States[states.Sel - 1] : null;

    // the game may be writing the state right now: the list follows the folder
    void Watch()
    {
        if (data == null || stampBusy || making || Made != null || T - stampAt < .7f) return;
        stampAt = T;
        stampBusy = true;
        var sess = data.Sessions;
        string was = stamp;
        Task.Run(() =>
                 {
                     string s = ReportData.StatesStamp(profile);
                     return s == was ? null
                                     : new Tuple<string, List<StateFile>>(s, ReportData.LoadStates(profile, sess));
                 })
            .ContinueWith(t => Post(() =>
                                    {
                                        stampBusy = false;
                                        if (t.IsFaulted)
                                            Err.Ignore(t.Exception.GetBaseException());
                                        else if (t.Result != null)
                                            Take(t.Result.Item1,
                                                 new ReportData { Sessions = sess, States = t.Result.Item2 });
                                    }));
    }

    // ---- moving between the steps --------------------------------------------------------------------------------

    void Go(Step to)
    {
        if (making) return;
        way = to >= step ? 1 : -1;
        step = to;
        stepAt = T;
        UiSound.Play(way > 0 ? UiSound.Kind.Choose : UiSound.Kind.Back);
        story.Visible = step == Step.Story;
        if (story.Visible && !Test)
            story.Focus();
        else
            ActiveControl = null;
        if (step == Step.Send && Made == null) Make();
        Invalidate();
    }
    void Next()
    {
        if (tour)
        {
            if (page < 2)
                Page(page + 1);
            else
                EndTour();
        }
        else if (data == null || making)
            return;
        else if (step != Step.Send)
            Go(step + 1);
        else if (Made != null)
            SendIt();
    }
    void Back()
    {
        if (tour)
        {
            if (page > 0) Page(page - 1);
        }
        else if (!making && step > Step.Session)
        {
            Made = null;
            failed = "";
            Go(step - 1);
        }
    }
    void Page(int to)
    {
        way = to >= page ? 1 : -1;
        page = to;
        stepAt = T;
        UiSound.Play(UiSound.Kind.Choose);
        Invalidate();
    }
    void StartTour()
    {
        if (making) return;
        story.Visible = false;
        tour = true;
        Page(0);
    }
    void EndTour()
    {
        tour = false;
        Go(step);
    }

    void Make()
    {
        making = true;
        failed = "";
        progress = 0;
        shownProgress = 0;
        madeAt = T;
        var pick =
            new GameReport.Choice { Session = SessionPicked, State = StatePicked, Cards = cards, Text = story.Text,
                                    Where =
                                        where<0 ? "" : Wheres[
                                                      where][1], Often = often<0 ? "" : Oftens[often][1] };
        Task.Run(() => GameReport.Build(root, inst, pick, p => progress = p))
            .ContinueWith(t => Post(() =>
                                    {
                                        if (t.IsFaulted)
                                        {
                                            making = false;
                                            failed = Core.Friendly(t.Exception.GetBaseException());
                                            UiSound.Play(UiSound.Kind.Alert);
                                        }
                                        else
                                            Made = t.Result;  // (making ends when the picture has caught up: Tick)
                                        Invalidate();
                                    }));
    }

    // the form, and a moment later the folder over it, so that the file can be dragged from one to the other
    void SendIt()
    {
        if (Test) return;
        try
        {
            GameReport.OpenForm(Made);
            UiSound.Play(UiSound.Kind.Launch);
            Task.Delay(1200).ContinueWith(t => Post(ShowFiles));
        }
        catch (Exception e)
        {
            failed = Core.Friendly(e);
        }
    }
    void ShowFiles()
    {
        if (Test || Made == null) return;
        try
        {
            GameReport.ShowFiles(Made);
        }
        catch (Exception e)
        {
            failed = Core.Friendly(e);
        }
    }
    void Quit()
    {
        if (making) return;
        UiSound.Play(UiSound.Kind.Back);
        Close();
    }

    // ---- every picture's movement --------------------------------------------------------------------------------

    float RailY() => 140 + (int)step * 54;

    void Tick()
    {
        if (Opacity < 1) Opacity = Math.Min(1, Opacity + .12);
        Watch();
        bool move = sessions.Run(still) | states.Run(still);
        float ry = RailY() - railY;
        if (Math.Abs(ry) > .1f)
        {
            railY += still ? ry : ry * .2f;
            move = true;
        }
        foreach (var z in zones)
        {
            warm.TryGetValue(z.Id, out float w);
            float to = z.Id == over ? 1 : 0;
            if (Math.Abs(to - w) < .01f) continue;
            warm[z.Id] = still ? to : w + (to - w) * .22f;
            move = true;
        }
        if (step == Step.Send && making)
        {
            // the real work takes a blink: the picture of it is seen whole
            float min = still ? .2f : 2.1f, real = Made != null ? 1 : (float)progress * .9f;
            shownProgress = Math.Min(real, (T - madeAt) / min);
            move = true;
            if (Made != null && T - madeAt >= min)
            {
                making = false;
                stepAt = T;
                UiSound.Play(UiSound.Kind.Choose);
            }
        }
        if (!still || move || data == null) Invalidate();
    }

    void Choose(Roll l, int i)
    {
        if (l.Sel != i) UiSound.Play(UiSound.Kind.Hover);
        if (l == states) stateTouched = true;
        l.Sel = Math.Max(0, Math.Min(l.Count - 1, i));
        l.Show();
        Invalidate();
    }

    // ---- mouse and keyboard --------------------------------------------------------------------------------------

    Zone At(Point p)
    {
        var q = new PointF(p.X / k, p.Y / k);
        return zones.LastOrDefault(z => z.R.Contains(q));
    }
    protected override void OnMouseMove(MouseEventArgs e)
    {
        base.OnMouseMove(e);
        if (dragging)
        {
            Location = new Point(Left + e.X - grab.X, Top + e.Y - grab.Y);
            return;
        }
        var z = At(e.Location);
        string id = z == null ? "" : z.Id;
        if (id == over) return;
        over = id;
        Cursor = z == null ? Cursors.Default : Cursors.Hand;
        Invalidate();
    }
    protected override void OnMouseLeave(EventArgs e)
    {
        base.OnMouseLeave(e);
        over = "";
        Invalidate();
    }
    protected override void OnMouseDown(MouseEventArgs e)
    {
        base.OnMouseDown(e);
        if (e.Button != MouseButtons.Left) return;
        var z = At(e.Location);
        down = z == null ? "" : z.Id;
        if (z == null && e.Y < 50 * k)
        {
            dragging = true;
            grab = e.Location;
        }
        if (step == Step.Story && story.Focused) ActiveControl = null;
    }
    protected override void OnMouseUp(MouseEventArgs e)
    {
        base.OnMouseUp(e);
        dragging = false;
        var z = At(e.Location);
        string was = down;
        down = "";
        if (z != null && z.Id == was) z.Do();
        if (!IsDisposed) Invalidate();
    }
    protected override void OnMouseDoubleClick(MouseEventArgs e)
    {
        base.OnMouseDoubleClick(e);
        var z = At(e.Location);
        if (z != null && !tour && (z.Id[0] == 's' && step == Step.Session || z.Id[0] == 't' && step == Step.State))
            Next();
    }
    protected override void OnMouseWheel(MouseEventArgs e)
    {
        base.OnMouseWheel(e);
        var l = ListShown;
        if (l == null) return;
        l.Target = Math.Max(0, Math.Min(l.Limit, l.Target - e.Delta / 120f * l.RowH));
        Invalidate();
    }
    Roll ListShown => tour || data == null   ? null
                      : step == Step.Session ? sessions
                      : step == Step.State   ? states
                                             : null;

    protected override bool ProcessCmdKey(ref Message msg, Keys key)
    {
        if (key == Keys.Escape)
        {
            if (tour && origin != From.Tour)
                EndTour();
            else
                Quit();
            return true;
        }
        if (key == (Keys.Enter | Keys.Control) || key == Keys.Enter && !story.Focused)
        {
            Next();
            return true;
        }
        if (!story.Focused)
        {
            var l = ListShown;
            if (l != null && l.Count > 0 && (key == Keys.Down || key == Keys.Up))
            {
                Choose(l, l.Sel + (key == Keys.Down ? 1 : -1));
                return true;
            }
            if (key == Keys.Back || key == Keys.Left && tour)
            {
                Back();
                return true;
            }
            if (key == Keys.Right && tour)
            {
                Next();
                return true;
            }
        }
        return base.ProcessCmdKey(ref msg, key);
    }

    // ---- tests: the window's pictures ----------------------------------------------------------------------------
    // MGSTT.exe --report-shots <installation> <file prefix> <language> [launcher|crash|game|tour]: every step, off screen
    public static void Shots(string root, string prefix, string how)
    {
        var from = (From)Enum.Parse(typeof(From), how, true);
        using (var f = new ReportWizard(root, Core.VerifyLayout(root), from, false, 1))
        {
            int n = 0;
            float next = 1.6f;
            var plan = new List<KeyValuePair<float, Action>>();
            Action<float, Action> then = (s, a) => plan.Add(new KeyValuePair<float, Action>(s, a));
            if (f.tour)
                for (int i = 0; i < 2; i++) then(3.4f, f.Next);
            else
            {
                if (f.step == Step.Session)
                {
                    then(.15f, f.Next);
                    then(1.2f, () => f.Choose(f.states, f.states.Count - 1));
                }
                then(.8f, () =>
                          {
                              f.
                                  where = 1;
                              f.often = 0;
                              f.story.Text = "Test text / texto de teste";
                              f.cards = true;
                              f.Next();
                          });
                then(1.2f, f.Next);
                then(1.6f, () =>
                           {});
                then(2.6f, () =>
                           {});
            }
            var t = new Timer { Interval = 30 };
            t.Tick += (s, e) =>
            {
                if (f.T < next || f.data == null && !f.tour) return;
                using (var m = new Bitmap(f.Width, f.Height))
                {
                    f.DrawToBitmap(m, new Rectangle(Point.Empty, f.Size));
                    m.Save(prefix + "-" + n + ".png");
                }
                if (n >= plan.Count)
                {
                    t.Stop();
                    f.Close();
                    return;
                }
                plan[n].Value();
                next = f.T + plan[n++].Key;
            };
            t.Start();
            Application.Run(f);
            if (f.failed.Length > 0) Console.Error.WriteLine(f.failed);
            if (f.Made != null) Console.Out.WriteLine(string.Join("\n", f.Made.Files) + "\n" + f.Made.Url);
        }
    }
}
