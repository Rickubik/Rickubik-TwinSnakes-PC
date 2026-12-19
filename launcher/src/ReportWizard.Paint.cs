// MGSTT 2.1 - the problem report's window, drawn (ReportWizard.cs runs it, ReportArt.cs has the brush and the pictures).
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Windows.Forms;

sealed partial class ReportWizard
{
    static readonly Color Deep = Color.FromArgb(28, 86, 84), Soft = Color.FromArgb(205, 220, 218),
                          Hair = Color.FromArgb(46, 68, 72);

    void Press(float x, float y, float w, float h, string id, Action a)
    {
        zones.Add(new Zone { R = new RectangleF(x, y, w, h), Id = id, Do = a });
    }
    float Warm(string id) => warm.TryGetValue(id, out float w) ? w : 0;

    protected override void OnPaintBackground(PaintEventArgs e) {}
    protected override void OnPaint(PaintEventArgs e)
    {
        var g = b.G = e.Graphics;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
        g.ScaleTransform(k, k);
        b.A = 1;
        zones.Clear();
        b.Shade(new RectangleF(0, 0, W, H), Color.FromArgb(19, 34, 39), Brushwork.Back, 35);
        PaintSide();
        PaintTop();
        // the contents come in from the side they are on, and appear as they come
        float t = still ? 9 : T - stepAt, e1 = Brushwork.Out(t / .42f);
        var st = g.Save();
        g.TranslateTransform(way * 46 * (1 - e1), 0);
        b.A = e1;
        if (tour)
            PaintTour(t);
        else if (data == null)
            b.Text(Lang.S("Lendo as jogatinas…"), X0, 68, 25, Brushwork.White, true);
        else if (step == Step.Session)
            PaintSessions(t);
        else if (step == Step.State)
            PaintStates(t);
        else if (step == Step.Story)
            PaintStory(t);
        else
            PaintSend(t);
        g.Restore(st);
        b.A = 1;
        PaintButtons();
        b.Box(new RectangleF(.5f, .5f, W - 1, H - 1), Color.FromArgb(62, 92, 95));
        // the corners close on the window as it opens
        float o = still ? 1 : Brushwork.Out(T / .6f), c = 26;
        foreach (var p in new[] { new PointF(0, 0), new PointF(W, 0), new PointF(0, H), new PointF(W, H) })
        {
            float sx = p.X == 0 ? 1 : -1, sy = p.Y == 0 ? 1 : -1, d = 60 * (1 - o);
            float cx = p.X + sx * (1.5f + d), cy = p.Y + sy * (1.5f + d);
            b.Lines(Brushwork.Alpha(o, Brushwork.Glow), 2.4f, new PointF(cx + sx * c, cy), new PointF(cx, cy),
                    new PointF(cx, cy + sy * c));
        }
    }

    // ---- around the contents ------------------------------------------------------------------------------------

    void PaintTop()
    {
        b.Fill(new RectangleF(0, 0, W, 50), Color.FromArgb(8, 13, 16));
        b.Line(0, 50, W, 50, Color.FromArgb(62, 88, 88));
        if (!still)
        {
            float x = (T * .16f % 1) * (W + 240) - 240;
            b.Shade(new RectangleF(x, 49.5f, 120, 2), Brushwork.Alpha(0, Brushwork.Glow),
                    Brushwork.Alpha(.9f, Brushwork.Glow), 0);
        }
        b.Text(Lang.S("RELATAR PROBLEMA"), 26, 14, 17, Brushwork.White, true);
        if (!tour && !making)
        {
            string how = Lang.S("COMO FUNCIONA");
            float hw = b.Width(how, 12, true) + 42, w = Warm("how");
            var r = new RectangleF(W - 62 - hw, 12, hw, 26);
            b.Fill(r, Brushwork.Alpha(.12f + .22f * w, Brushwork.Glow));
            b.Box(r, Brushwork.Alpha(.4f + .6f * w, Brushwork.Teal));
            b.Text("?", r.X + 11, 15, 14, Brushwork.Glow, true);
            b.Text(how, r.X + 28, 16.5f, 12, Brushwork.White, true);
            Press(r.X, r.Y, r.Width, r.Height, "how", StartTour);
        }
        b.Fill(new RectangleF(W - 48, 11, 30, 28), Brushwork.Alpha(.75f * Warm("close"), Brushwork.Red));
        Color x1 = making ? Brushwork.Edge : Brushwork.White;
        b.Line(W - 38, 20, W - 28, 30, x1, 1.7f);
        b.Line(W - 28, 20, W - 38, 30, x1, 1.7f);
        Press(W - 48, 11, 30, 28, "close", Quit);
    }

    void PaintSide()
    {
        b.Shade(new RectangleF(0, 51, Side, H - 51), Color.FromArgb(210, 15, 30, 36), Color.FromArgb(235, 9, 17, 21),
                90);
        b.Line(Side, 51, Side, H, Color.FromArgb(60, 83, 86));
        b.Text("S H A D O W   M O S E S", 28, 74, 11, Brushwork.Muted, false, "Consolas");
        b.Line(28, 98, Side - 26, 98, Color.FromArgb(51, 76, 80));
        string[] names = { "Jogatina", "Save state", "O que houve", "Enviar" };
        const float First = 154, Gap = 54;
        b.Line(42, First, 42, First + 3 * Gap, Hair, 2);
        b.Line(42, First, 42, tour ? First : railY + 14, Brushwork.Glow, 2);
        for (int i = 0; i < 4; i++)
        {
            float y = First + i * Gap;
            bool done = !tour && (i < (int)step || i == 3 && Made != null && !making), now = !tour && i == (int)step;
            if (now && !still)
            {
                float p = T / 1.7f % 1;
                b.Ring(42, y, 13 + 10 * p, Brushwork.Alpha(.6f * (1 - p), Brushwork.Glow), 1.5f);
            }
            b.Disc(42, y, 13, done ? Brushwork.Teal : now ? Deep : Color.FromArgb(17, 29, 34));
            b.Ring(42, y, 13, done || now ? Brushwork.Glow : Brushwork.Edge, 1.5f);
            string no = (i + 1).ToString();
            if (done)
                b.Check(42, y, .85f, 1, Brushwork.Dark, 2.6f);
            else
                b.Text(no, 42 - b.Width(no, 13, true) / 2, y - 9, 13, now ? Brushwork.White : Brushwork.Muted, true);
            b.Fit(Lang.S(names[i]), 66, y - 10, Side - 82, 15,
                  now    ? Brushwork.White
                  : done ? Brushwork.Teal
                         : Brushwork.Muted,
                  now);
        }
        PaintRadar(Side / 2f, 448, 78);
        // how long this stays in the game
        b.Fill(new RectangleF(20, 548, 34, 15), Brushwork.Alpha(.9f, Brushwork.Amber));
        b.Text("BETA", 24.5f, 549.2f, 9.5f, Brushwork.Dark, true);
        b.Para(Lang.S("Relatar um problema fica ativo enquanto o jogo estiver em beta."),
               new RectangleF(62, 545, Side - 74, 48), 11, Brushwork.Muted);
    }

    // the sweep finds the sessions: one dot each, the chosen one ringed
    void PaintRadar(float x, float y, float r)
    {
        Color grid = Color.FromArgb(80, 150, 146);
        b.Disc(x, y, r, Color.FromArgb(120, 8, 24, 26));
        for (int i = 1; i <= 3; i++) b.Ring(x, y, r * i / 3, Color.FromArgb(i == 3 ? 130 : 60, grid));
        b.Line(x - r, y, x + r, y, Color.FromArgb(50, grid));
        b.Line(x, y - r, x, y + r, Color.FromArgb(50, grid));
        float turn = still ? 300 : T * (data == null || making ? 260 : 85) % 360;
        for (int i = 0; i < 14; i++)
            using (var br = new SolidBrush(Brushwork.Alpha(.17f * (1 - i / 14f), Brushwork.Glow)))
                b.G.FillPie(br, x - r, y - r, 2 * r, 2 * r, turn - 4 * (i + 1), 4.4f);
        double a0 = turn * Math.PI / 180;
        b.Line(x, y, x + r * (float)Math.Cos(a0), y + r * (float)Math.Sin(a0), Brushwork.Glow, 1.6f);
        int n = data == null ? 0 : data.Sessions.Count;
        for (int i = 0; i < n; i++)
        {
            float deg = (i * 137.5f + 40) % 360, d = r * (.28f + .62f * ((i * 61) % 100) / 100f);
            float px = x + d * (float)Math.Cos(deg * Math.PI / 180), py = y + d * (float)Math.Sin(deg * Math.PI / 180);
            float ago = (turn - deg + 360) % 360, bright = still ? .9f : Math.Max(.22f, 1 - ago / 250);
            b.Disc(px, py, 3.2f, Brushwork.Alpha(bright, data.Sessions[i].Bad ? Brushwork.Red : Brushwork.Glow));
            if (i == sessions.Sel && !tour)
                b.Ring(px, py, 7 + (still ? 0 : 1.6f * (float)Math.Sin(T * 5)), Brushwork.White, 1.3f);
        }
    }

    void Head(string title, string sub, Color? c = null)
    {
        b.Fit(title, X0, 68, CW, 25, Brushwork.White, true);
        b.Para(sub, new RectangleF(X0, 103, CW, 38), 13.5f, c ?? Brushwork.Muted);
    }

    // ---- the lists -----------------------------------------------------------------------------------------------

    static CultureInfo Culture
    {
        get {
            string c = Lang.Code;
            return new CultureInfo(c == "pt-br" ? "pt-BR"
                                   : c == "en"  ? "en-GB"
                                   : c == "ja"  ? "ja-JP"
                                   : c == "ko"  ? "ko-KR"
                                                : c);
        }
    }
    static string Day(DateTime t)
    {
        string f = Lang.Code == "ja" ? "yyyy'年'M'月'd'日'" : Lang.Code == "ko" ? "yyyy'년' M'월' d'일'" : "d MMM yyyy";
        int ago = (DateTime.Today - t.Date).Days;
        return (ago == 0   ? Lang.S("Hoje")
                : ago == 1 ? Lang.S("Ontem")
                           : t.ToString("ddd", Culture)) +
               ", " + t.ToString(f, Culture);
    }
    static string Long(TimeSpan s) => s.TotalHours >= 1     ? (int)s.TotalHours + " h " + s.Minutes + " min"
                                      : s.TotalMinutes >= 1 ? s.Minutes + " min " + s.Seconds + " s"
                                                            : Math.Max(0, s.Seconds) + " s";

    sealed class RowLook
    {
        public string Id, Badge, One, Two, Chip = "";
        public Color BadgeColor = Brushwork.Teal, ChipColor = Brushwork.Teal;
    }

    void Row(Roll l, int i, float t, RowLook q)
    {
        float y = l.Area.Y + i * l.RowH - l.Scroll, h = l.RowH - 8;
        if (y > l.Area.Bottom || y + h < l.Area.Y) return;
        float shown = still ? 1 : Brushwork.Out((t - .05f * Math.Min(i, 8)) / .34f), w = Warm(q.Id), old = b.A;
        float near = Math.Max(0, 1 - Math.Abs(l.At - i));
        b.A = old * shown;
        var r = new RectangleF(l.Area.X + 22 * (1 - shown), y, l.Area.Width - 14, h);
        b.Fill(r, Color.FromArgb(15 + (int)(10 * w), 26 + (int)(18 * w), 31 + (int)(18 * w)));
        if (near > 0)
            b.Shade(r, Brushwork.Alpha(.30f * near, Brushwork.Glow), Brushwork.Alpha(.05f * near, Brushwork.Glow), 0);
        b.Box(r, Hair);
        const float Badge = 40;
        var br = new RectangleF(r.X + 14, y + (h - Badge) / 2, Badge, Badge);
        b.Fill(br, Color.FromArgb(34, q.BadgeColor));
        b.Box(br, Color.FromArgb(150, q.BadgeColor));
        b.Text(q.Badge, br.X + Badge / 2 - b.Width(q.Badge, 17, true) / 2, y + h / 2 - 12.5f, 17, q.BadgeColor, true);
        float cw = 0;
        if (q.Chip.Length > 0)
        {
            cw = Math.Min(170, b.Width(q.Chip, 10.5f, true) + 18);
            var cr = new RectangleF(r.Right - cw - 12, y + (h - 20) / 2, cw, 20);
            b.Fill(cr, Color.FromArgb(40, q.ChipColor));
            b.Box(cr, Color.FromArgb(170, q.ChipColor));
            b.Fit(q.Chip, cr.X + 8, cr.Y + 2.8f, cw - 16, 10.5f, q.ChipColor, true, .5f);
        }
        float tx = br.Right + 14, tw = r.Right - tx - cw - 24;
        b.Fit(q.One, tx, y + h / 2 - 21, tw, 15.5f, Brushwork.White, true);
        b.Fit(q.Two, tx, y + h / 2 + 2, tw, 12.5f, Brushwork.Muted);
        b.A = old;
        float top = Math.Max(y, l.Area.Y);
        Press(r.X, top, r.Width, Math.Min(y + h, l.Area.Bottom) - top, q.Id, () => Choose(l, i));
    }

    // the chosen row's frame, sliding from one to the other with a light running over it, and the scroll bar
    void Frame(Roll l, float t)
    {
        if (l.Count == 0) return;
        float y = l.Area.Y + l.At * l.RowH - l.Scroll, h = l.RowH - 8, old = b.A;
        b.A = old * (still ? 1 : Brushwork.Out((t - .2f) / .3f));
        var r = new RectangleF(l.Area.X + 1, y, l.Area.Width - 15, h);
        b.Box(r, Brushwork.Glow, 2);
        b.Fill(new RectangleF(r.X, r.Y, 4, h), Brushwork.Glow);
        if (!still)
        {
            float gx = r.X + (T * .45f % 1.6f) * (r.Width + 90) - 90;
            var c = b.G.Save();
            b.G.SetClip(r, CombineMode.Intersect);
            b.Shade(new RectangleF(gx, r.Y, 45, h), Brushwork.Alpha(0, Color.White), Brushwork.Alpha(.10f, Color.White),
                    0);
            b.Shade(new RectangleF(gx + 45, r.Y, 45, h), Brushwork.Alpha(.10f, Color.White),
                    Brushwork.Alpha(0, Color.White), 0);
            b.G.Restore(c);
        }
        b.A = old;
        if (l.Limit <= 0) return;
        float th = l.Area.Height * l.Area.Height / (l.Count * l.RowH);
        b.Fill(new RectangleF(l.Area.Right - 5, l.Area.Y, 4, l.Area.Height), Color.FromArgb(24, 40, 45));
        b.Fill(new RectangleF(l.Area.Right - 5, l.Area.Y + (l.Area.Height - th) * l.Scroll / l.Limit, 4, th),
               Brushwork.Teal);
    }

    void Listed(Roll l, float t, Func<int, RowLook> look)
    {
        var c = b.G.Save();
        b.G.SetClip(new RectangleF(X0 - 2, l.Area.Y - 2, CW + 4, l.Area.Height + 2), CombineMode.Intersect);
        for (int i = 0; i < l.Count; i++) Row(l, i, t, look(i));
        Frame(l, t);
        b.G.Restore(c);
    }

    void PaintSessions(float t)
    {
        bool crash = origin == From.Crash;
        Head(Lang.S("Em qual jogatina aconteceu?"),
             Lang.S(crash ? "O jogo não fechou normalmente da última vez. Essa jogatina já está marcada."
                          : "A mais recente já está marcada. O registro dela vai junto, sem pastas nem nomes."),
             crash ? Brushwork.Amber : (Color?)null);
        sessions.Area = new RectangleF(X0, 146, CW, 372);
        if (sessions.Count == 0)
        {
            b.Para(
                Lang.S(
                    "Nenhuma jogatina registrada ainda. Dá para relatar mesmo assim: conte o que houve nos próximos passos."),
                new RectangleF(X0, 170, CW, 60), 15, Brushwork.White);
            return;
        }
        Listed(sessions, t, SessionLook);
    }
    RowLook SessionLook(int i)
    {
        var s = data.Sessions[i];
        string span = s.Start.ToString("HH:mm:ss") + " - " + (s.Open ? "…" : s.End.ToString("HH:mm:ss"));
        string more = Areas.Name(s.Last) + "  ·  " + Long(s.End - s.Start);
        int own = data.States.Count(x => ReportData.SessionOf(data.Sessions, x) == s);
        if (own > 0) more += "  ·  " + Lang.F("save states: {0}", own);
        Color c = s.Open           ? Brushwork.Glow
                  : s.Exit == 0    ? Brushwork.Teal
                  : s.Exit != null ? Brushwork.Red
                                   : Brushwork.Amber;
        return new RowLook { Id = "s" + i,
                             Badge = (i + 1).ToString(),
                             BadgeColor = c,
                             One = Day(s.Start) + "  ·  " + span,
                             Two = more,
                             Chip = Lang.S(s.Open           ? "ABERTA AGORA"
                                           : s.Exit == null ? "PAROU DE REPENTE"
                                           : s.Exit != 0    ? "FECHOU COM ERRO"
                                           : i == 0         ? "ÚLTIMA"
                                                            : "NORMAL"),
                             ChipColor = c };
    }

    void PaintStates(float t)
    {
        Head(
            Lang.S("Quer anexar um save state?"),
            Lang.S(
                "Opcional. Ele leva a gente direto para o momento do problema. Vai protegido: só o projeto consegue abrir."));
        bool few = data.States.Count <= 2;
        states.Area = new RectangleF(X0, 154, CW, few ? 180 : 314);
        Listed(states, t, StateLook);
        if (few)
        {
            // how to have one the next time
            float top = 154 + states.Count * states.RowH + 14, old = b.A;
            b.A = old * (still ? 1 : Brushwork.Out((t - .25f) / .4f));
            var r = new RectangleF(X0, top, CW - 14, 118);
            b.Fill(r, Color.FromArgb(150, 13, 25, 30));
            b.Box(r, Hair);
            b.Picture(1, new RectangleF(X0 + 4, top + 5, 246, 108), still ? 4 : T);
            b.Para(
                Lang.S(
                    "O jeito mais fácil: na hora do problema, pause o jogo (Select) e escolha RELATAR PROBLEMA. O jogo guarda aquele instante sozinho e abre esta janela."),
                new RectangleF(X0 + 262, top + 10, CW - 290, 102), 13, Brushwork.White);
            b.A = old;
        }
        Box("cards", X0, 484, Lang.S("Incluir meus saves do cartão de memória"), cards, () => cards = !cards);
    }
    RowLook StateLook(int i)
    {
        if (i == 0)
            return new RowLook { Id = "t0", Badge = "–", BadgeColor = Brushwork.Muted, One = Lang.S("Sem save state"),
                                 Two = Lang.S("Só o registro da jogatina e as configurações.") };
        var s = data.States[i - 1];
        var mine = SessionPicked;
        bool here = mine != null && ReportData.SessionOf(data.Sessions, s) == mine;
        return new RowLook {
            Id = "t" + i,
            Badge = s.Number,
            BadgeColor = s.IsReport ? Brushwork.Amber : Brushwork.Teal,
            One = Areas.Name(s.Stage),
            Two = Day(s.Saved) + "  ·  " + s.Saved.ToString("HH:mm:ss") + "  ·  " +
                  Math.Max(1, (s.Size + (1 << 19)) >> 20) + " MB",
            Chip = s.IsReport ? Lang.S("MOMENTO MARCADO")
                   : here     ? Lang.S("DESTA JOGATINA")
                   : s.IsAuto ? Lang.S("AUTOMÁTICO")
                              : "",
            ChipColor = s.IsReport ? Brushwork.Amber
                        : here     ? Brushwork.Glow
                                   : Brushwork.Muted,
        };
    }

    // ---- what happened -------------------------------------------------------------------------------------------

    void Box(string id, float x, float y, string s, bool on, Action a)
    {
        float w = Warm(id);
        var r = new RectangleF(x + 1, y, 20, 20);
        b.Fill(r, on ? Color.FromArgb(28, 108, 104) : Color.FromArgb(14, 24, 29));
        b.Box(r, w > .3f || on ? Brushwork.Glow : Brushwork.Edge, 1.4f);
        if (on) b.Check(x + 11, y + 10, .75f, 1, Brushwork.White, 2.4f);
        b.Fit(s, x + 32, y, CW - 40, 14, w > .3f ? Brushwork.White : Soft);
        Press(x, y - 4, Math.Min(CW, 36 + b.Width(s, 14)), 28, id,
              () =>
              {
                  a();
                  UiSound.Play(UiSound.Kind.Hover);
              });
    }

    void Chip(string id, RectangleF r, string s, bool on, float t, Action a)
    {
        float w = Warm(id), old = b.A;
        b.A = old * (still ? 1 : Brushwork.Out(t / .3f));
        b.Fill(r, on ? Color.FromArgb(35, 92, 90)
                     : Color.FromArgb(15 + (int)(12 * w), 26 + (int)(20 * w), 31 + (int)(20 * w)));
        b.Box(r, on || w > .3f ? Brushwork.Glow : Brushwork.Edge, on ? 1.8f : 1);
        b.Fit(s, r.X + 6, r.Y + r.Height / 2 - 10, r.Width - 12, 13, on ? Brushwork.White : Soft, on, .5f);
        b.A = old;
        Press(r.X, r.Y, r.Width, r.Height, id,
              () =>
              {
                  a();
                  UiSound.Play(UiSound.Kind.Hover);
              });
    }

    void PaintStory(float t)
    {
        Head(Lang.S("O que aconteceu?"),
             Lang.S("Escreva no seu idioma, do seu jeito. Tudo aqui é opcional e dá para mudar antes de enviar."));
        for (int i = 0; i < Wheres.Length; i++)
        {
            int n = i;
            Chip("w" + i, new RectangleF(X0 + (i % 5) * 117.5f, 153 + (i / 5) * 42, 110, 34), Lang.S(Wheres[i][0]), where == i,
                 t - .03f * i, () => where = where == n ? -1 : n);
        }
        b.Text(Lang.S("CONTE COM SUAS PALAVRAS"), X0, 256, 11.5f, Brushwork.Teal, true);
        var r = new RectangleF(X0, 280, CW - 8, 120);
        b.Fill(r, Color.FromArgb(14, 24, 29));
        b.Box(r, story.Focused ? Brushwork.Glow : Brushwork.Edge, 1.4f);
        string left = story.TextLength + " / " + story.MaxLength;
        b.Text(left, r.Right - b.Width(left, 11), 405, 11, Brushwork.Muted);
        b.Text(Lang.S("ACONTECE SEMPRE?"), X0, 426, 11.5f, Brushwork.Teal, true);
        for (int i = 0; i < Oftens.Length; i++)
        {
            int n = i;
            Chip("o" + i, new RectangleF(X0 + i * 152, 452, 144, 34), Lang.S(Oftens[i][0]), often == i,
                 t - .2f - .04f * i, () => often = often == n ? -1 : n);
        }
    }

    // ---- the file ------------------------------------------------------------------------------------------------

    void PaintSend(float t)
    {
        if (failed.Length > 0)
        {
            Head(Lang.S("Não deu para criar o relatório."), "");
            b.Para(failed, new RectangleF(X0, 120, CW, 160), 15, Brushwork.Amber);
            return;
        }
        if (making)
        {
            b.Text(Lang.S("Montando o relatório…"), X0, 68, 25, Brushwork.White, true);
            PaintPacking(T - madeAt);
            return;
        }
        if (Made == null) return;
        Head(Lang.S("Pronto! Agora é só enviar."),
             Made.Files.Count > 1
                 ? Lang.F("São {0} arquivos .zip, porque o GitHub aceita até 25 MB em cada um: arraste todos.",
                          Made.Files.Count)
                 : Lang.S("Nada foi enviado ainda: quem envia é você."));
        var r = new RectangleF(X0, 136, CW, 196);
        b.Fill(r, Color.FromArgb(150, 11, 20, 24));
        b.Box(r, Hair);
        b.Picture(2, new RectangleF(X0 + 10, 140, CW - 20, 188), still ? 3.4f : t);
        string[] s = {
            "Clique em ABRIR O GITHUB: o formulário abre já preenchido e a pasta mostra o seu arquivo. Precisa de uma conta do GitHub.",
            "Arraste o .zip para a caixa \"Report and log\" do formulário.",
            "Confira, marque as caixas do fim e envie. A resposta chega pelo GitHub.",
        };
        float y = 346;
        for (int i = 0; i < 3; i++)
        {
            float old = b.A, a = still ? 1 : Brushwork.Out((t - .3f - .18f * i) / .4f);
            b.A = old * a;
            string p = Lang.S(s[i]), no = (i + 1).ToString();
            float h = Math.Max(24, b.ParaHeight(p, CW - 48, 14));
            b.Disc(X0 + 13, y + 11, 12, Deep);
            b.Text(no, X0 + 13 - b.Width(no, 13, true) / 2, y + 2, 13, Brushwork.White, true);
            b.Para(p, new RectangleF(X0 + 38 + 14 * (1 - a), y + 1, CW - 46, h + 6), 14, Brushwork.White);
            b.A = old;
            y += h + 11;
        }
        long kb = Math.Max(1, Made.Files.Sum(f => new FileInfo(f).Length) >> 10);
        string file =
            Path.GetFileName(Made.Zip) + "  ·  " + kb.ToString("N0", Culture) + " KB  ·  " + Lang.S("MOSTRAR NA PASTA");
        float fw = Math.Min(CW, b.Width(file, 12, true)), lit = Warm("file");
        b.Fit(file, X0, 506, CW, 12, lit > .3f ? Brushwork.White : Brushwork.Teal, true);
        b.Fill(new RectangleF(X0, 523, fw * lit, 1.5f), Brushwork.Glow);
        Press(X0, 502, fw, 24, "file", ShowFiles);
    }

    // the sheets fly into the file, and its ring fills
    void PaintPacking(float t)
    {
        float cx = X0 + CW / 2f, cy = 290;
        var items = new List<string> { Lang.S("Registro"), Lang.S("Configurações") };
        if (StatePicked != null) items.Add("Save state " + StatePicked.Number);
        if (cards) items.Add(Lang.S("Cartão de memória"));
        if (story.TextLength > 0) items.Add(Lang.S("O que houve"));
        for (int i = 0; i < items.Count; i++)
        {
            float u = still ? 1 : Brushwork.InOut((t - .15f - .24f * i) / .75f);
            if (u >= 1) continue;
            double a = -Math.PI / 2 + (i - (items.Count - 1) / 2f) * .95;
            float d = 205 * (1 - u), x = cx + (float)Math.Cos(a) * d * 1.15f,
                  y = cy + (float)Math.Sin(a) * d * .82f + 20 * (1 - u);
            float old = b.A;
            b.A = old * Brushwork.Out((t - .03f * i) / .25f) * Math.Min(1, (1 - u) * 4);
            float w = 128 * (1 - .6f * u), h = 44 * (1 - .6f * u);
            var r = new RectangleF(x - w / 2, y - h / 2, w, h);
            b.Fill(r, Color.FromArgb(22, 50, 55));
            b.Box(r, Brushwork.Teal, 1.3f);
            b.Fit(items[i], x - w / 2 + 6, y - 10 * (1 - .6f * u), w - 12, 13.5f * (1 - .5f * u), Brushwork.White, true,
                  .5f);
            b.A = old;
        }
        float beat = still ? 1 : 1 + .05f * (float)Math.Sin(t * 11);
        b.Zip(cx, cy, 1.9f * beat);
        b.Ring(cx, cy, 72, Color.FromArgb(40, 64, 68), 5);
        using (var p = new Pen(Brushwork.Glow, 5) { StartCap = LineCap.Round, EndCap = LineCap.Round })
            b.G.DrawArc(p, cx - 72, cy - 72, 144, 144, -90, Math.Max(1, 360 * shownProgress));
        string pc = (int)(shownProgress * 100) + "%";
        b.Text(pc, cx - b.Width(pc, 22, true) / 2, cy + 88, 22, Brushwork.White, true);
    }

    // ---- how it works --------------------------------------------------------------------------------------------

    void PaintTour(float t)
    {
        string[] title = { "Escolha a jogatina", "Guarde o momento", "Arraste e envie" };
        string[] text = {
            "O launcher lista as suas últimas jogatinas com data, hora e lugar. A que deu problema costuma ser a primeira.",
            "Na hora do problema, pause o jogo (Select) e escolha RELATAR PROBLEMA: o jogo guarda aquele instante sozinho. É opcional, mas ajuda muito.",
            "O launcher junta tudo num .zip sem pastas nem nomes e abre o formulário do GitHub preenchido. Você só arrasta o arquivo e envia.",
        };
        b.Fit(Lang.S("Relatar um bug ficou fácil"), X0, 68, CW, 25, Brushwork.White, true);
        var r = new RectangleF(X0, 112, CW, 264);
        b.Fill(r, Color.FromArgb(150, 11, 20, 24));
        b.Box(r, Hair);
        b.Picture(page, new RectangleF(X0 + 14, 120, CW - 28, 248), still ? new[] { 3.4f, 4, 3.4f }[page] : t);
        string no = (page + 1).ToString();
        b.Disc(X0 + 18, 411, 17, Deep);
        b.Text(no, X0 + 18 - b.Width(no, 18, true) / 2, 398, 18, Brushwork.White, true);
        b.Fit(Lang.S(title[page]), X0 + 48, 396, CW - 60, 21, Brushwork.White, true);
        b.Para(Lang.S(text[page]), new RectangleF(X0 + 48, 428, CW - 60, 72), 14.5f, Soft);
        for (int i = 0; i < 3; i++)
        {
            int n = i;
            float w = i == page ? 26 : 9, x = X0 + CW / 2f - 30 + i * 18 + (i > page ? 17 : 0);
            b.Fill(new RectangleF(x, 510, w, 5), i == page ? Brushwork.Glow : Brushwork.Edge);
            if (i == page && !still)
                b.Fill(new RectangleF(x, 510, w * (t % Brushwork.Loop / Brushwork.Loop), 5), Brushwork.White);
            Press(x - 4, 500, w + 8, 24, "dot" + i, () => Page(n));
        }
    }

    // ---- the buttons ---------------------------------------------------------------------------------------------

    void Button(string id, float x, float w, string s, bool main, bool on, Action a)
    {
        const float Y = 536, Tall = 42;
        float l = on ? Warm(id) : 0, old = b.A;
        var r = new RectangleF(x, Y, w, Tall);
        b.A = on ? 1 : .4f;
        b.Fill(r, main ? Color.FromArgb(140 + (int)(50 * l), 209 + (int)(36 * l), 194 + (int)(38 * l))
                       : Color.FromArgb(17 + (int)(16 * l), 27 + (int)(22 * l), 31 + (int)(22 * l)));
        b.Box(r, main || l > .2f ? Brushwork.Teal : Brushwork.Edge);
        if (main && on && !still)
        {
            var c = b.G.Save();
            b.G.SetClip(r, CombineMode.Intersect);
            float gx = x + (T * .5f % 2) * (w + 80) - 80;
            b.Poly(Color.FromArgb(90, 255, 255, 255), new PointF(gx + 16, Y), new PointF(gx + 40, Y),
                   new PointF(gx + 24, Y + Tall), new PointF(gx, Y + Tall));
            b.G.Restore(c);
        }
        if (!main) b.Fill(new RectangleF(x, Y + Tall - 2, w * l, 2), Brushwork.Glow);
        b.Fit(s, x + 10, Y + 11.5f, w - 20, 14.5f, main ? Brushwork.Dark : Brushwork.White, true, .5f);
        b.A = old;
        if (on) Press(x, Y, w, Tall, id, a);
    }

    void PaintButtons()
    {
        float right = X0 + CW;
        if (tour)
        {
            if (page > 0) Button("back", X0, 130, Lang.S("VOLTAR"), false, true, Back);
            Button("next", right - 240, 240, Lang.S(page < 2 ? "PRÓXIMO" : "FAZER UM RELATÓRIO"), true, true, Next);
            if (page < 2) Button("skip", right - 380, 130, Lang.S("PULAR"), false, true, EndTour);
            return;
        }
        if (step == Step.Send && Made != null && !making)
        {
            Button("back", X0, 130, Lang.S("VOLTAR"), false, true, Back);
            Button("done", X0 + 140, 140, Lang.S("CONCLUIR"), false, true, Quit);
            Button("next", right - 290, 290, Lang.S("ABRIR O GITHUB"), true, true, Next);
            return;
        }
        Button("back", X0, 150, Lang.S(step == Step.Session ? "AGORA NÃO" : "VOLTAR"), false, !making,
               step == Step.Session ? (Action)Quit : Back);
        if (step != Step.Send)
            Button("next", right - 240, 240, Lang.S(step == Step.Story ? "CRIAR RELATÓRIO" : "PRÓXIMO"), true,
                   data != null, Next);
    }
}
