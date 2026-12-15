// MGSTT 2.1 - removing the game: the whole installation folder, the desktop shortcuts that point into it and its
// entry in Windows' Installed apps. The saves can be kept: they are copied to Documents\MGSTT 2.1 saves first.
// Nothing outside the installation is deleted; the player's own disc dumps (wherever they were picked from) stay.
// A running program cannot delete its own folder, so the launcher copies itself to the temp folder and the copy,
// started with --uninstall <folder>, shows the installer's window and does the work.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Threading;
using Microsoft.Win32;

static class Uninstaller
{
    const string AppsKey = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\";

    static string KeyName(string root) =>
        "MGSTT21-" + Path.GetFullPath(root).TrimEnd('\\').ToLowerInvariant().GetHashCode().ToString("X8");

    // Installed apps entry (per user, no administrator): Uninstall there runs MGSTT.exe --uninstall
    public static void Register(string root, Installed a)
    {
        try
        {
            using var k = Registry.CurrentUser.CreateSubKey(AppsKey + KeyName(root));
            if (k == null) return;
            string exe = Path.Combine(root, "MGSTT.exe"), ico = Path.Combine(root, "mgstt.ico");
            k.SetValue("DisplayName", "MGSTT 2.1 - The Twin Snakes (" + a.region + ")");
            k.SetValue("DisplayVersion", Updater.InstalledVersion(root));
            k.SetValue("Publisher", "Rickubik");
            k.SetValue("InstallLocation", root);
            k.SetValue("DisplayIcon", File.Exists(ico) ? ico : exe);
            k.SetValue("UninstallString", "\"" + exe + "\" --uninstall");
            k.SetValue("NoModify", 1, RegistryValueKind.DWord);
            k.SetValue("NoRepair", 1, RegistryValueKind.DWord);
            k.SetValue("URLInfoAbout", Report.Repo);
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
    }

    public static bool Registered(string root)
    {
        try
        {
            using var k = Registry.CurrentUser.OpenSubKey(AppsKey + KeyName(root));
            return k != null;
        }
        catch
        {
            return false;
        }
    }

    static void Unregister(string root)
    {
        try
        {
            Registry.CurrentUser.DeleteSubKeyTree(AppsKey + KeyName(root), false);
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
    }

    // started from inside the folder (the launcher's button, Installed apps): the copy in temp does it
    public static void StartFromTemp(string root)
    {
        string dir = Path.Combine(Path.GetTempPath(), "MGSTT-uninstall");
        Directory.CreateDirectory(dir);
        string me = Assembly.GetExecutingAssembly().Location, copy = Path.Combine(dir, "MGSTT.exe");
        File.Copy(me, copy, true);
        string res = Path.Combine(Path.GetDirectoryName(me), LauncherArt.FileName);
        if (File.Exists(res)) File.Copy(res, Path.Combine(dir, LauncherArt.FileName), true);
        Process.Start(new ProcessStartInfo(copy, "--uninstall \"" + Path.GetFullPath(root).TrimEnd('\\') +
                                                     "\"") { WorkingDirectory = dir, UseShellExecute = false });
    }

    // an MGSTT 2.1 installation, a damaged one too (a missing file must not stop its removal): its installation.json
    public static Installed Check(string root)
    {
        var a = Core.Read<Installed>(Core.Safe(root, "installation.json"));
        if (a == null || a.version != "2.1" || !Core.Regions.Contains(a.region) || string.IsNullOrEmpty(a.profile))
            throw Err.E(206, Lang.S("Instalação inválida"));
        return a;
    }

    public static bool InsideRoot(string root)
    {
        string me = Path.GetFullPath(Assembly.GetExecutingAssembly().Location);
        return me.StartsWith(Path.GetFullPath(root).TrimEnd('\\') + "\\", StringComparison.OrdinalIgnoreCase);
    }

    // the folder's size (shown before) and the game running from it (refused while it runs)
    public static long Size(string root)
    {
        long n = 0;
        foreach (var f in Files(root)) try
            {
                n += new FileInfo(f).Length;
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
        return n;
    }

    public static bool GameRunning(string root)
    {
        string bin = Path.Combine(Path.GetFullPath(root), "bin") + "\\";
        foreach (var p in Process.GetProcessesByName("MGSTT"))
        {
            try
            {
                if (p.Id != Process.GetCurrentProcess().Id &&
                    p.MainModule.FileName.StartsWith(bin, StringComparison.OrdinalIgnoreCase))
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
        return false;
    }

    // every file under the folder, never following a link out of it
    static IEnumerable<string> Files(string dir)
    {
        var stack = new Stack<string>();
        stack.Push(dir);
        while (stack.Count > 0)
        {
            string d = stack.Pop();
            string[] files = Array.Empty<string>(), dirs = Array.Empty<string>();
            try
            {
                files = Directory.GetFiles(d);
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
            try
            {
                dirs = Directory.GetDirectories(d);
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
            foreach (var f in files) yield return f;
            foreach (var s in dirs)
                if ((File.GetAttributes(s) & FileAttributes.ReparsePoint) == 0) stack.Push(s);
        }
    }

    public static string SavesCopyDir() =>
        Environment.GetEnvironmentVariable("MGSTT_SAVES_COPY_DIR") is string t && t.Length > 0
            ? t
            : Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), "MGSTT 2.1 saves");

    // the work: saves kept (optional), shortcuts, the Installed apps entry, then the folder, file by file
    public static string Run(string root, bool keepSaves, Progress pr, CancellationToken ct)
    {
        root = Path.GetFullPath(root).TrimEnd('\\');
        var a = Check(root);  // (only a folder holding an MGSTT 2.1 installation is ever removed)
        if (GameRunning(root)) throw Err.E(207, Lang.S("Feche o jogo antes de desinstalar."));
        string kept = null;
        string saves = Core.Safe(root, a.profile + "\\saves");
        if (keepSaves && Directory.Exists(saves) && Directory.EnumerateFileSystemEntries(saves).Any())
        {
            kept = Path.Combine(SavesCopyDir(), DateTime.Now.ToString("yyyy-MM-dd_HH-mm"));
            foreach (var f in Files(saves))
            {
                string to = Path.Combine(kept, f.Substring(saves.Length).TrimStart('\\'));
                Directory.CreateDirectory(Path.GetDirectoryName(to));
                File.Copy(f, to, true);
                File.SetAttributes(to, FileAttributes.Normal);  // (shown, writable: a hidden card from 2.1.0-2.1.2 too)
            }
        }
        foreach (var lnk in new[] { Core.ShortcutName, Core.DirectShortcutName })
        {
            string p = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), lnk);
            try
            {
                if (File.Exists(p) && ShortcutTarget(p).StartsWith(root + "\\", StringComparison.OrdinalIgnoreCase))
                    File.Delete(p);
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
        }
        Unregister(root);
        var all = Files(root).ToList();
        pr.Total = Math.Max(1, all.Count);
        pr.Done = 0;
        foreach (var f in all)
        {
            ct.ThrowIfCancellationRequested();
            try
            {
                File.SetAttributes(f, FileAttributes.Normal);
                File.Delete(f);
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
            Interlocked.Increment(ref pr.Done);
        }
        RemoveDirs(root);
        return kept;
    }

    // folders deepest first; a link (junction) is removed itself, never what it points to
    static void RemoveDirs(string dir)
    {
        foreach (var s in Directory.GetDirectories(dir))
        {
            try
            {
                if ((File.GetAttributes(s) & FileAttributes.ReparsePoint) != 0)
                    Directory.Delete(s, false);
                else
                    RemoveDirs(s);
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
        }
        try
        {
            File.SetAttributes(dir, FileAttributes.Directory);
            Directory.Delete(dir, false);
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
    }

    static string ShortcutTarget(string lnk)
    {
        var t = Type.GetTypeFromProgID("WScript.Shell");
        object sh = Activator.CreateInstance(t);
        object s = t.InvokeMember("CreateShortcut", BindingFlags.InvokeMethod, null, sh, new object[] { lnk });
        return Path.GetFullPath(
            (string)s.GetType().InvokeMember("TargetPath", BindingFlags.GetProperty, null, s, null));
    }
}
