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
            string report =
                Report.Build(new string[0], "C:\\Users\\PrivateName\\secret.iso", 205, null, CancellationToken.None);
            if (report.Contains("PrivateName") || report.Contains("secret.iso")) return 3;
            // the version the updater compares against is the one the program is built as
            Version built = typeof(Updater).Assembly.GetName().Version;
            if (Updater.CurrentVersion != built.Major + "." + built.Minor + "." + built.Build) return 4;
            Directory.CreateDirectory(Path.Combine(root, "update"));
            string marker = Path.Combine(root, "update", "recovery-required");
            File.WriteAllText(marker, "test");
            if (Updater.Apply(root, null, null, null) == null || !File.Exists(marker)) return 5;
            Console.WriteLine("PASS: " + count +
                              " rejection cases, valid paths, report privacy, version, recovery guard");
            return 0;
        }
        finally
        {
            Directory.Delete(root, true);
        }
    }
}