using System;
using System.IO;
using System.Threading;
class SecurityTest
{
    static int count;
    static void Reject(Action a)
    {
        try
        {
            a();
        }
        catch
        {
            count++;
            return;
        }
        throw new Exception("Expected rejection");
    }
    static int Main()
    {
        string root = Path.Combine(Path.GetTempPath(), Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        try
        {
            DataPacks.RequireHttps("https://example.com/packs");
            Reject(() => DataPacks.RequireHttps("http://example.com/packs"));
            Reject(() => DataPacks.RequireHttps("https://user:pass@example.com/packs"));
            Reject(() => DataPacks.RequireHttps("file:///C:/test"));
            foreach (string n in new[] { "..", "../outside", "a/b", "a\\b", "C:\\outside", "a:stream", "a.", "a " })
                Reject(() => DataPacks.SafePart(root, n));
            if (DataPacks.SafePart(root, "pack.001.rkz") != Path.Combine(root, "pack.001.rkz")) return 2;
            foreach (string n in new[] { "NUL.txt", "COM1.bin", "LPT9", "CON", "nested/../outside", "dir//file",
                                         "dir/a.", "dir/a ", "a:stream" })
                Reject(() => Core.Safe(root, n));
            if (Core.Safe(root, "dir/file.bin") != Path.Combine(root, "dir", "file.bin")) return 6;
            // a folder too long for the files to come is known before anything is copied
            string folder = "C:\\" + new string('x', 97), dir = new string('d', 133);
            if (!Core.Fits(folder, new[] { new string('f', 146), dir + "/f", dir + "\\f" }) ||
                Core.Fits(folder, new[] { "a", new string('f', 147) }) || Core.Fits(folder, new[] { dir + "dd/f" }) ||
                Core.Fits(folder, new[] { dir + "dd\\f" }))
                return 10;
            string report =
                Report.Build(new string[0], "C:\\Users\\PrivateName\\secret.iso", 205, null, CancellationToken.None);
            if (report.Contains("PrivateName") || report.Contains("secret.iso")) return 3;
            // the game's report: no folders, names, accounts or tokens, in UTF-8 or in the system's code page
            string log =
                "exe C:\\Users\\Joao Silva\\My Games\\MGSTT\\bin\\MGSTT.exe (file) --data D:\\Priv ate\\Profile\\ " +
                "\"E:/Secret Place/Disc 1.iso\" \\\\SERVER\\share\\x.iso cwd C:\\Users\\Joao Silva; on JOAO-PC " +
                "mail joao@example.com ra_token=abcDEF123 driver 32.0.16 hash 9dfcc5\n" +
                "[00:00:01.000] [    1.000 session] exit 3 after 0:00:01";
            string clean = GameReport.Clean(log, new[] { "Joao Silva", "JOAO-PC" });
            foreach (string secret in new[] { "Joao", "JOAO", "My Games", "Priv ate", "Secret Place", "SERVER", "share",
                                              "example.com", "abcDEF123", "C:\\", "D:\\", "E:/" })
                if (clean.Contains(secret)) throw new Exception("left in the report: " + secret + " | " + clean);
            foreach (string kept in new[] { "MGSTT.exe", "Disc 1.iso", "x.iso", "driver 32.0.16", "hash 9dfcc5" })
                if (!clean.Contains(kept)) throw new Exception("lost from the report: " + kept + " | " + clean);
            var one = System.Text.Encoding.GetEncoding(28591);
            foreach (var enc in new[] { System.Text.Encoding.UTF8, System.Text.Encoding.Default })
                if (GameReport.Clean(one.GetString(enc.GetBytes("user Jos\u00e9 here")), new[] { "Jos\u00e9" }) !=
                    "user <user> here")
                    return 7;
            string ini = GameReport.CleanSettings(
                "# C:\\x\ndisc_path=C:\\a\\b.iso\nra_user=someone\nra_token=t0ken\nmsaa=4\nra_x=\n", new string[0]);
            if (ini.Contains("someone") || ini.Contains("t0ken") || ini.Contains("b.iso") || !ini.Contains("msaa=4"))
                return 8;
            if (GameReport.ExitOf(log) != 3 || GameReport.ExitOf("[x] [ 1.0 gfx ] FATAL") != null) return 9;
            // the version the updater compares against is the one the program is built as
            Version built = typeof(Updater).Assembly.GetName().Version;
            if (Updater.CurrentVersion != built.Major + "." + built.Minor + "." + built.Build) return 4;
            Directory.CreateDirectory(Path.Combine(root, "update"));
            // (the last update stopped halfway, and what it saved cannot go back yet: nothing new is begun)
            string marker = Path.Combine(root, "update", "recovery-required"),
                   saved = Path.Combine(root, "update", "backup", "a.txt");
            Directory.CreateDirectory(Path.GetDirectoryName(saved));
            File.WriteAllText(marker, "test");
            using (var held = new FileStream(saved, FileMode.Create, FileAccess.Write,
                                             FileShare.None)) if (Updater.Apply(root, null, null, null) == null ||
                                                                  !File.Exists(marker)) return 5;
            Console.WriteLine(
                "PASS: " + count +
                " rejection cases, valid paths, report privacy (install and game), version, recovery guard");
            return 0;
        }
        finally
        {
            Directory.Delete(root, true);
        }
    }
}