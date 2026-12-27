// MGSTT 2.1 - the launcher's FILES tab: fan dubs from a file of this computer (FanDub.cs, docs/FANDUB.md).
using System;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using System.Windows.Forms;

partial class LauncherVisual
{
    TacticalButton fanDubBtn;
    FanDubInfo fanDub = null;
    bool fanDubOn = false, fanDubRead = false;
    static bool IsFanDub(string f) => f.EndsWith(".zst", StringComparison.OrdinalIgnoreCase);

    void RefreshFanDub()
    {
        bool here = !preferences && section == 2 && !askLang && installation != null && !preview;
        if (here && !fanDubRead && !importingVoices) try
            {
                fanDub = FanDub.Installed(Core.Root);
                fanDubOn = fanDub != null && FanDub.IsOn(Core.Root, fanDub);
                fanDubRead = true;
            }
            catch (Exception ex)
            {
                fanDub = null;
                voicesNote = () => Core.Friendly(ex);
            }
        fanDubBtn.Visible = here;
        fanDubBtn.Enabled = here && !importingVoices && !running && !updating;
        fanDubBtn.Text =
            Lang.S(fanDub == null ? "INSTALAR FANDUB" : fanDubOn ? "FANDUB: ATIVADO" : "FANDUB: DESATIVADO");
        fanDubBtn.AccessibleName = fanDubBtn.Text;
    }
    void FanDubMenu()
    {
        if (fanDub == null)
        {
            using (var d = new OpenFileDialog {
                Title = Lang.S("Escolha o pacote do fandub"),
                Filter = Lang.S("Pacote de fandub") + " (*.zst)|*.zst"
            }) if (d.ShowDialog(this) == DialogResult.OK) InstallFanDub(d.FileName);
            return;
        }
        var m = new ContextMenuStrip();
        bool on = fanDubOn;
        m.Items.Add(Lang.S(on ? "Desativar" : "Ativar"), null,
                    (s, e) => FanDubWork(() => FanDub.Turn(Core.Root, installation, !on),
                                         () => on ? Lang.S("Fandub desativado: as vozes de antes voltaram.")
                                                  : FanDubReady()));
        m.Items.Add(Lang.S("Remover"), null,
                    (s, e) => FanDubWork(() => FanDub.Remove(Core.Root, installation),
                                         () => Lang.S("Fandub removido: as vozes de antes voltaram.")));
        m.Closed += (s, e) => BeginInvoke(new Action(m.Dispose));
        m.Show(fanDubBtn, 0, fanDubBtn.Height);
    }
    string FanDubReady()
    {
        if (fanDub == null) return "";
        int i = Array.IndexOf(Lang.Codes, fanDub.language);
        return Lang.F("Fandub ativado: {0}. Vale com o jogo em {1}.", fanDub.name, Lang.Names[Math.Max(0, i)]);
    }
    void InstallFanDub(string file)
    {
        FanDubWork(() => FanDub.Install(Core.Root, installation, FanDub.Open(file), FanDubProgress), FanDubReady);
    }
    int fanDubPercent = 0;
    void FanDubProgress(double x)
    {
        try
        {
            if (IsHandleCreated && !IsDisposed) BeginInvoke(new Action(() =>
                                                                       {
                                                                           fanDubPercent = (int)(x * 100);
                                                                           saveStamp++;
                                                                           Invalidate();
                                                                       }));
        }
        catch (InvalidOperationException ignored)
        {
            Err.Ignore(ignored);
        }
    }
    void FanDubWork(Action work, Func<string> after)
    {
        if (preview || installation == null || askLang || importingVoices || updating) return;
        if (preferences) ApplySidebar(false);
        if (section != 2)
        {
            section = 2;
            transition.Restart();
        }
        if (GameOpen())
        {
            voicesNote = () => Err.Prefix(207) + Lang.S("Feche o jogo antes de mudar o fandub.");
            UiSound.Play(UiSound.Kind.Alert);
            saveStamp++;
            RefreshSection();
            return;
        }
        importingVoices = true;
        fanDubPercent = 0;
        voicesNote = () => Lang.F("Preparando o fandub: {0}%", fanDubPercent);
        saveStamp++;
        RefreshSection();
        Task.Run(work).ContinueWith(t =>
                                    {
                                        try
                                        {
                                            BeginInvoke(new Action(() => FanDubDone(t.Exception, after)));
                                        }
                                        catch (InvalidOperationException ignored)
                                        {
                                            Err.Ignore(ignored);
                                        }
                                    });
    }
    void FanDubDone(AggregateException failed, Func<string> after)
    {
        importingVoices = false;
        fanDubRead = false;
        voicesNote = after;
        if (failed != null)
        {
            var ex = failed.GetBaseException();
            voicesNote = () => Core.Friendly(ex);
        }
        UiSound.Play(failed != null ? UiSound.Kind.Alert : UiSound.Kind.Choose);
        saveStamp++;
        RefreshSection();
    }
}
