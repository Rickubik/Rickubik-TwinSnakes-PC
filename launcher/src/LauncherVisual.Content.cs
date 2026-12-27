// MGSTT 2.1 - the launcher's window: the game's new content (ContentUpdater.cs), told with its size and brought when the
// player says so. The window stays free meanwhile, and so does PLAY: only the end waits for the game to be closed. The same
// button stops it, and it goes on later from where it was.
using System;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

partial class LauncherVisual
{
    ContentPlan pendingContent;
    bool? contentArt;  // the player's answer about the optional art
    bool syncing = false;
    Progress contentRun;
    CancellationTokenSource contentStop = new CancellationTokenSource();
    Func<string> contentNote;  // what is said about it on the first page, in the language of the moment
    string contentShown = "";

    static string SizeText(long bytes) => bytes >= 100000000 ? string.Format("{0:0.0} GB", bytes / 1e9)
                                                         : string.Format("{0:0.0} MB", Math.Max(.1, bytes / 1e6));
    static int Percent(Progress p) => (int)(p.StageFraction * 100);

    void OnWindow(Action what)
    {
        try
        {
            if (!IsDisposed && IsHandleCreated) BeginInvoke(what);
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
    }

    // after the program's own check found nothing newer; said: whether the player asked, and is to be answered
    void StartContentCheck(bool said, bool quiet = false)
    {
        if (preview || installation == null || syncing) return;
        checking = !quiet;
        checkClock.Restart();
        contentStop.Cancel();  // (an earlier one still reading)
        var stop = contentStop = new CancellationTokenSource();
        var inst = installation;
        var art = contentArt;
        Task.Run(() => ContentUpdater.Check(Core.Root, inst, said, art, new Progress(), stop.Token))
            .ContinueWith(t => OnWindow(() =>
                                        {
                                            if (stop != contentStop) return;
                                            checking = false;
                                            if (stop.IsCancellationRequested)  // (nothing is known: as it was)
                                            {
                                                RefreshSection();
                                                return;
                                            }
                                            pendingContent = t.Result;
                                            if (!quiet) SayContent(said);
                                            RefreshSection();
#if MGSTT_TESTS
                                            if (pendingContent != null && !quiet &&
                                                Environment.GetEnvironmentVariable("MGSTT_CONTENT_NOW") == "1")
                                            {
                                                contentArt = contentArt ?? true;  // (no box to answer off the screen)
                                                SyncContent();
                                            }
#endif
                                        }));
    }
    void SayContent(bool asked)
    {
        var p = pendingContent;
        contentNote = null;
        saveStamp++;
        if (p == null)
        {
            if (asked) message = Lang.S("NENHUMA ATUALIZAÇÃO NOVA");
            return;
        }
        contentNote = () => p.Download > 0
                                ? Lang.F("Há {0} para baixar. Seus saves, ajustes e mods ficam como estão, e dá para jogar enquanto baixa.",
                                         SizeText(p.Download))
                                : Lang.S("CONTEÚDO NOVO");
        message = p.Download > 0 ? Lang.F("CONTEÚDO NOVO: {0} PARA BAIXAR", SizeText(p.Download)) : Lang.S("CONTEÚDO NOVO");
        UiSound.Play(UiSound.Kind.Alert);
    }
    string ContentButton()
    {
        if (syncing) return Lang.F("PARAR  ·  {0}%", contentRun == null ? 0 : Percent(contentRun));
        return pendingContent.Download > 0 ? Lang.F("BAIXAR  ·  {0}", SizeText(pendingContent.Download))
                                           : Lang.S("ATUALIZAR O CONTEÚDO");
    }
    // every frame while it runs: the page and the button follow it
    void ContentTick()
    {
        if (!syncing || contentRun == null) return;
        string now = contentNote?.Invoke() + ContentButton();
        if (now == contentShown) return;
        contentShown = now;
        saveStamp++;
        updateBtn.Text = ContentButton();
        updateBtn.Enabled = !ContentUpdater.Swapping;
        updateBtn.Invalidate();
        Invalidate();
    }
    void SyncContent()
    {
        if (syncing)
        {
            if (!ContentUpdater.Swapping) contentStop.Cancel();
            return;
        }
        if (pendingContent == null || updating || checking || importingVoices || preview || installation == null) return;
        if (pendingContent.AskOptional && contentArt == null)
        {
            var answer = MessageBox.Show(this, Lang.S("Baixar também as capas, a caixa 3D e os rostos em HD do Codec? São opcionais."),
                                         "MGSTT 2.1", MessageBoxButtons.YesNoCancel, MessageBoxIcon.Question);
            if (answer == DialogResult.Cancel) return;
            contentArt = answer == DialogResult.Yes;
        }
        syncing = updating = true;
        var run = contentRun = new Progress();
        contentStop.Cancel();
        var stop = contentStop = new CancellationTokenSource();
        var inst = installation;
        var art = contentArt;
        contentNote = () => Lang.Phase(run.Phase) + "  " + Percent(run) + "%";
        message = Lang.S("ATUALIZANDO…");
        RefreshSection();
        Task.Run(() => ContentUpdater.Apply(Core.Root, inst, art, run, stop.Token))
            .ContinueWith(t => OnWindow(() =>
                                        {
                                            syncing = updating = false;
                                            contentRun = null;
                                            voices = null;  // (the Spanish lines may be in another file now)
                                            saveStamp++;
                                            var failed = t.Exception?.GetBaseException();
                                            if (failed == null && !t.IsCanceled)
                                            {
                                                string kept = t.Result.Kept;
                                                pendingContent = null;
                                                contentNote = kept == null ? (Func<string>)null
                                                                           : () => Lang.F("Conteúdo atualizado. Os arquivos que você tinha mudado estão guardados em {0}.", kept);
                                                message = Lang.S("CONTEÚDO ATUALIZADO");
                                                UiSound.Play(UiSound.Kind.Choose);
                                            }
                                            else
                                            {
                                                bool stopped = t.IsCanceled || failed is OperationCanceledException;
                                                contentNote = () => stopped ? Lang.S("Parado. O que já foi baixado fica guardado e continua daqui.")
                                                                            : Core.Friendly(failed);
                                                message = contentNote();
                                                if (!stopped) UiSound.Play(UiSound.Kind.Alert);
                                                StartContentCheck(false, true);  // (what is left to download now)
                                            }
                                            RefreshSection();
                                        }));
    }
}
