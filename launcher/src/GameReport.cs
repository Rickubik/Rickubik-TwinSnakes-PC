// MGSTT 2.1 - the game's problem report: the last sessions' logs and the settings in one .zip, and the GitHub form
// filled in. Asked for from the launcher (FILES), from the game's menu (MGSTT.exe --report-bug) and, once, after a
// session that did not close normally; its window is ReportWizard.cs. Nothing is sent by itself: the player sees the form and attaches the file.
// Left out of every file: folders, the Windows user and computer names, the RetroAchievements account and its token.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;

static class GameReport
{
    const int Logs = 3, KeepReports = 3, MaxLog = 12 << 20, MaxUrl = 7500;
    // every byte is one character, so a log in any encoding goes through the cleaning unharmed
    static readonly Encoding Bytes = Encoding.GetEncoding(28591);

    public sealed class Result
    {
        public List<string> Files = new List<string>();  // one, or more when a save state takes it past GitHub's limit
        public string Url, Summary;
        public string Zip => Files[0];
    }

    // what the player chose
    public sealed class Choice
    {
        public PlaySession Session;  // null: the last one
        public StateFile State;
        public bool Cards;
        public string Text = "", Where = "", Often = "";
    }

    // GitHub takes attachments of up to 25 MB (some room is left)
    const int MaxFile = 24 * 1000 * 1000;

    // ---- what is left out ----------------------------------------------------------------------------------------

    static readonly Regex Folder = new Regex(
        @"(?:\\\\[?.]\\)?(?<![A-Za-z0-9])[A-Za-z]:[\\/]+(?:[^\\/:*?""<>|\r\n]+[\\/]+)*", RegexOptions.Compiled);
    static readonly Regex Share =
        new Regex(@"\\\\[^\\/:*?""<>|\r\n\s]+\\(?:[^\\/:*?""<>|\r\n]+\\)*", RegexOptions.Compiled);
    static readonly Regex Account = new Regex(
        @"(?i)\b(ra_account|ra_user|ra_token|username|token|password)(\s*[=:]\s*)[^\s,;]+", RegexOptions.Compiled);
    static readonly Regex Mail =
        new Regex(@"[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)+", RegexOptions.Compiled);

    // a name as it can be in a log: UTF-8 (the port's own lines) or the system's code page (Windows' ANSI calls)
    static IEnumerable<string> Forms(string name)
    {
        yield return Bytes.GetString(Encoding.UTF8.GetBytes(name));
        yield return Bytes.GetString(Encoding.Default.GetBytes(name));
    }

    const string User = "\u0001";  // stands for a name until the folders around it are gone too

    public static string Clean(string text, IEnumerable<string> names)
    {
        foreach (string n in names.Where(n => !string.IsNullOrEmpty(n)).OrderByDescending(n => n.Length))
            foreach (string f in Forms(n).Distinct())
            {
                string e = Regex.Escape(f);
                // the last folder of a path ("C:\Users\Name") has no separator after it
                text = Regex.Replace(text, @"(?i)([\\/]Users[\\/]+)" + e + @"(?![^\\/\s""':;,)])", "$1" + User);
                if (n.Length >= 3)
                    text =
                        Regex.Replace(text, @"(?i)(?<![A-Za-z0-9\x80-\xFF])" + e + @"(?![A-Za-z0-9\x80-\xFF])", User);
            }
        text = Folder.Replace(text, "<folder>\\");
        text = Share.Replace(text, "<folder>\\");
        text = Account.Replace(text, "$1$2<removed>");
        return Mail.Replace(text, "<e-mail>").Replace(User, "<user>");
    }

    static readonly string[] PrivateKeys = { "disc_path",        "disc2_path", "textures_folder",
                                             "save_sync_folder", "ra_user",    "ra_token" };

    public static string CleanSettings(string text, IEnumerable<string> names)
    {
        var lines = text.Replace("\r\n", "\n")
                        .Split('\n')
                        .Where(l => !l.TrimStart().StartsWith("#"))
                        .Select(l =>
                                {
                                    int i = l.IndexOf('=');
                                    if (i <= 0) return l;
                                    string key = l.Substring(0, i).Trim();
                                    bool hide = PrivateKeys.Contains(key, StringComparer.OrdinalIgnoreCase);
                                    return hide && l.Substring(i + 1).Trim().Length > 0 ? key + "=<removed>" : l;
                                });
        return Clean(string.Join("\r\n", lines), names);
    }

    static string[] Names(string profile)
    {
        string ra = "";
        try
        {
            Core.ReadIni(Path.Combine(profile, "settings.ini")).TryGetValue("ra_user", out ra);
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
        string home = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        return new[] { Environment.UserName, Environment.MachineName, ra ?? "", Path.GetFileName(home.TrimEnd('\\')) };
    }

    // ---- the sessions' logs --------------------------------------------------------------------------------------

    public static List<string> LogsOf(string profile)
    {
        string dir = Path.Combine(profile, "logs");
        if (!Directory.Exists(dir)) return new List<string>();
        return Directory.GetFiles(dir, "MGSTT_*.log")
            .OrderByDescending(Path.GetFileName, StringComparer.Ordinal)
            .ToList();
    }

    // (the game may still be writing it)
    public static string ReadShared(string path, int tail = 0)
    {
        using (var s = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
        {
            long want = Math.Min(s.Length, tail > 0 ? tail : MaxLog);
            if (tail > 0) s.Seek(-want, SeekOrigin.End);
            var b = new byte[want];
            int got = 0;
            for (int k; got < b.Length && (k = s.Read(b, got, b.Length - got)) > 0;) got += k;
            return Bytes.GetString(b, 0, got);
        }
    }

    static readonly Regex Exit = new Regex(@"\[[^\]]*session\] exit (-?\d+) after", RegexOptions.Compiled);

    // how the session ended: 0 normally, another number with an error, null: it stopped without saying so
    public static int? ExitOf(string text)
    {
        var m = Exit.Matches(text);
        return m.Count == 0 ? (int?)null : int.Parse(m[m.Count - 1].Groups[1].Value);
    }

    public static bool GameRunning(string root, Installed a)
    {
        string exe = Path.GetFullPath(Core.Safe(root, a.exe));
        foreach (var q in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(exe))) using (q)
            try
            {
                if (string.Equals(Path.GetFullPath(q.MainModule.FileName), exe, StringComparison.OrdinalIgnoreCase))
                    return true;
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
        return false;
    }

    static string AskedFile(string profile) => Path.Combine(profile, "logs", "report-asked.txt");

    // true once for a last session that did not close normally
    public static bool AskAboutLast(string root, Installed a)
    {
        try
        {
            string profile = Core.Safe(root, a.profile);
            string last = LogsOf(profile).FirstOrDefault();
            if (last == null || GameRunning(root, a) || ExitOf(ReadShared(last, 64 << 10)) == 0) return false;
            string asked = AskedFile(profile), name = Path.GetFileName(last);
            if (File.Exists(asked) && File.ReadAllText(asked).Trim() == name) return false;
            File.WriteAllText(asked, name);
            return true;
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
            return false;
        }
    }

    // ---- the report ----------------------------------------------------------------------------------------------

    static string Find(string log, string pattern)
    {
        var m = Regex.Match(log, pattern, RegexOptions.Multiline);
        return m.Success ? m.Groups[1].Value.Trim() : "";
    }

    static string Edition(string id) => id == "GGSEA4"      ? "USA (GGSEA4)"
                                        : id == "GGSPA4"    ? "PAL / Europe (GGSPA4)"
                                        : id == "GGSJA4"    ? "Japan (GGSJA4)"
                                        : id == "GGSJA4-KO" ? "Korea (GGSJA4, Korean)"
                                                            : "";

    static string LanguageName(string code)
    {
        switch ((code ?? "").ToLowerInvariant())
        {
        case "en":
            return "English";
        case "fr":
            return "Français";
        case "de":
            return "Deutsch";
        case "it":
            return "Italiano";
        case "es":
            return "Español";
        case "pt-br":
            return "Português (Brasil)";
        case "ja":
            return "日本語";
        case "ko":
            return "한국어";
        default:
            return "";
        }
    }

    static string PresetName(string n) => n == "1"   ? "ORIGINAL GAMECUBE"
                                          : n == "2" ? "NEXT GEN"
                                          : n == "3" ? "MIX"
                                                     : "CUSTOM (my own settings / minhas configurações)";

    // the progress: what is being done, 0 to 1
    public static Result Build(string root, Installed a, Choice pick, Action<double> progress = null)
    {
        string profile = Core.Safe(root, a.profile);
        var names = Names(profile);
        // the session chosen and the ones before it
        var files = LogsOf(profile);
        string first = pick.Session?.Name ?? (files.Count > 0 ? Path.GetFileName(files[0]) : "");
        bool newest = files.Count > 0 && Path.GetFileName(files[0]) == first;
        var logs = files.SkipWhile(p => Path.GetFileName(p) != first)
                       .Take(Logs)
                       .Select(p => (name: Path.GetFileName(p), text: ReadShared(p)))
                       .ToList();
        string ini = Path.Combine(profile, "settings.ini");
        var set = Core.ReadIni(ini);
        string last = logs.Count > 0 ? logs[0].text : "";
        Func<string, string> get = k => set.TryGetValue(k, out var v) ? v : "";

        string game = Find(last, @"session\] MGSTT (\S+) started"), id = Find(last, @"region module .*\((GGS[^)]+)\)");
        string api = Find(last, @"Aurora up: (\S+) backend");
        api = api == "D3D12" ? "Direct3D 12" : api.Length > 0 ? api : get("backend") == "2" ? "Vulkan" : "Direct3D 12";
        string cpu = Find(last, @"CPU model: (.+)$"), gpu = Find(last, @"pc\s*\] GPU: (.+)$");
        gpu = Regex.Replace(gpu, @" \(vendor [^)]*\)|, \d+ MiB shared", "");
        string ram = Find(last, @"RAM (\d+ MiB)");
        string screen = "";
        try
        {
            var b = Screen.PrimaryScreen.Bounds;
            screen = b.Width + "x" + b.Height;
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
        string pc = string.Join(" · ", new[] { cpu, gpu, ram, Report.WindowsName(), screen }.Where(x => x.Length > 0));
        int? exit = ExitOf(last);
        bool open = newest && GameRunning(root, a);
        string ended = logs.Count == 0 ? "no session log"
                       : exit == 0     ? "closed normally"
                       : exit != null  ? "closed with error " + exit
                       : open          ? "still open"
                                       : "stopped without closing normally";

        var sb = new StringBuilder();
        sb.AppendLine("MGSTT game report");
        sb.AppendLine("launcher " + Updater.CurrentVersion + " | game " + (game.Length > 0 ? game : "?") + " | " +
                      (Edition(id).Length > 0 ? Edition(id) : "?"));
        sb.AppendLine("session: " +
                      (pick.Session != null ? Stamp(pick.Session.Start) + " to " + Stamp(pick.Session.End) + ", " +
                                                  Areas.English(pick.Session.Last) + ", "
                                            : "") +
                      ended);
        if (pick.State != null)
            sb.AppendLine("save state: " + pick.State.Number + ", " + Stamp(pick.State.Saved) + ", " +
                          Areas.English(pick.State.Stage));
        sb.AppendLine("graphics: " + api + " | resolution=" + get("resolution") + " msaa=" + get("msaa") +
                      " anisotropy=" + get("anisotropy") + " fullscreen=" + get("fullscreen") +
                      " preset=" + get("preset"));
        sb.AppendLine("codec_live=" + get("codec_live") + " language=" + get("language"));
        // why it closed: the fatal lines, or the last lines of a session that just stopped
        var lines = last.Replace("\r", "").Split('\n').Where(l => l.Trim().Length > 0).ToList();
        var why = lines.Where(l => l.Contains("FATAL") || l.Contains("Device lost")).Take(6).ToList();
        if (exit != 0 && !open) why.AddRange(lines.Skip(Math.Max(0, lines.Count - 10)).Where(l => !why.Contains(l)));
        foreach (string l in why) sb.AppendLine("> " + (l.Length > 220 ? l.Substring(0, 220) + "..." : l));
        string summary = Clean(sb.ToString(), names);

        progress?.Invoke(.35);
        string dir = Path.Combine(profile, "reports");
        Directory.CreateDirectory(dir);
        string stem = Path.Combine(dir, "MGSTT-report_" + DateTime.Now.ToString("yyyy-MM-dd_HH-mm-ss"));
        var made = new Result { Summary = summary };
        List<byte[]> pieces = null;
        string sealedName = "";
        if (pick.State != null)
        {
            var box = SealedState.Seal(File.ReadAllBytes(pick.State.Path));
            progress?.Invoke(.6);
            sealedName = "states/" + Path.GetFileName(pick.State.Path) + ".sealed";
            // the logs first: what they take is known only once they are packed
            using (var m = new MemoryStream())
            {
                using (var z = new ZipArchive(m, ZipArchiveMode.Create, true)) Fill(z);
                int room = Math.Max(1 << 20, MaxFile - (int)m.Length);
                pieces = SealedState.Split(box, Math.Min(room, MaxFile), MaxFile);
            }
        }
        Pack(stem + ".zip", z =>
                            {
                                Fill(z);
                                if (pieces != null) Add(z, PieceName(0), pieces[0], false);
                            });
        for (int i = 1; pieces != null && i < pieces.Count; i++)
        {
            int n = i;
            Pack(stem + "_part" + (i + 1) + ".zip", z => Add(z, PieceName(n), pieces[n], false));
        }
        progress?.Invoke(.95);
        string newestStem = Path.GetFileName(stem);
        foreach (var old in Directory.GetFiles(dir, "MGSTT-report_*.zip")
                     .GroupBy(
                         f => Path.GetFileName(f).Substring(0, Math.Min(newestStem.Length, Path.GetFileName(f).Length)))
                     .OrderByDescending(g => g.Key, StringComparer.Ordinal)
                     .Skip(KeepReports))
            foreach (string f in old) File.Delete(f);

        string PieceName(int i) => sealedName + (pieces.Count > 1 ? "." + (i + 1).ToString("000") : "");
        void Pack(string zip, Action<ZipArchive> fill)
        {
            using (var fs = new FileStream(zip + ".part", FileMode.Create)) using (
                var z = new ZipArchive(fs, ZipArchiveMode.Create)) fill(z);
            File.Delete(zip);
            File.Move(zip + ".part", zip);
            made.Files.Add(zip);
        }
        void Fill(ZipArchive z)
        {
            Add(z, "report.txt", Encoding.UTF8.GetBytes(summary + "pc: " + Clean(pc, names) + "\r\n"));
            foreach (var l in logs) Add(z, l.name, Bytes.GetBytes(Clean(l.text, names)));
            if (File.Exists(ini)) Add(z, "settings.txt", Bytes.GetBytes(CleanSettings(ReadShared(ini), names)));
            if (pick.Cards)
                foreach (string c in Directory.Exists(Path.Combine(profile, "saves"))
                             ? Directory.GetFiles(Path.Combine(profile, "saves"), "*.raw")
                             : new string[0])
                    Add(z, "saves/" + Path.GetFileName(c), File.ReadAllBytes(c));
        }

        var q = new List<string[]> {
            new[] { "version", game.Length > 0 ? game : Updater.CurrentVersion },
            new[] { "edition", Edition(id) },
            new[] { "language", LanguageName(get("language")) },
            new[] { "api", api },
            new[] { "preset", PresetName(get("preset")) },
            new[] { "pc", Clean(pc, names) },
            new[] { "area", pick.Where },
            new[] { "frequency", pick.Often },
            new[] { "what", pick.Text.Trim() },
            new[] { "steps", Steps(pick, made.Files.Count) },
        };
        string url =
            Report.Repo + "/issues/new?template=1-bug-report.yml" +
            string.Concat(q.Where(x => x[1].Length > 0).Select(x => "&" + x[0] + "=" + Uri.EscapeDataString(x[1])));
        string shown = summary;
        while (shown.Length > 0 && url.Length + 5 + Uri.EscapeDataString(shown).Length > MaxUrl)
            shown = shown.Substring(0, shown.Length * 9 / 10);
        if (shown.Length > 0) url += "&log=" + Uri.EscapeDataString(shown);
        made.Url = url;
        progress?.Invoke(1);
        return made;
    }

    static string Stamp(DateTime t) => t.ToString("yyyy-MM-dd HH:mm:ss");

    // where and when, for the form's "Steps to reproduce" (the player adds to it)
    static string Steps(Choice pick, int files)
    {
        if (pick.Session == null && pick.State == null) return "";
        var l = new List<string>();
        if (pick.State != null)
            l.Add("Load the attached save state (" + pick.State.Number + ", " + Stamp(pick.State.Saved) + "): " +
                  Areas.English(pick.State.Stage) + (files > 1 ? ". The report is in " + files + " files." : ""));
        if (pick.Session != null)
            l.Add("Session of " + Stamp(pick.Session.Start) + ", last in " + Areas.English(pick.Session.Last));
        return string.Join("\n", l) + "\n";
    }

    static void Add(ZipArchive z, string name, byte[] data, bool pack = true)
    {
        using (var s = z.CreateEntry(name, pack ? CompressionLevel.Optimal : CompressionLevel.NoCompression).Open())
            s.Write(data, 0, data.Length);
    }

    // the form in the browser
    public static void OpenForm(Result r) { Process.Start(new ProcessStartInfo(r.Url) { UseShellExecute = true }); }
    // the files selected in their folder, ready to be dragged into the form
    public static void ShowFiles(Result r) { Process.Start("explorer.exe", "/select,\"" + r.Zip + "\""); }
}
