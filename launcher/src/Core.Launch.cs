// MGSTT 2.1 - starting the game: settings.ini, the game's process, the desktop shortcuts, --play.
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

static partial class Core
{
    // settings.ini: the chosen keys replaced, every other line kept as the game wrote it
    public static Dictionary<string, string> ReadIni(string path)
    {
        var d = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        if (File.Exists(path))
            foreach (var l in File.ReadAllLines(path))
            {
                int i = l.IndexOf('=');
                if (i > 0 && !l.TrimStart().StartsWith("#")) d[l.Substring(0, i).Trim()] = l.Substring(i + 1).Trim();
            }
        return d;
    }

    public static void WriteIni(string path, Dictionary<string, string> set)
    {
        var lines = File.Exists(path) ? File.ReadAllLines(path).ToList() : new List<string>();
        var left = new Dictionary<string, string>(set, StringComparer.OrdinalIgnoreCase);
        for (int i = 0; i < lines.Count; i++)
        {
            int e = lines[i].IndexOf('=');
            if (e <= 0) continue;
            string k = lines[i].Substring(0, e).Trim();
            if (left.TryGetValue(k, out var v))
            {
                lines[i] = k + "=" + v;
                left.Remove(k);
            }
        }
        lines.AddRange(left.Select(kv => kv.Key + "=" + kv.Value));
        File.WriteAllText(path, string.Join("\n", lines) + "\n", new UTF8Encoding(false));
    }

    // The player's own settings while a preset is on: settings-custom.ini, next to settings.ini, which the game reads
    // when CUSTOM is chosen again (menu_presets.cpp, customPath)
    public static string CustomPath(string ini) => ini.Substring(0, ini.Length - 4) + "-custom.ini";

    // before the launcher writes its choices: a preset over CUSTOM keeps the player's own first (without account or
    // folders), and CUSTOM again takes with it what was changed in the launcher
    static void KeepCustom(string ini, Dictionary<string, string> set)
    {
        if (!set.TryGetValue("apply_preset", out var chosen) || !File.Exists(ini)) return;
        string custom = CustomPath(ini);
        if (chosen == "custom")
        {
            if (File.Exists(custom))
                WriteIni(custom, set.Where(kv => kv.Key != "apply_preset" && kv.Key != "preset")
                                     .ToDictionary(kv => kv.Key, kv => kv.Value));
            return;
        }
        if (ReadIni(ini).TryGetValue("preset", out var now) && now != "0") return;
        string[] personal = { "ra_user", "ra_token", "disc_path", "disc2_path", "save_sync_folder", "textures_folder" };
        File.WriteAllLines(custom,
                           File.ReadAllLines(ini).Where(
                               l => !personal.Any(k => l.StartsWith(k + "=", StringComparison.OrdinalIgnoreCase))),
                           new UTF8Encoding(false));
    }

    // The visual launcher (LauncherVisual.cs): its graphics choices ("k=v;k=v") are written to the
    // profile like the backend and language (the game reads them there next time too); window: "WxH" or "".
    public static Process Launch(Installed a, string backend, string graphics = "", string window = "",
                                 string language = "")
    {
        if (!string.IsNullOrEmpty(graphics))
        {
            var set = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            foreach (string kv in graphics.Split(';'))
            {
                int i = kv.IndexOf('=');
                if (i > 0) set[kv.Substring(0, i).Trim()] = kv.Substring(i + 1).Trim();
            }
            string ini = Safe(Root, a.profile + "\\settings.ini");
            KeepCustom(ini, set);
            WriteIni(ini, set);
        }
        return Launch(Root, a, backend, string.IsNullOrEmpty(language) ? "pt-br" : language, window);
    }
    public static Process Launch(string root, Installed a, string backend, string language, string window = "")
    {
        string exe = Safe(root, a.exe);
        string name = Path.GetFileNameWithoutExtension(exe);
        // (the game is bin\MGSTT.exe, the launcher is MGSTT.exe too: only the one at the game's path counts)
        foreach (var q in Process.GetProcessesByName(name))
        {
            string at = null;
            try
            {
                at = q.MainModule.FileName;
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
            if (at == null ||
                string.Equals(Path.GetFullPath(at), Path.GetFullPath(exe), StringComparison.OrdinalIgnoreCase))
                if (q.Id != Process.GetCurrentProcess().Id) throw Err.E(207, Lang.S("O jogo já está aberto"));
        }
        string ini = Safe(root, a.profile + "\\settings.ini");
        WriteIni(ini, new Dictionary<string, string> { ["backend"] = backend, ["language"] = language,
                                                       ["check_updates"] = "0" });
        var p = new ProcessStartInfo(exe) { WorkingDirectory = Path.GetDirectoryName(exe), UseShellExecute = false };
        foreach (string k in p.EnvironmentVariables.Keys.Cast<string>().ToArray())
            if (k.StartsWith("MGSTT_", StringComparison.OrdinalIgnoreCase) ||
                k.StartsWith("SDL_", StringComparison.OrdinalIgnoreCase) ||
                k.StartsWith("MGS_", StringComparison.OrdinalIgnoreCase) ||
                k.StartsWith("MGSTTLAUNCHER", StringComparison.OrdinalIgnoreCase))
                p.EnvironmentVariables.Remove(k);
        p.EnvironmentVariables["MGSTT_MODS_DIR"] = Store(root, "Data\\mods", StoreMap[0]);
        p.EnvironmentVariables["MGSTT_TEXMODS_DIR"] = Store(root, "Data\\texmods", StoreMap[1]);
        p.EnvironmentVariables["MGSTT_TEXTURES_DIR"] = Store(root, "Data\\textures", StoreMap[2]);
        p.EnvironmentVariables["SDL_GAMECONTROLLERCONFIG_FILE"] =
            Safe(root, "Data\\Config\\gamecontrollerdb.saved.txt");
        string caixa = Store(root, "Data\\caixa3d", StoreMap[3]);
        if (Directory.Exists(caixa)) p.EnvironmentVariables["MGSTT_CASE3D_DIR"] = caixa;
        // the Next Gen save menu over the title's snakes: ten saves a page, continuous scene, the diary over it too
        foreach (string k in new[] { "MGSTT_SAVE_MENU", "MGSTT_SAVE_MENU_GLASS", "MGSTT_SAVE_MENU_GLASS_ALPHA",
                                     "MGSTT_SAVE_MENU_SECOND_COVER", "MGSTT_SAVE_MENU_PANEL", "MGSTT_SAVE_MENU_SCENE",
                                     "MGSTT_SAVE_MENU_MODEL", "MGSTT_SAVE_MENU_CONTINUOUS", "MGSTT_SAVE_MENU_COLOR",
                                     "MGSTT_SAVE_MENU_PACKET_SPLIT", "MGSTT_SAVE_MENU_ROW_REVEAL",
                                     "MGSTT_SAVE_MENU_ENTRY_SLIDE" })
            p.EnvironmentVariables[k] = "1";
        if (!string.IsNullOrEmpty(window)) p.EnvironmentVariables["MGSTT_WINDOW"] = window;
        if (TestEnv != null)
            foreach (var kv in TestEnv) p.EnvironmentVariables[kv.Key] = kv.Value;
        p.Arguments = "--play --data \"" + Safe(root, a.profile) + "\" --disc \"" + Safe(root, a.disc1) +
                      "\" --disc2 \"" + Safe(root, a.disc2) + "\"";
        using (ContentUpdater.ForGame(root)) return Process.Start(p);  // (never while its files change places)
    }

    // one game, one shortcut: the edition is the player's dump, read again by the game at every start
    public static void DesktopShortcut(string root, Installed a) => Shortcut(root, ShortcutName, "", "MGSTT 2.1");

    // the game straight away, the launcher's choices kept: MGSTT.exe --play
    public static string DirectShortcut(string root)
    {
        Shortcut(root, DirectShortcutName, "--play", Lang.S("MGSTT 2.1: jogar direto, sem o launcher"));
        return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), DirectShortcutName);
    }

    static void Shortcut(string root, string name, string args, string description)
    {
        var t = Type.GetTypeFromProgID("WScript.Shell");
        object sh = Activator.CreateInstance(t);
        string lnk = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), name);
        object s = t.InvokeMember("CreateShortcut", BindingFlags.InvokeMethod, null, sh, new object[] { lnk });
        var st = s.GetType();
        st.InvokeMember("TargetPath", BindingFlags.SetProperty, null, s,
                        new object[] { Path.Combine(root, "MGSTT.exe") });
        if (args.Length > 0) st.InvokeMember("Arguments", BindingFlags.SetProperty, null, s, new object[] { args });
        st.InvokeMember("WorkingDirectory", BindingFlags.SetProperty, null, s, new object[] { root });
        string ico = Path.Combine(root, "mgstt.ico");
        st.InvokeMember("IconLocation", BindingFlags.SetProperty, null, s,
                        new object[] { (File.Exists(ico) ? ico : Path.Combine(root, "MGSTT.exe")) + ",0" });
        st.InvokeMember("Description", BindingFlags.SetProperty, null, s, new object[] { description });
        st.InvokeMember("Save", BindingFlags.InvokeMethod, null, s, null);
    }
    public static Process PlayDirect(string root)
    {
        var a = VerifyLayout(root);
        string prof = Safe(root, a.profile);
        var ini = ReadIni(Path.Combine(prof, "settings.ini"));
        string backend = ini.TryGetValue("backend", out var b) && (b == "1" || b == "2") ? b : "1";
        string language = ini.TryGetValue("language", out var l) && Array.IndexOf(Lang.Codes, l) >= 0
                              ? l
                              : (Lang.Saved(prof) ?? "pt-br");
        string window = "";
        var li = ReadIni(Path.Combine(prof, "launcher.ini"));
        if (li.TryGetValue("launcher_window", out var w) && int.TryParse(w, out int wi) && wi > 0 &&
            wi < WindowSizes.Length)
            window = WindowSizes[wi];
        return Launch(root, a, backend, language, window);
    }
}
