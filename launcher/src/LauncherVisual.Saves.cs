// MGSTT 2.1 - the launcher's SAVES tab: GameCube saves from any region into the installed edition.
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

partial class LauncherVisual
{
    // ---------- SAVES: GameCube saves from any region into the installed edition (SaveImport.cs) ----------
    TacticalButton scanSaves, pickSaves, importSaves, savesPrev, savesNext;
    TacticalButton[] saveRows = new TacticalButton[6];
    Dictionary<Control, float> fontPt =
        new Dictionary<Control, float>();  // buttons with a smaller font (the others: 10 pt)
    void Small(TacticalButton b, float pt)
    {
        fontPt[b] = pt;
        var old = b.Font;
        b.Font = new Font("Segoe UI Semibold", Math.Max(6.5f, pt * k));
        old.Dispose();
    }
    List<CardSave> found = new List<CardSave>();
    int savesPage = 0, saveStamp = 0;
    Func<string> savesNote = () => "";
    string savesCardInfo = "";  // (the note is made again in the current language at each paint)
    char OurRegion() { return installation == null ? 'E' : SaveImport.RegionOfInstall(installation.region); }
    string OurCardPath()
    { return installation == null || profDir == null ? null : SaveImport.CardPath(profDir, OurRegion()); }
    // the game, if open (started here or not), would write its card over the import
    bool GameOpen()
    {
        if (running) return true;
        // the game is bin\\MGSTT.exe, the launcher MGSTT.exe: same name, so the game is the process with the game's own path
        try
        {
            string want = Path.GetFullPath(Core.Safe(Core.Root, installation.exe));
            int me = Process.GetCurrentProcess().Id;
            foreach (var p in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(installation.exe)))
            {
                try
                {
                    if (p.Id != me && string.Equals(Path.GetFullPath(p.MainModule.FileName), want,
                                                    StringComparison.OrdinalIgnoreCase))
                        return true;
                }
                catch (Exception ignored)
                {
                    Err.Ignore(ignored);
                }
                finally
                {
                    p.Dispose();
                }
            }
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
        return false;
    }
    // ticks the saves that fit on the card (newest first); the ones the card already has stay unticked
    void MarkFitting()
    {
        var names = new HashSet<string>();
        int free = 59 - SaveImport.Reserve;  // (sempre sobra lugar para 1 save novo)
        try
        {
            bool ex;
            var card = SaveImport.OurCard(OurCardPath(), out ex);
            if (card != null)
            {
                foreach (var s in SaveImport.OurSaves(card)) names.Add(s.Name);
                free = SaveImport.FreeBlocks(card) - SaveImport.Reserve;
            }
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
        foreach (var s in found)
        {
            s.Present = names.Contains(s.Name);
            int blocks = (s.Gci.Length - SaveImport.E) / SaveImport.B;
            s.Selected = s.Ok && !s.Present && blocks <= free;
            if (s.Selected) free -= blocks;
        }
    }
    void RefreshSaves()
    {
        bool inSaves = !preferences && section == 7 && !askLang;
        bool can = !preview && installation != null;
        scanSaves.Text = Lang.S("PROCURAR NO DOLPHIN");
        pickSaves.Text = Lang.S("ESCOLHER ARQUIVO");
        scanSaves.Visible = pickSaves.Visible = importSaves.Visible = inSaves;
        scanSaves.Enabled = pickSaves.Enabled = can;
        int sel = found.Count(s => s.Selected && s.Ok);
        importSaves.Text = sel > 0 ? Lang.F("IMPORTAR {0} SAVES", sel) : Lang.S("IMPORTAR");
        importSaves.Enabled = can && sel > 0;
        char ours = OurRegion();
        for (int i = 0; i < 6; i++)
        {
            int idx = savesPage * 6 + i;
            var b = saveRows[i];
            b.Visible = inSaves && idx < found.Count;
            if (!b.Visible) continue;
            var s = found[idx];
            string when = s.Line2, play = "";
            int sp = s.Line2.IndexOf(' ');
            if (sp > 0)
            {
                when = s.Line2.Substring(0, sp);
                string t = s.Line2.Substring(sp + 1);
                int c = t.IndexOf(':');
                int h;
                if (c > 0 && int.TryParse(t.Substring(0, c), out h)) play = h + t.Substring(c);
            }
            string reg =
                SaveImport.RegionName(s.Region) + (s.Region != ours ? " → " + SaveImport.RegionName(ours) : "");
            // ■ ticked  □ unticked  ✓ already on the card  ✕ damaged
            b.Text = (!s.Ok                      ? "✕  "
                      : s.Present && !s.Selected ? "✓  "
                      : s.Selected               ? "■  "
                                                 : "□  ") +
                     Lang.S("ÁREA") + " " + s.Area + "   " + when + "   " + play + "   " + reg +
                     (!s.Ok ? "   " + Err.Prefix(SaveImport.ProblemCode(s.Problem)) + Lang.S("DANIFICADO") : "");
            b.Selected = s.Selected;
            b.Enabled = s.Ok;
            b.AccessibleName = b.Text;
            b.Invalidate();
        }
        savesPrev.Visible = savesNext.Visible = inSaves && found.Count > 6;
        savesPrev.Enabled = savesPage > 0;
        savesNext.Enabled = (savesPage + 1) * 6 < found.Count;
        savesCardInfo = "";
        if (can) try
            {
                bool ex;
                var card = SaveImport.OurCard(OurCardPath(), out ex);
                if (card != null)
                    savesCardInfo = Lang.F("{0}  ·  {1} saves no cartão  ·  {2}/59 blocos livres", installation.region,
                                           SaveImport.OurSaves(card).Count, SaveImport.FreeBlocks(card));
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
        saveStamp++;
    }
    void ToggleSave(int row)
    {
        int idx = savesPage * 6 + row;
        if (idx < found.Count && found[idx].Ok)
        {
            found[idx].Selected = !found[idx].Selected;
            PlaySound();
            RefreshSection();
        }
    }
    void ScanDolphin()
    {
        PlaySound();
        var files = SaveImport.DolphinFiles();
        if (files.Count == 0)
        {
            found.Clear();
            savesNote = () => Lang.S("Nenhum cartão do Dolphin foi encontrado. Use ESCOLHER ARQUIVO.");
            RefreshSection();
            return;
        }
        LoadSaves(files.ToArray(), false);
    }
    void PickSaveFiles()
    {
        using (var d = new OpenFileDialog {
            Multiselect = true, Title = Lang.S("Escolha o cartão ou os saves"),
            Filter = Lang.S("Saves do GameCube") + " (*.raw;*.gci;*.gcs;*.sav)|*.raw;*.gci;*.gcs;*.sav|" +
                     Lang.S("Todos os arquivos") + " (*.*)|*.*"
        }) if (d.ShowDialog(this) == DialogResult.OK) LoadSaves(d.FileNames, true);
    }
    // a file chosen or dropped is converted and written at once; the Dolphin search shows a list to choose from
    void LoadSaves(string[] files, bool now)
    {
        if (preview || installation == null || askLang) return;
        if (preferences) ApplySidebar(false);
        if (section != 7)
        {
            section = 7;
            transition.Restart();
        }
        found = SaveImport.Collect(files);
        savesPage = 0;
        MarkFitting();
        if (found.Count == 0)
        {
            savesNote = () => Err.Prefix(301) + Lang.S("Nenhum save do Twin Snakes nesses arquivos.");
            RefreshSection();
            return;
        }
        if (now && found.Any(s => s.Selected))
        {
            ImportSelected();
            return;
        }
        int nf = found.Count;
        var why = found.Where(x => !x.Ok).Select(x => x.Problem).Distinct().ToList();
        savesNote = () => Lang.F("{0} saves encontrados: marque os que quiser e clique em IMPORTAR.", nf) +
                          string.Concat(why.Select(w => " " + Err.Prefix(SaveImport.ProblemCode(w)) + Lang.S(w)));
        RefreshSection();
    }
    void ImportSelected()
    {
        if (preview || installation == null) return;
        if (GameOpen())
        {
            savesNote = () => Err.Prefix(306) + Lang.S("Feche o jogo antes de importar saves.");
            UiSound.Play(UiSound.Kind.Alert);
            RefreshSection();
            return;
        }
        var pick = found.Where(s => s.Selected && s.Ok).ToList();
        if (pick.Count == 0)
        {
            savesNote = () => Lang.S("Nenhum save marcado.");
            RefreshSection();
            return;
        }
        try
        {
            var r = SaveImport.Import(profDir, OurRegion(), pick);
            string region = installation.region;
            savesNote = () =>
            {
                var parts = new List<string>();
                if (r.Added + r.Replaced > 0)
                    parts.Add(Lang.F("{0} saves convertidos para {1} e gravados no seu cartão.", r.Added + r.Replaced,
                                     region));
                if (r.Same > 0) parts.Add(Lang.F("{0} já estavam no cartão.", r.Same));
                if (r.NoSpace > 0)
                    parts.Add(
                        Err.Prefix(305) +
                        Lang.F(
                            "{0} não couberam: o cartão tem 59 blocos, 3 por save, e sempre sobra lugar para 1 save novo.",
                            r.NoSpace));
                if (r.Bad > 0) parts.Add(Lang.F("{0} danificados ficaram de fora.", r.Bad));
                return string.Join(" ", parts);
            };
            UiSound.Play(r.Changed ? UiSound.Kind.Choose : UiSound.Kind.Alert);
        }
        catch (Exception ex)
        {
            savesNote = () => Core.Friendly(ex);
            UiSound.Play(UiSound.Kind.Alert);
        }
        MarkFitting();
        RefreshSection();
    }
}
