// MGSTT 2.1 - the installer's screens: language, discs, destination, progress and the error report.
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
    // an older version in the chosen folder (looked at again every two seconds, not at every frame)
    string overAt;
    int overTick;
    bool over;
    bool Over()
    {
        if (overAt != dest || Environment.TickCount - overTick > 2000)
        {
            overAt = dest;
            overTick = Environment.TickCount;
            over = Core.InstalledAt(dest) != null;
        }
        return over;
    }

    // the three steps' names over a line, `done` of it drawn
    void Steps(Graphics g, string[] names, int at, float done, Color colour, float x, float y, float w)
    {
        for (int i = 0; i < 3; i++)
        {
            float sx = x + i * (w / 3f);
            bool on = at >= i;
            Txt(g, (i + 1).ToString("00"), fHead, on ? colour : Color.FromArgb(90, 150, 160), sx, y);
            TextFit.Line(g, names[i], fSmall, sx + 28, w / 3f - 28);
            Txt(g, names[i], fSmall, on ? Color.White : Color.FromArgb(110, 140, 150), sx + 28, y + 3);
        }
        using (var p = new Pen(Color.FromArgb(50, Scene.Teal), 2f)) g.DrawLine(p, x, y + 26, x + w, y + 26);
        using (var p = new Pen(colour, 2f)) g.DrawLine(p, x, y + 26, x + w * done, y + 26);
    }
    // what went wrong, in a red box; `beside`: the width its text leaves free
    void ErrorBox(Graphics g, RectangleF box, string text, float beside)
    {
        using (var bb = new SolidBrush(Color.FromArgb(90, 110, 14, 14))) g.FillRectangle(bb, box);
        using (var bp = new Pen(Color.FromArgb(210, 255, 110, 110), 1f))
            g.DrawRectangle(bp, box.X, box.Y, box.Width, box.Height);
        TextFit.Box(g, text, fSmall, new SizeF(box.Width - beside, box.Height - 10));
        using (var tb = new SolidBrush(Color.FromArgb(255, 255, 200, 200)))
            g.DrawString(text, fSmall, tb, new RectangleF(box.X + 10, box.Y + 7, box.Width - beside, box.Height - 10));
    }

    void DrawInstaller(Graphics g, double t, float ease)
    {
        if (unRoot != null)
        {
            DrawUninstaller(g, t, ease);
            return;
        }
        var r = Panel(g, ease);
        float x = r.X + 28, y = r.Y + 26, w = r.Width - 56;
        // steps with an animated line
        string[] names = { Lang.S("DISCOS"), Lang.S("DESTINO"), Lang.S("INSTALAÇÃO") };
        Steps(g, names, step, (float)Math.Min(1, (stepAnim + 1) / 3.0), Scene.Teal, x, y, w);
        y += 52;
        if (step < 0)
        {
            DrawLanguagePick(g, t, x, y, w);
            return;
        }
        if (bundle == null)
        {
            Txt(g, Lang.S("Instalador incompleto: falta a pasta payload."), fBody, Color.FromArgb(255, 150, 150), x, y);
            return;
        }
        if (step <= 1)
            DrawChoices(g, r, x, y, w);
        else if (step == 2)
            DrawProgress(g, t, r, x, y, w);
        else
        {
            Txt(g, Lang.S("OPERAÇÃO PRONTA"), fTitle, Color.FromArgb(94, 225, 126), x, y + 6);
            y += 50;
            Txt(g, Lang.S("Edição ") + done?.region + Lang.S(" instalada em:"), fBody, Color.White, x, y);
            y += 22;
            Field(g, dest, x, y, w);
            y += 44;
            Txt(g, Lang.S("Os saves ficam em Profile\\saves dentro dessa pasta."), fSmall,
                Color.FromArgb(170, Scene.Ink), x, y);
            y += 26;
            if (progress?.Kept != null)
            {
                TxtBox(g,
                       Lang.F("A versão anterior ficou guardada em {0}. Nada foi apagado.",
                              Path.GetFileName(progress.Kept)),
                       fSmall, Color.FromArgb(200, Scene.Ink), x, y, w, 40);
                y += 40;
            }
            if (progress != null && progress.Without.Count > 0)
                TxtBox(g,
                       Lang.F("Fora desta instalação, porque não são distribuídos: {0}",
                              string.Join(", ", progress.Without)),
                       fSmall, Color.FromArgb(170, Scene.Ink), x, y, w);
            Button(g, "openlauncher", new RectangleF(r.Right - 28 - 220, r.Bottom - 84, 220, 48),
                   Lang.S("ABRIR O LAUNCHER  ›"), true, true);
            Button(g, "close2", new RectangleF(x, r.Bottom - 84, 120, 48), Lang.S("FECHAR"), false, true);
        }
    }

    // the discs, the folder, what does not fit or went wrong, the switches, INSTALL
    void DrawChoices(Graphics g, RectangleF r, float x, float y, float w)
    {
        DiscSlot(g, Lang.S("DISCO 1"), disc1, "pick1", x, y, w);
        y += 74;
        DiscSlot(g, Lang.S("DISCO 2"), disc2, "pick2", x, y, w);
        y += 74;
        TxtBox(g,
               regionGuess != null
                   ? Lang.S("Edição detectada: ") + regionGuess + Lang.S(" (confirmada pelo hash na instalação)")
                   : Lang.S("Arraste as ISOs para a janela ou use PROCURAR. O par é achado sozinho."),
               fSmall, Color.FromArgb(170, Scene.Ink), x, y, w, 34);
        y += 34;
        Txt(g,
            Over() ? Lang.S("Versão instalada: saves e ajustes vão junto; a antiga fica guardada ao lado.")
                   : Lang.S("DESTINO (pasta nova)"),
            fSmall, Scene.Teal, x, y);
        y += 18;
        Field(g, dest ?? "", x, y, w - 112);
        Button(g, "pickdest", new RectangleF(x + w - 104, y - 2, 104, 30), Lang.S("ALTERAR"), false, true);
        y += 38;
        if (disc1 != null && disc2 != null && bundle != null)
        {
            try
            {
                long need = Core.Candidates(bundle, disc1, disc2).Max(c => Core.RoomFor(bundle, c, disc1, disc2, dest));
                var drive = new DriveInfo(Path.GetPathRoot(Path.GetFullPath(dest)));
                Txt(g,
                    Lang.F("Espaço: precisa de {0:0.0} GB · livre {1:0.0} GB em {2}", need / (1024.0 * 1024 * 1024),
                           drive.AvailableFreeSpace / (1024.0 * 1024 * 1024), drive.Name),
                    fSmall,
                    drive.AvailableFreeSpace > need ? Color.FromArgb(170, Scene.Ink) : Color.FromArgb(255, 150, 150), x,
                    y);
            }
            catch (Exception ex)
            {
                if (string.IsNullOrEmpty(error))
                    TxtBox(g, Core.Friendly(ex), fSmall, Color.FromArgb(255, 150, 150), x, y, w);
            }
        }
        // what went wrong and what to do, whole, where the player is looking
        if (!string.IsNullOrEmpty(error))
        {
            var box = new RectangleF(x, y + 24, w, Math.Max(52, r.Bottom - 96 - (y + 24)));
            ErrorBox(g, box, Lang.S(error) + (reportNote.Length > 0 ? "\n\n" + reportNote : ""), 210);
            // one click: the dump's hashes, the error code and the versions, ready to send (Report.cs)
            string rl = reportJob != null ? Lang.F("GERANDO… {0:0}%", (reportPr?.Fraction ?? 0) * 100)
                                          : Lang.S("ENVIAR RELATÓRIO");
            Button(g, "report", new RectangleF(box.Right - 190, box.Y + 8, 180, 34), rl, false, reportJob == null,
                   Color.FromArgb(255, 110, 110));
        }
        // the box covers, the 3D box and the side art: downloaded only when ticked (issue #7: the installer
        // carries none of them; DataPacks.IsOptional)
        Toggle(g, "optionalart", Lang.S("Capas, caixa 3D e artes laterais — opcional (recomendado)"),
               DataPacks.WithOptional, x, r.Bottom - 104);
        Toggle(g, "shortcut", Lang.S("Criar atalho na Área de Trabalho"), shortcut, x, r.Bottom - 74);
        bool ready = disc1 != null && disc2 != null && !string.IsNullOrWhiteSpace(dest);
        Button(g, "install", new RectangleF(r.Right - 28 - 170, r.Bottom - 84, 170, 48),
               Over() ? Lang.S("ATUALIZAR  ›") : Lang.S("INSTALAR  ›"), true, ready);
    }

    // the installation while it runs: its bar, the time left, CANCEL
    void DrawProgress(Graphics g, double t, RectangleF r, float x, float y, float w)
    {
        double f = progress?.Fraction ?? 0;
        Txt(g, Lang.Phase(progress?.Phase) ?? "", fHead, Color.White, x, y + 6);
        y += 44;
        var bar = new RectangleF(x, y, w, 14);
        using (var b = new SolidBrush(Color.FromArgb(40, Scene.Teal))) g.FillRectangle(b, bar);
        var fill = new RectangleF(x, y, (float)(w * f), 14);
        if (fill.Width > 1)
            using (var b = new LinearGradientBrush(new RectangleF(x - 1, y, w + 2, 14), Scene.Teal,
                                                   Color.FromArgb(94, 225, 126), 0f)) g.FillRectangle(b, fill);
        float sh = (float)((t * 0.6 % 1.0) * (w + 120) - 60);
        using (var b =
                   new LinearGradientBrush(new RectangleF(x + sh - 60, y, 120, 14), Color.FromArgb(0, 255, 255, 255),
                                           Color.FromArgb(90, 255, 255, 255), 0f) { WrapMode = WrapMode.TileFlipX })
            g.FillRectangle(b, new RectangleF(x + Math.Max(0, sh - 60), y,
                                              Math.Max(0, Math.Min(fill.Width, sh + 60) - Math.Max(0, sh - 60)), 14));
        y += 28;
        long done = progress == null ? 0 : Interlocked.Read(ref progress.Done), total = progress?.Total ?? 1;
        double eta = speedMBs > 1 ? (total - done) / (1024.0 * 1024) / speedMBs : 0;
        Txt(g,
            $"{f * 100:0}%   ·   {done / (1024.0 * 1024 * 1024):0.00} / {total / (1024.0 * 1024 * 1024):0.00} GB   ·   {speedMBs:0} MB/s" +
                (eta > 0 ? Lang.F("   ·   faltam {0}", TimeSpan.FromSeconds(eta).ToString("m\\:ss")) : ""),
            fMono, Color.FromArgb(200, Scene.Ink), x, y);
        // the stage that runs: which one, how far and how long it still takes
        if (progress != null && progress.Stages > 0 && progress.Stage > 0)
        {
            double left = progress.StageBytes * (1 - progress.StageFraction) / (1024.0 * 1024);
            y += 22;
            Txt(g,
                Lang.F("Etapa {0} de {1}   ·   {2:0}%", progress.Stage, progress.Stages, progress.StageFraction * 100) +
                    (speedMBs > 1 && left > 0
                         ? Lang.F("   ·   faltam {0}", TimeSpan.FromSeconds(left / speedMBs).ToString("m\\:ss"))
                         : ""),
                fMono, Color.FromArgb(150, Scene.Ink), x, y);
        }
        y += 40;
        TxtBox(g,
               Lang.S("Cada arquivo é conferido por SHA-256 enquanto é copiado. Nada fora da pasta nova é alterado."),
               fSmall, Color.FromArgb(150, Scene.Ink), x, y, w);
        Button(g, "cancel", new RectangleF(r.Right - 28 - 150, r.Bottom - 84, 150, 48), Lang.S("CANCELAR"), false,
               true);
    }

    // the installer's first screen: one language for the installer, the launcher and the game
    void DrawLanguagePick(Graphics g, double t, float x, float y, float w)
    {
        // the title cycles through the eight languages (the player may read none of the others)
        int ti = (int)(t / 1.8) % Lang.PickTitle.Length;
        double ph = t / 1.8 - Math.Floor(t / 1.8);
        int a = (int)(255 * Math.Min(1, Math.Min(ph * 6, (1 - ph) * 6)));
        Txt(g, Lang.PickTitle[ti], fTitle, Color.FromArgb(a, Color.White), x, y - 4);
        Txt(g, "LANGUAGE  ·  IDIOMA  ·  LANGUE  ·  SPRACHE  ·  言語  ·  언어", fMono, Color.FromArgb(150, Scene.Teal),
            x, y + 30);
        y += 62;
        float bw = (w - 12) / 2, bh = 46;
        for (int i = 0; i < Lang.Codes.Length; i++)
        {
            var r = new RectangleF(x + (i % 2) * (bw + 12), y + (i / 2) * (bh + 10), bw, bh);
            Button(g, "lang" + i, r, Lang.Names[i], i == 0, true);
        }
        TxtBox(
            g,
            "Vale para o launcher e para o jogo. Dá para trocar depois em Configurações.\nApplies to the launcher and the game. You can change it later in Settings.",
            fSmall, Color.FromArgb(160, Scene.Ink), x, y + 4 * (bh + 10) + 8, w);
    }

    static string RegionName(string r) => Lang.S(r == "PAL"   ? "Europa"
                                                 : r == "USA" ? "América do Norte"
                                                 : r == "JAP" ? "Japão"
                                                 : r == "KO"  ? "Coreia"
                                                              : r);
    long SlotBytes(string p)
    {
        if (!slotBytes.TryGetValue(p, out long n))
        {
            var parts = DiscImage.Parts(p);
            n = parts == null ? new FileInfo(p).Length : parts.Sum(x => new FileInfo(x).Length);
            slotBytes[p] = n;
        }
        return n;
    }
    void DiscSlot(Graphics g, string label, string path, string id, float x, float y, float w)
    {
        Txt(g, label, fSmall, Scene.Teal, x, y);
        Field(g, path == null ? "—" : Path.GetFileName(path), x, y + 18, w - 112);
        Button(g, id, new RectangleF(x + w - 104, y + 16, 104, 30), Lang.S("PROCURAR"), false, true);
        if (path != null) try
            {
                var (gid, n) = Core.Header(path);
                Txt(g, gid + Lang.S(" · disco ") + (n + 1) + " · " + SlotBytes(path) / (1 << 20) + " MB", fMono,
                    Color.FromArgb(140, Scene.Ink), x, y + 50);
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
    }
    // a folder dropped on the window: the disc images in it (a part after part0 is a piece of its disc)
    void TakeFolder(string f)
    {
        foreach (var g in Directory.EnumerateFiles(f).OrderBy(x => x, StringComparer.OrdinalIgnoreCase))
            if (Array.IndexOf(DiscImage.Extensions, Path.GetExtension(g).ToLowerInvariant()) >= 0 &&
                !DiscImage.IsLaterPart(g))
                try
                {
                    var (_, n) = Core.Header(g);
                    if ((n == 0 && disc1 == null) || (n == 1 && disc2 == null)) TakeDisc(g);
                }
                catch (Exception ignored)
                {
                    Err.Ignore(ignored);
                }
        if (disc1 == null && disc2 == null)
            error = Err.Prefix(103) + Lang.S("Nenhuma imagem de disco do jogo nessa pasta.");
    }

    void TakeDisc(string f)
    {
        reportNote = "";
        try
        {
            f = DiscImage.FirstPart(f);  // (a split dump: its part0)
            DiscCheck.Inspect(f);
            var (gid, n) = Core.Header(f);
            if (n == 0)
                disc1 = f;
            else if (n == 1)
                disc2 = f;
            else
                throw Err.E(106, Lang.S("Não parece um disco do jogo"));
            if (n == 0 && disc2 == null) disc2 = Core.FindPartner(f);
            if (n == 1 && disc1 == null) disc1 = Core.FindPartner(f);
            regionGuess = null;
            error = "";
            if (disc1 != null && disc2 != null && bundle != null)
            {
                var c = Core.Candidates(bundle, disc1, disc2);
                regionGuess = string.Join(" / ", c.Select(x => x.region));
            }
            step = disc1 != null && disc2 != null ? 1 : 0;
        }
        catch (Exception ex)
        {
            error = Core.Friendly(ex);
            lastFailed = f;
        }
    }

    // the error's code, from the text Core.Friendly made ("E113 · ...")
    static int CodeIn(string e)
    {
        if (e != null && e.Length > 5 && e[0] == 'E' && int.TryParse(e.Substring(1, 3), out int c)) return c;
        return 0;
    }

    void StartReport()
    {
        if (reportJob != null) return;
        reportPr = new Progress();
        reportNote = Lang.S("Lendo os discos para o relatório (cerca de 1 minuto)…");
        string err = Lang.S(error);
        int code = CodeIn(err);
        var files = new[] { disc1, disc2, lastFailed };
        var pr = reportPr;
        reportJob = Task.Run(() => Report.Build(files, err, code, pr, CancellationToken.None));
        reportJob.ContinueWith(
            t => BeginInvoke(new Action(
                () =>
                {
                    reportJob = null;
                    if (t.IsFaulted)
                    {
                        reportNote = Core.Friendly(t.Exception);
                        return;
                    }
                    bool copied = false;
                    try
                    {
                        Clipboard.SetText(t.Result);
                        copied = true;
                    }
                    catch (Exception ignored)
                    {
                        Err.Ignore(ignored);
                    }
                    try
                    {
                        File.WriteAllText(Path.Combine(Path.GetTempPath(), "MGSTT-report.txt"), t.Result,
                                          new UTF8Encoding(false));
                    }
                    catch (Exception ignored)
                    {
                        Err.Ignore(ignored);
                    }
                    try
                    {
                        Process.Start(new ProcessStartInfo(Report.IssueUrl(t.Result, code)) { UseShellExecute = true });
                    }
                    catch (Exception ignored)
                    {
                        Err.Ignore(ignored);
                    }
                    reportNote =
                        copied
                            ? Lang.S(
                                  "Relatório pronto e copiado. A página do GitHub abriu com ele preenchido: confira e clique em Submit new issue. Se não abriu, cole (Ctrl+V) numa issue nova.")
                            : Lang.S(
                                  "Relatório pronto. A página do GitHub abriu com ele preenchido: confira e clique em Submit new issue.");
                })));
    }

    void FinishJob()
    {
        var j = job;
        job = null;
        if (j.IsFaulted)
        {
            var ex = j.Exception.InnerExceptions.First();
            error = ex is OperationCanceledException ? "Instalação cancelada: nada foi deixado no destino."
                                                     : Core.Friendly(ex);
            step = 1;
        }
        else if (j.IsCanceled)
        {
            error = "Instalação cancelada: nada foi deixado no destino.";
            step = 1;
        }
        else
        {
            done = j.Result;
            step = 3;
            message = "Instalação concluída e conferida.";
            Uninstaller.Register(dest, done);  // (Windows' Installed apps: Uninstall there runs ours)
            if (shortcut) try
                {
                    Core.DesktopShortcut(dest, done);
                    message = Lang.S(message) + Lang.S(" Atalho criado na Área de Trabalho.");
                }
                catch (Exception ex)
                {
                    error = Lang.S("Atalho: ") + ex.Message;
                }
        }
    }
}
