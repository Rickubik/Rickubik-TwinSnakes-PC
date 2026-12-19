// MGSTT 2.1 - the game's problem report: the last sessions' logs and the settings in one .zip, and the GitHub form
// filled in. Asked for from the launcher (FILES), from the game's menu (MGSTT.exe --report-bug) and, once, after a
// session that did not close normally. Nothing is sent by itself: the player sees the form and attaches the file.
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
        public string Zip, Url, Summary;
    }

    // ---- what is left out ----------------------------------------------------------------------------------------

    static readonly Regex Folder = new Regex(@"(?:\\\\[?.]\\)?(?<![A-Za-z0-9])[A-Za-z]:[\\/]+(?:[^\\/:*?""<>|\r\n]+[\\/]+)*",
                                             RegexOptions.Compiled);
    static readonly Regex Share = new Regex(@"\\\\[^\\/:*?""<>|\r\n\s]+\\(?:[^\\/:*?""<>|\r\n]+\\)*", RegexOptions.Compiled);
    static readonly Regex Account = new Regex(@"(?i)\b(ra_account|ra_user|ra_token|username|token|password)(\s*[=:]\s*)[^\s,;]+",
                                              RegexOptions.Compiled);
    static readonly Regex Mail = new Regex(@"[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)+", RegexOptions.Compiled);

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
                if (n.Length >= 3) text = Regex.Replace(text, @"(?i)(?<![A-Za-z0-9\x80-\xFF])" + e + @"(?![A-Za-z0-9\x80-\xFF])", User);
            }
        text = Folder.Replace(text, "<folder>\\");
        text = Share.Replace(text, "<folder>\\");
        text = Account.Replace(text, "$1$2<removed>");
        return Mail.Replace(text, "<e-mail>").Replace(User, "<user>");
    }

    static readonly string[] PrivateKeys = { "disc_path", "disc2_path", "textures_folder", "ra_user", "ra_token" };

    public static string CleanSettings(string text, IEnumerable<string> names)
    {
        var lines = text.Replace("\r\n", "\n").Split('\n').Where(l => !l.TrimStart().StartsWith("#")).Select(l =>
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

    static List<string> LogsOf(string profile)
    {
        string dir = Path.Combine(profile, "logs");
        if (!Directory.Exists(dir)) return new List<string>();
        return Directory.GetFiles(dir, "MGSTT_*.log").OrderByDescending(Path.GetFileName, StringComparer.Ordinal).ToList();
    }

    // (the game may still be writing it)
    static string ReadShared(string path, int tail = 0)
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

    static bool GameRunning(string root, Installed a)
    {
        string exe = Path.GetFullPath(Core.Safe(root, a.exe));
        foreach (var q in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(exe)))
            using (q)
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
        case "en": return "English";
        case "fr": return "Français";
        case "de": return "Deutsch";
        case "it": return "Italiano";
        case "es": return "Español";
        case "pt-br": return "Português (Brasil)";
        case "ja": return "日本語";
        case "ko": return "한국어";
        default: return "";
        }
    }

    static string PresetName(string n) => n == "1"   ? "ORIGINAL GAMECUBE"
                                          : n == "2" ? "NEXT GEN"
                                          : n == "3" ? "MIX"
                                                     : "CUSTOM (my own settings / minhas configurações)";

    public static Result Build(string root, Installed a, bool withSave)
    {
        string profile = Core.Safe(root, a.profile);
        var names = Names(profile);
        var logs = LogsOf(profile).Take(Logs).Select(p => (name: Path.GetFileName(p), text: ReadShared(p))).ToList();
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
        bool open = GameRunning(root, a);
        string ended = logs.Count == 0 ? "no session log"
                       : exit == 0     ? "closed normally"
                       : exit != null  ? "closed with error " + exit
                       : open          ? "still open"
                                       : "stopped without closing normally";

        var sb = new StringBuilder();
        sb.AppendLine("MGSTT game report");
        sb.AppendLine("launcher " + Updater.CurrentVersion + " | game " + (game.Length > 0 ? game : "?") + " | " +
                      (Edition(id).Length > 0 ? Edition(id) : "?"));
        sb.AppendLine("last session: " + ended);
        sb.AppendLine("graphics: " + api + " | resolution=" + get("resolution") + " msaa=" + get("msaa") + " anisotropy=" +
                      get("anisotropy") + " fullscreen=" + get("fullscreen") + " preset=" + get("preset"));
        sb.AppendLine("codec_live=" + get("codec_live") + " language=" + get("language"));
        // why it closed: the fatal lines, or the last lines of a session that just stopped
        var lines = last.Replace("\r", "").Split('\n').Where(l => l.Trim().Length > 0).ToList();
        var why = lines.Where(l => l.Contains("FATAL") || l.Contains("Device lost")).Take(6).ToList();
        if (exit != 0 && !open) why.AddRange(lines.Skip(Math.Max(0, lines.Count - 10)).Where(l => !why.Contains(l)));
        foreach (string l in why) sb.AppendLine("> " + (l.Length > 220 ? l.Substring(0, 220) + "..." : l));
        string summary = Clean(sb.ToString(), names);

        string dir = Path.Combine(profile, "reports");
        Directory.CreateDirectory(dir);
        string zip = Path.Combine(dir, "MGSTT-report_" + DateTime.Now.ToString("yyyy-MM-dd_HH-mm-ss") + ".zip");
        string part = zip + ".part";
        using (var fs = new FileStream(part, FileMode.Create)) using (var z = new ZipArchive(fs, ZipArchiveMode.Create))
        {
            Add(z, "report.txt", Encoding.UTF8.GetBytes(summary + "pc: " + Clean(pc, names) + "\r\n"));
            foreach (var l in logs) Add(z, l.name, Bytes.GetBytes(Clean(l.text, names)));
            if (File.Exists(ini)) Add(z, "settings.txt", Bytes.GetBytes(CleanSettings(ReadShared(ini), names)));
            if (withSave)
                foreach (string c in Directory.Exists(Path.Combine(profile, "saves"))
                                         ? Directory.GetFiles(Path.Combine(profile, "saves"), "*.raw")
                                         : new string[0])
                    Add(z, "saves/" + Path.GetFileName(c), File.ReadAllBytes(c));
        }
        File.Move(part, zip);
        foreach (string old in Directory.GetFiles(dir, "MGSTT-report_*.zip")
                     .OrderByDescending(Path.GetFileName, StringComparer.Ordinal)
                     .Skip(KeepReports))
            File.Delete(old);

        var q = new List<string[]> {
            new[] { "version", game.Length > 0 ? game : Updater.CurrentVersion }, new[] { "edition", Edition(id) },
            new[] { "language", LanguageName(get("language")) },                   new[] { "api", api },
            new[] { "preset", PresetName(get("preset")) },                         new[] { "pc", Clean(pc, names) },
        };
        string url = Report.Repo + "/issues/new?template=1-bug-report.yml" +
                     string.Concat(q.Where(x => x[1].Length > 0).Select(x => "&" + x[0] + "=" + Uri.EscapeDataString(x[1])));
        string shown = summary;
        while (shown.Length > 0 && url.Length + 5 + Uri.EscapeDataString(shown).Length > MaxUrl)
            shown = shown.Substring(0, shown.Length * 9 / 10);
        if (shown.Length > 0) url += "&log=" + Uri.EscapeDataString(shown);
        return new Result { Zip = zip, Url = url, Summary = summary };
    }

    static void Add(ZipArchive z, string name, byte[] data)
    {
        using (var s = z.CreateEntry(name, CompressionLevel.Optimal).Open()) s.Write(data, 0, data.Length);
    }

    // the form in the browser and the file selected in its folder, ready to be dragged into the form
    public static void Open(Result r)
    {
        Process.Start(new ProcessStartInfo(r.Url) { UseShellExecute = true });
        Process.Start("explorer.exe", "/select,\"" + r.Zip + "\"");
    }
}

// The window that says what goes into the report and makes it.
sealed class GameReportForm : Form
{
    readonly CheckBox save = new CheckBox();
    readonly Button ok = new Button(), no = new Button();
    readonly Label text = new Label(), title = new Label();
    readonly string root;
    readonly Installed inst;
    public GameReport.Result Made;

    public GameReportForm(string root, Installed inst, bool afterCrash)
    {
        this.root = root;
        this.inst = inst;
        Text = "MGSTT 2.1";
        FormBorderStyle = FormBorderStyle.FixedDialog;
        MaximizeBox = MinimizeBox = false;
        StartPosition = FormStartPosition.CenterScreen;
        AutoScaleMode = AutoScaleMode.None;  // (laid out below from the measured text, at the screen's scale)
        BackColor = Color.FromArgb(10, 22, 25);
        ForeColor = Color.FromArgb(225, 238, 238);
        Font = new Font("Segoe UI", 10f);
        try
        {
            Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
        title.Font = new Font("Segoe UI", 14f, FontStyle.Bold);
        title.Text = Lang.S(afterCrash ? "O jogo não fechou normalmente da última vez." : "Relatar um problema");
        text.Text = Lang.S("O relatório junta num arquivo .zip os últimos logs do jogo e as configurações. Saem dele as pastas, o nome de usuário do Windows, o nome do PC e a conta do RetroAchievements. Os saves só entram se você marcar abaixo.") +
                    "\r\n\r\n" +
                    Lang.S("O GitHub abre com o formulário preenchido: conte o que aconteceu, arraste o .zip para ele e envie. Precisa de uma conta do GitHub. Nada é enviado sozinho.");
        save.Text = Lang.S("Incluir meus saves do cartão de memória");
        save.FlatStyle = FlatStyle.Standard;  // (flat, an empty box is drawn filled and reads as ticked)
        Style(no, Lang.S(afterCrash ? "AGORA NÃO" : "CANCELAR"), false);
        Style(ok, Lang.S("CRIAR RELATÓRIO"), true);
        no.Click += (s, e) => Close();
        ok.Click += (s, e) => Make();
        AcceptButton = ok;
        CancelButton = no;
        Controls.AddRange(new Control[] { title, text, save, ok, no });
        Arrange();
    }

    void Arrange()
    {
        float k;
        using (var g = CreateGraphics()) k = g.DpiX / 96f;
        int m = (int)(24 * k), w = (int)(560 * k), y = (int)(18 * k);
        Func<Control, int> tall = c =>
            TextRenderer.MeasureText(c.Text, c.Font, new Size(w - (int)(12 * k), int.MaxValue), TextFormatFlags.WordBreak).Height +
            (int)(4 * k);
        foreach (Control c in new Control[] { title, text, save })
        {
            int h = tall(c);
            c.SetBounds(m, y, w, h);
            y += h + (int)(12 * k);
        }
        int bw = (w - (int)(20 * k)) / 2, bh = (int)(38 * k);
        no.SetBounds(m, y, bw, bh);
        ok.SetBounds(m + w - bw, y, bw, bh);
        ClientSize = new Size(w + 2 * m, y + bh + (int)(18 * k));
    }

    void Style(Button b, string t, bool primary)
    {
        b.Text = t;
        b.FlatStyle = FlatStyle.Flat;
        b.BackColor = primary ? Color.FromArgb(28, 108, 104) : Color.FromArgb(20, 40, 44);
        b.FlatAppearance.BorderColor = Color.FromArgb(70, 140, 138);
    }

    void Make()
    {
        ok.Enabled = false;
        UseWaitCursor = true;
        try
        {
            Made = GameReport.Build(root, inst, save.Checked);
            if (Environment.GetEnvironmentVariable("MGSTT_OFFSCREEN") != "1") GameReport.Open(Made);
            Close();
        }
        catch (Exception e)
        {
            text.Text = Core.Friendly(e) + (Made != null ? "\r\n\r\n" + Made.Zip : "");
            ok.Enabled = Made == null;
            Arrange();
        }
        finally
        {
            UseWaitCursor = false;
        }
    }
}
