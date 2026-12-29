// The command line: the tests, the packages' tools and the game's own calls. Each command is one method; what it
// returns is the exit code.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Threading;
using System.Threading.Tasks;

static partial class Program
{
    // the command the line asks for, run; null: none, the program opens its window
    static int? Command(string[] args)
    {
        if (args.Length == 1 && args[0] == "--selftest") return SelfTest(args);
        if (args.Length == 2 && args[0] == "--verify-layout") return VerifyLayout(args);
        if (args.Length == 3 && args[0] == "--uninstall-now") return UninstallNow(args);
        if (args.Length == 2 && args[0] == "--tidy") return Tidy(args);
        if (args.Length == 3 && args[0] == "--launch-test") return LaunchTest(args);
        if (args.Length == 3 && args[0] == "--apply-update") return ApplyUpdate(args);
        if (args.Length == 2 && args[0] == "--update-now") return UpdateNow(args);
        if ((args.Length == 2 || args.Length == 3) && (args[0] == "--content-check" || args[0] == "--content-update")) return Content(args);
        if (args.Length == 3 && args[0] == "--pack-art") return PackArt(args);
        if (args.Length == 2 && args[0] == "--disc-sha") return DiscSha(args);
        if (args.Length >= 3 && args[0] == "--game-report") return ReportOfGame(args);
        if (args.Length >= 4 && args[0] == "--report-shots") return ReportShots(args);
        if (args.Length >= 2 && args[0] == "--report") return ReportOfInstaller(args);
        if (args.Length == 2 && args[0] == "--disc-content") return DiscContent(args);
        if (args.Length == 2 && args[0] == "--check-disc") return CheckDisc(args);
        if ((args.Length == 4 || args.Length == 5 && args[4] == "--upgrade") && args[0] == "--install-local") return InstallLocal(args);
        if (args.Length == 3 && args[0] == "--import-voices") return ImportVoices(args);
        if (args.Length >= 4 && args[0] == "--snapshot") return Snapshot(args);
        return null;
    }

    // the game silent, small, in the background and without its closing question, as the tests start it
    static Dictionary<string, string> SilentGame() => new Dictionary<string, string>
    {
        ["SDL_AUDIO_DRIVER"] = "dummy",
        ["MGSTT_NO_AUDIO"] = "1",
        ["MGSTT_BACKGROUND"] = "1",
        ["MGSTT_WINDOW"] = "960x540",
        ["MGSTT_NO_EXIT_CONFIRM"] = "1",
        ["MGSTT_DEV"] = "1",
    };

    // --selftest: the parts that need no installation
    static int SelfTest(string[] args)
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

    // --verify-layout <installation>: every file the installation needs is there
    static int VerifyLayout(string[] args)
    {
        Core.VerifyLayout(args[1]);
        return 0;
    }

    // (tests) --uninstall-now <installation> <keep saves 0|1>: Uninstaller.Run without the window (MGSTT_SAVES_COPY_DIR: where kept saves go)
    static int UninstallNow(string[] args)
    {
        string kept = Uninstaller.Run(args[1], args[2] == "1", new Progress(), CancellationToken.None);
        Console.Out.WriteLine("ok " + (kept ?? "-") + (Directory.Exists(args[1]) ? " (folder left)" : ""));
        return 0;
    }

    // (tests) --tidy <installation>: what the launcher does to an installation when it opens
    static int Tidy(string[] args)
    {
        Core.VerifyLayout(args[1]);
        Core.Tidy(args[1]);
        return 0;
    }

    // (tests) --launch-test <installation> <seconds>: the PLAY button's own launch, silent and off screen, closed after
    static int LaunchTest(string[] args)
    {
        var inst = Core.VerifyLayout(args[1]);
        Core.TestEnv = SilentGame();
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
    static int ApplyUpdate(string[] args)
    {
        var m = Core.Json.Deserialize<UpdateManifest>(File.ReadAllText(args[2]));
        string err = Updater.Apply(args[1], Core.VerifyLayout(args[1]), m, null);
        Console.Error.WriteLine(err ?? ("ok " + Updater.InstalledVersion(args[1])));
        return err == null ? 0 : 3;
    }

    // (tests) --update-now <installation>: the launcher's whole path, check + apply, no window
    static int UpdateNow(string[] args)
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
    static int Content(string[] args)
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

    // --pack-art <folder> <file>: the launcher's art in one file (LauncherArt)
    static int PackArt(string[] args)
    {
        LauncherArt.Pack(args[1], args[2]);
        return 0;
    }

    // (tests) --disc-sha <disc>: the hash of a disc as it is read, whatever its format
    static int DiscSha(string[] args)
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
    static int ReportOfGame(string[] args)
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

    // (tests) --report-shots <installation> <prefix of the pictures> <language> [launcher|game]: the report's windows as pictures
    static int ReportShots(string[] args)
    {
        Lang.Code = args[3];
        ReportWizard.Shots(args[1], args[2], args.Length > 4 ? args[4] : "launcher");
        return 0;
    }

    // the installer's report, written to the console: --report <disc> [disc...]
    static int ReportOfInstaller(string[] args)
    {
        Lang.Code = Lang.Saved(null) ?? "pt-br";
        Console.Out.Write(Report.Build(args.Skip(1), null, 0, null, CancellationToken.None));
        return 0;
    }

    // (tests) --disc-content <iso>: the content key of a disc (DiscCheck.Known)
    static int DiscContent(string[] args)
    {
        Console.Out.WriteLine(DiscCheck.Content(args[1], null, CancellationToken.None));
        return 0;
    }

    // (tests) --check-disc <iso>: the checks the installer runs when a disc is chosen; MGSTT_UI_LANG picks the language
    // of the answer
    static int CheckDisc(string[] args)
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
    static int InstallLocal(string[] args)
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
    static int ImportVoices(string[] args)
    {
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
    }

    // (tests) --snapshot <picture> <installer|setup|uninstall> <seconds> [clicks]: the window as a picture
    static int Snapshot(string[] args)
    {
        // (tests) uninstall: the uninstaller's window for the installation given after the seconds
        using var f = args[2] == "uninstall" && args.Length >= 5 ? new MainForm(true, args[4])
                                                                 : new MainForm(args[2] == "setup");
        f.Snapshot(args[1], double.Parse(args[3], System.Globalization.CultureInfo.InvariantCulture),
                   args.Skip(4).ToArray());
        return 0;
    }
}
