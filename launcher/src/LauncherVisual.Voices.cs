// MGSTT 2.1 - the launcher's FILES tab: the Spanish dub's missing lines from the player's own disc (SpanishVoices.cs).
using System;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using System.Windows.Forms;

partial class LauncherVisual
{
    TacticalButton voicesBtn;
    bool importingVoices = false;
    SpanishVoices.State? voices = null;  // (read when the tab opens, and again after an import)
    Func<string> voicesNote = () => "";
    static bool IsPlayStationImage(string f) =>
        new[] { ".cue", ".bin", ".img" }.Contains(Path.GetExtension(f).ToLowerInvariant());

    void RefreshVoices()
    {
        bool here = !preferences && section == 2 && !askLang && installation != null && !preview;
        if (here && voices == null) try
            {
                voices = SpanishVoices.Check(Core.Root, installation.region);
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);  // (demo.dat in use: looked at again next time)
            }
        voicesBtn.Visible = here && (voices == SpanishVoices.State.Ready || voices == SpanishVoices.State.Done);
        voicesBtn.Enabled = voices == SpanishVoices.State.Ready && !importingVoices && !running && !updating;
        voicesBtn.Text = Lang.S(voices == SpanishVoices.State.Done ? "OTACON EM ESPANHOL: PRONTO"
                                                                   : "FALAS DO OTACON EM ESPANHOL");
        voicesBtn.AccessibleName = voicesBtn.Text;
    }
    string VoicesText()
    {
        string n = voicesNote();
        if (n != "" || voices != SpanishVoices.State.Ready) return n;
        return Lang.S("A dublagem espanhola deixa 10 falas do Otacon em inglês. Com a imagem (.cue ou .bin) do seu disco 1 " +
                      "espanhol do Metal Gear Solid de PlayStation, o launcher completa.");
    }
    void PickSpanishDisc()
    {
        using (var d = new OpenFileDialog {
            Title = Lang.S("Escolha o disco 1 espanhol (SLES-01734)"),
            Filter = Lang.S("Imagem de disco de PlayStation") + " (*.cue;*.bin;*.img)|*.cue;*.bin;*.img|" +
                     Lang.S("Todos os arquivos") + " (*.*)|*.*"
        }) if (d.ShowDialog(this) == DialogResult.OK) ImportVoices(d.FileName);
    }
    // before a work on the voices: their page in front, the game closed (if not, said in its line); false: not now
    bool StartVoices(string gameOpen)
    {
        if (preview || installation == null || askLang || importingVoices || updating) return false;
        if (preferences) ApplySidebar(false);
        if (section != 2)
        {
            section = 2;
            transition.Restart();
        }
        if (GameOpen())
        {
            voicesNote = () => Err.Prefix(207) + Lang.S(gameOpen);
            UiSound.Play(UiSound.Kind.Alert);
            saveStamp++;
            RefreshSection();
            return false;
        }
        importingVoices = true;
        return true;
    }
    void ImportVoices(string image)
    {
        if (!StartVoices("Feche o jogo antes de importar as falas.")) return;
        int percent = 0;
        voicesNote = () => Lang.F("Montando as falas: {0}%", percent);
        saveStamp++;
        RefreshSection();
        string region = installation.region;
        Action<Action> show = a =>
        {
            try
            {
                if (IsHandleCreated && !IsDisposed) BeginInvoke(a);
            }
            catch (InvalidOperationException ignored)
            {
                Err.Ignore(ignored);
            }
        };
        Task.Run(() => SpanishVoices.Import(Core.Root, region, image,
                                            x => show(() =>
                                                      {
                                                          percent = (int)(x * 100);
                                                          saveStamp++;
                                                          Invalidate();
                                                      })))
            .ContinueWith(t => show(() =>
                                    {
                                        importingVoices = false;
                                        voices = null;
                                        if (t.IsFaulted)
                                        {
                                            var ex = t.Exception.GetBaseException();
                                            voicesNote = () => Core.Friendly(ex);
                                        }
                                        else
                                            voicesNote = () => Lang.S(
                                                "Falas prontas. No jogo, em ÁUDIO > VOZES, escolha ESPANHOL (PSX).");
                                        UiSound.Play(t.IsFaulted ? UiSound.Kind.Alert : UiSound.Kind.Choose);
                                        saveStamp++;
                                        RefreshSection();
                                    }));
    }
}
