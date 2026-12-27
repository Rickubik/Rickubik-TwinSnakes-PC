// MGSTT 2.1 - installer and launcher (one source; the exe's name picks the mode: Instalar-*.exe = installer).
// Drawn entirely by the program (GDI+), animated backdrop at half resolution, no game art embedded: the cover and the
// rest come from the player's own installation. Command line: --selftest | --verify-layout <folder> |
// --install-local <destination> <disc1> <disc2>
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

[assembly:AssemblyTitle("MGSTT 2.1")]
[assembly:AssemblyProduct("MGSTT 2.1 - RICKUBIK")]
[assembly:AssemblyCompany("RICKUBIK")]
[assembly:AssemblyCopyright("RICKUBIK")]
[assembly:AssemblyVersion("2.1.12.0")]
[assembly:AssemblyFileVersion("2.1.12.0")]

static class Program
{
    [DllImport("user32.dll")]
    static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")]
    static extern bool ShowWindow(IntPtr h, int cmd);
    [DllImport("user32.dll")]
    static extern bool SetForegroundWindow(IntPtr h);

    public static void LogError(Exception e)
    {
        try
        {
            File.AppendAllText(Path.Combine(Path.GetTempPath(), "mgstt-launcher-error.txt"),
                               DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss") + " " + e + "\r\n\r\n");
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
    }

    [STAThread]
    static int Main(string[] args)
    {
        try
        {
            if (args.Length == 1 && args[0] == "--selftest")
            {
                try
                {
                    Core.Safe(Core.Root, "..\\escape");
                    return 3;
                }
                catch (IOException)
                { /* expected: Safe refuses a path out of the root */
                }
                if (HelixTable.Phase.Length != 128) return 4;
                return 0;
            }
            if (args.Length == 2 && args[0] == "--verify-layout")
            {
                Core.VerifyLayout(args[1]);
                return 0;
            }
            // (tests) --uninstall-now <installation> <keep saves 0|1>: Uninstaller.Run without the window (MGSTT_SAVES_COPY_DIR: where kept saves go)
            if (args.Length == 3 && args[0] == "--uninstall-now")
            {
                string kept = Uninstaller.Run(args[1], args[2] == "1", new Progress(), CancellationToken.None);
                Console.Out.WriteLine("ok " + (kept ?? "-") + (Directory.Exists(args[1]) ? " (folder left)" : ""));
                return 0;
            }
            // (tests) --tidy <installation>: what the launcher does to an installation when it opens
            if (args.Length == 2 && args[0] == "--tidy")
            {
                Core.VerifyLayout(args[1]);
                Core.Tidy(args[1]);
                return 0;
            }
            // (tests) --launch-test <installation> <seconds>: the PLAY button's own launch, silent and off screen, closed after
            if (args.Length == 3 && args[0] == "--launch-test")
            {
                var inst = Core.VerifyLayout(args[1]);
                Core.TestEnv =
                    new Dictionary<string, string> { ["SDL_AUDIO_DRIVER"] = "dummy",  ["MGSTT_NO_AUDIO"] = "1",
                                                     ["MGSTT_BACKGROUND"] = "1",      ["MGSTT_WINDOW"] = "960x540",
                                                     ["MGSTT_NO_EXIT_CONFIRM"] = "1", ["MGSTT_DEV"] = "1" };
                using var g = Core.Launch(args[1], inst, "1", "pt-br");
                bool exited = g.WaitForExit(int.Parse(args[2]) * 1000);
                if (!exited)
                {
                    try
                    {
                        g.Kill();
                    }
                    catch (Exception ignored)
                    {
                        Err.Ignore(ignored);
                    }
                    return 0;
                }
                return 10 + g.ExitCode;
            }
            // (tests) --apply-update <installation> <manifest.json>: Updater.Apply without the window
            if (args.Length == 3 && args[0] == "--apply-update")
            {
                var m = Core.Json.Deserialize<UpdateManifest>(File.ReadAllText(args[2]));
                string err = Updater.Apply(args[1], Core.VerifyLayout(args[1]), m, null);
                Console.Error.WriteLine(err ?? ("ok " + Updater.InstalledVersion(args[1])));
                return err == null ? 0 : 3;
            }
            // (tests) --update-now <installation>: the launcher's whole path, check + apply, no window
            if (args.Length == 2 && args[0] == "--update-now")
            {
                var m = Updater.CheckAsync(args[1], true).Result;
                if (m == null)
                {
                    Console.Error.WriteLine("nenhuma atualização mais nova");
                    return 4;
                }
                string err = Updater.Apply(args[1], Core.VerifyLayout(args[1]), m, null);
                Console.Error.WriteLine(err ?? ("ok " + Updater.InstalledVersion(args[1])));
                return err == null ? 0 : 3;
            }
            // (tests) --content-check <installation> [all]: what the launcher would offer to download, without the window;
            // --content-update <installation> [art 0|1]: the button that brings it
            if ((args.Length == 2 || args.Length == 3) && (args[0] == "--content-check" || args[0] == "--content-update"))
            {
                var at = Core.VerifyLayout(args[1]);
                var pr = new Progress();
                Lang.Code = Lang.Saved(null) ?? "pt-br";
                if (args[0] == "--content-check")
                {
                    var plan = ContentUpdater.Check(args[1], at, args.Length == 3, null, pr, CancellationToken.None);
                    Console.Out.WriteLine(plan == null ? "nothing to bring"
                                                       : string.Format("download {0} files {1} old {2} packs {3} left out {4} art {5}{6}", plan.Download,
                                                                       plan.Put.Count, plan.Old.Count, string.Join(",", plan.Fetch.packs.Select(p => p.name)),
                                                                       plan.LeftOut.Count, plan.Optional ? 1 : 0, plan.AskOptional ? " asked" : ""));
                    return plan == null ? 0 : 4;
                }
                bool? art = args.Length == 3 ? args[2] == "1" : (bool?)null;
                var t = Task.Run(() => ContentUpdater.Apply(args[1], at, art, pr, CancellationToken.None));
                try
                {
                    while (!t.Wait(1000)) Console.Error.WriteLine($"{pr.Phase} {pr.StageFraction * 100:0}%");
                }
                catch (AggregateException e)
                {
                    Console.Out.WriteLine(Core.Friendly(e.InnerExceptions.First()));
                    return 5;
                }
                foreach (string line in pr.Times) Console.Out.WriteLine(line);
                Console.Out.WriteLine("ok " + t.Result.Put.Count + " placed, " + t.Result.Old.Count + " gone, kept in " + (t.Result.Kept ?? "-"));
                return 0;
            }
            // (tests) --disc-content <iso>: the content key of a disc (DiscCheck.Known); --check-disc <iso>: the checks
            // the installer runs when a disc is chosen; MGSTT_UI_LANG picks the language of the answer
            if (args.Length == 3 && args[0] == "--pack-art")
            {
                LauncherArt.Pack(args[1], args[2]);
                return 0;
            }
            if (args.Length == 2 && args[0] == "--disc-sha")
            {
                var sw = System.Diagnostics.Stopwatch.StartNew();
                using var ds = DiscImage.Open(args[1]);
                using var sh = SHA256.Create();
                var hb = new byte[1 << 20];
                long tot = 0;
                int k;
                while ((k = ds.Read(hb, 0, hb.Length)) > 0)
                {
                    sh.TransformBlock(hb, 0, k, null, 0);
                    tot += k;
                }
                sh.TransformFinalBlock(hb, 0, 0);
                Console.Out.WriteLine(BitConverter.ToString(sh.Hash).Replace("-", "").ToLowerInvariant() + " " + tot +
                                      " " + sw.ElapsedMilliseconds + "ms");
                return 0;
            }
            // (tests) --game-report <installation> <with the saves 0|1> [state slot]: the game report without its window
            if (args.Length >= 3 && args[0] == "--game-report")
            {
                var at = Core.VerifyLayout(args[1]);
                var all = ReportData.Load(Core.Safe(args[1], at.profile), GameReport.GameRunning(args[1], at));
                foreach (var x in all.Sessions)
                    Console.Out.WriteLine("session " + x.Start.ToString("s") + " " + x.End.ToString("s") + " exit " + x.Exit +
                                          " " + x.Last);
                foreach (var x in all.States)
                    Console.Out.WriteLine("state " + x.Number + " " + x.Saved.ToString("s") + " " + x.Stage + " inside " +
                                          x.StageInside());
                var made = GameReport.Build(
                    args[1], at,
                    new GameReport.Choice { Session = all.Sessions.FirstOrDefault(), Cards = args[2] == "1",
                                            State = args.Length < 4
                                                        ? null
                                                        : all.States.First(x => x.Slot == int.Parse(args[3])) });
                Console.Out.WriteLine(string.Join("\n", made.Files) + "\n" + made.Url + "\n" + made.Summary);
                return 0;
            }
            if (args.Length >= 4 && args[0] == "--report-shots")
            {
                Lang.Code = args[3];
                ReportWizard.Shots(args[1], args[2], args.Length > 4 ? args[4] : "launcher");
                return 0;
            }
            // the installer's report, written to the console: --report <disc> [disc...]
            if (args.Length >= 2 && args[0] == "--report")
            {
                Lang.Code = Lang.Saved(null) ?? "pt-br";
                Console.Out.Write(Report.Build(args.Skip(1), null, 0, null, CancellationToken.None));
                return 0;
            }
            if (args.Length == 2 && args[0] == "--disc-content")
            {
                Console.Out.WriteLine(DiscCheck.Content(args[1], null, CancellationToken.None));
                return 0;
            }
            if (args.Length == 2 && args[0] == "--check-disc")
            {
                Lang.Code = Lang.Saved(null) ?? "pt-br";
                try
                {
                    DiscCheck.Inspect(args[1]);
                    Console.Out.WriteLine("ok");
                    return 0;
                }
                catch (Exception e)
                {
                    Console.Out.WriteLine(Core.Friendly(e));
                    return 5;
                }
            }
            // --install-local <folder> <disc 1> <disc 2> [--upgrade]   (--upgrade: over the older version in that folder)
            if ((args.Length == 4 || args.Length == 5 && args[4] == "--upgrade") && args[0] == "--install-local")
            {
                var pr = new Progress();
                Lang.Code = Lang.Saved(null) ?? "pt-br";
                var t = Task.Run(() => Core.Install(args[1], args[2], args[3], pr, CancellationToken.None, args.Length == 5));
                try
                {
                    while (!t.Wait(2000)) Console.Error.WriteLine($"{pr.Phase} {pr.Fraction * 100:0}%");
                }
                catch (AggregateException e)
                {
                    Console.Out.WriteLine(Core.Friendly(e.InnerExceptions.First()));
                    return 5;
                }
                foreach (string line in pr.Times) Console.Out.WriteLine(line);  // (how long each stage took)
                foreach (string p in pr.Without) Console.Out.WriteLine("without " + p);
                if (pr.Kept != null) Console.Out.WriteLine("kept " + pr.Kept);
                Console.Out.WriteLine("ok " + t.Result.region);
                return 0;
            }
            // (tests) --import-voices <installation> <disc image>: Otacon's lines from the player's own disc, without the window
            if (args.Length == 3 && args[0] == "--import-voices")
                try
                {
                    string region = Core.VerifyLayout(args[1]).region;
                    SpanishVoices.Import(args[1], region, args[2], null);
                    Console.Out.WriteLine("ok " + SpanishVoices.Check(args[1], region));
                    return 0;
                }
                catch (Exception e)
                {
                    Console.Out.WriteLine(Core.Friendly(e));
                    return 5;
                }
            if (args.Length >= 4 && args[0] == "--snapshot")
            {
                // (tests) uninstall: the uninstaller's window for the installation given after the seconds
                using var f = args[2] == "uninstall" && args.Length >= 5 ? new MainForm(true, args[4])
                                                                         : new MainForm(args[2] == "setup");
                f.Snapshot(args[1], double.Parse(args[3], System.Globalization.CultureInfo.InvariantCulture),
                           args.Skip(4).ToArray());
                return 0;
            }
            // any error the window's events raise is written down (%TEMP%\mgstt-launcher-error.txt) instead of a dialog
            Application.SetUnhandledExceptionMode(UnhandledExceptionMode.CatchException);
            Application.ThreadException += (s2, e2) => LogError(e2.Exception);
            AppDomain.CurrentDomain.UnhandledException += (s2, e2) => LogError(e2.ExceptionObject as Exception);
            SetProcessDPIAware();
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            // MGSTT.exe --play: the game straight away, as the launcher's PLAY would start it
            if (args.Length == 1 && args[0] == "--play")
            {
                // (tests) MGSTT_OFFSCREEN=1: the game silent, small and in the background, as --launch-test starts it
                if (Environment.GetEnvironmentVariable("MGSTT_OFFSCREEN") == "1")
                    Core.TestEnv =
                        new Dictionary<string, string> { ["SDL_AUDIO_DRIVER"] = "dummy",  ["MGSTT_NO_AUDIO"] = "1",
                                                         ["MGSTT_BACKGROUND"] = "1",      ["MGSTT_WINDOW"] = "960x540",
                                                         ["MGSTT_NO_EXIT_CONFIRM"] = "1", ["MGSTT_DEV"] = "1" };
                try
                {
                    ContentUpdater.Recover(Core.Root);
                    using (Core.PlayDirect(Core.Root)) {}
                    return 0;
                }
                catch (Exception e)
                {
                    MessageBox.Show(Core.Friendly(e), "MGSTT 2.1");
                    return 2;
                }
            }
            // --report-bug (the game's menu): the problem report's window alone
            if (args.Length == 1 && args[0] == "--report-bug")
            {
                var inst = Core.VerifyLayout(Core.Root);
                Lang.Code = Lang.Saved(Core.Safe(Core.Root, inst.profile)) ?? "pt-br";
                Application.Run(new ReportWizard(Core.Root, inst, ReportWizard.From.Game,
                                                 LauncherVisual.StillIn(Core.Safe(Core.Root, inst.profile))));
                return 0;
            }
            // --uninstall (Installed apps, the launcher's button): the copy in the temp folder does it, so the folder can go;
            // --uninstall <folder>: that copy, the installer's window in its uninstall steps
            if (args.Length >= 1 && args[0] == "--uninstall")
            {
                string target = args.Length >= 2 ? args[1] : Core.Root;
                if (Uninstaller.InsideRoot(target))
                {
                    Uninstaller.StartFromTemp(target);
                    return 0;
                }
                Application.Run(new MainForm(true, target));
                return 0;
            }
            bool setup = Path.GetFileNameWithoutExtension(Application.ExecutablePath)
                             .StartsWith("Instalar", StringComparison.OrdinalIgnoreCase);
            // The visual launcher (LauncherVisual.cs); the installer keeps its own window. --old-launcher: the earlier one.
            if (setup || args.Contains("--old-launcher"))
                Application.Run(new MainForm(setup));
            else
            {
                // one launcher per installation: a second start brings the first to the front
                bool first;
                using (var one = new Mutex(
                           true, "Local\\MGSTT21-Launcher-" + Core.Root.ToLowerInvariant().GetHashCode().ToString("X8"),
                           out first))
                {
                    if (!first)
                    {
                        foreach (var q in Process.GetProcessesByName(
                                     Path.GetFileNameWithoutExtension(Application.ExecutablePath)))
                            if (q.Id != Process.GetCurrentProcess().Id && q.MainWindowHandle != IntPtr.Zero)
                            {
                                ShowWindow(q.MainWindowHandle, 9);
                                SetForegroundWindow(q.MainWindowHandle);
                            }
                        return 0;
                    }
                    try
                    {
                        ContentUpdater.Recover(Core.Root);  // (a content update the power cut short: before anything is read)
                    }
                    catch (Exception e)
                    {
                        LogError(e);
                    }
                    Application.Run(new LauncherVisual(args.Length == 1 && args[0] == "--preview"));
                }
            }
            return 0;
        }
        catch (Exception e)
        {
            if (args.Length > 0)
            {
                Console.Error.WriteLine(e.GetBaseException().Message);
                return 2;
            }
            MessageBox.Show(e.Message, "MGSTT 2.1");
            return 2;
        }
    }
}
