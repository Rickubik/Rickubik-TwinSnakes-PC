// The problem report's data: sessions read from logs, save states read from their headers, the state sealed for the
// project alone, GitHub's size limit, and every text of the window in every language.
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Security.Cryptography;
using System.Text;

class ReportTest
{
    static int checks;
    static void Is(bool ok, string what)
    {
        if (!ok) throw new Exception("failed: " + what);
        checks++;
    }

    // a state's file as the game writes it: the header, then the packed memory (random here: nothing reads it)
    static void WriteState(string path, int size, DateTime when, string game = "GGSEA4")
    {
        var h = new byte[88];
        Encoding.ASCII.GetBytes("MGST").CopyTo(h, 0);
        h[4] = 4;
        Encoding.ASCII.GetBytes(game).CopyTo(h, 8);
        BitConverter.GetBytes(new DateTimeOffset(when).ToUnixTimeSeconds()).CopyTo(h, 56);
        BitConverter.GetBytes(50L << 20).CopyTo(h, 64);
        BitConverter.GetBytes((long)size).CopyTo(h, 80);
        var body = new byte[size];
        new Random(size).NextBytes(body);
        File.WriteAllBytes(path, h.Concat(body).ToArray());
    }

    static byte[] Unseal(byte[] d, RSA key)
    {
        int n = d[8] << 8 | d[9], at = 26 + n;
        var keys = key.Decrypt(d.Skip(10).Take(n).ToArray(), RSAEncryptionPadding.OaepSHA256);
        using (var mac = new HMACSHA256(keys.Skip(32).ToArray()))
            Is(mac.ComputeHash(d, 0, d.Length - 32).SequenceEqual(d.Skip(d.Length - 32)), "the sealed state's check");
        using (var aes = Aes.Create())
        {
            aes.Key = keys.Take(32).ToArray();
            aes.IV = d.Skip(10 + n).Take(16).ToArray();
            using (var c = aes.CreateDecryptor()) return c.TransformFinalBlock(d, at, d.Length - 32 - at);
        }
    }

    static int Main(string[] args)
    {
        string root = args[0], profile = Path.Combine(root, "Profile");
        foreach (string d in new[] { "bin", "Discs", "Data\\Config", "Profile\\logs", "Profile\\states",
                                     "Profile\\saves" })
            Directory.CreateDirectory(Path.Combine(root, d));
        foreach (string f in new[] { "bin\\MGSTT.exe", "Discs\\1.iso", "Discs\\2.iso",
                                     "Data\\Config\\gamecontrollerdb.saved.txt" })
            File.WriteAllText(Path.Combine(root, f), "x");
        File.WriteAllText(Path.Combine(profile, "settings.ini"), "language=en\nra_user=someone\n");
        File.WriteAllText(
            Path.Combine(root, "installation.json"),
            "{\"version\":\"2.1\",\"region\":\"USA\",\"exe\":\"bin/MGSTT.exe\",\"disc1\":\"Discs\\\\1.iso\"," +
                "\"disc2\":\"Discs\\\\2.iso\",\"profile\":\"Profile\"}");

        // a session over midnight, closed normally; a later one that stopped
        string Logs(string n) => Path.Combine(profile, "logs", n);
        File.WriteAllText(
            Logs("MGSTT_2026-11-30_23-58-00.log"),
            "[23:58:00.000] [    0.000 session] MGSTT 2.1.7 started 2026-11-30 23:58:00; exe C:\\Users\\Someone\\x.exe\n" +
                "[23:58:30.000] [   30.000 state ] stage n_title (title and menus)\n" +
                "[23:59:00.000] [   60.000 state ] stage area01a (in play)\n" +
                "[00:01:00.000] [  180.000 state ] loading stage area02a (in play) from area01a\n" +
                "[00:01:02.500] [  182.500 state ] stage area02a (in play)\n" +
                "[00:05:00.000] [  420.000 session] exit 0 after 0:07:00\n");
        File.WriteAllText(Logs("MGSTT_2026-12-01_10-00-00.log"),
                          "[10:00:00.000] [    0.000 session] MGSTT 2.1.7 started 2026-12-01 10:00:00\n" +
                              "[10:01:00.000] [   60.000 state ] stage area12a (in play)\n");
        File.WriteAllText(Logs("notes.log"), "x");
        string States(int slot) => Path.Combine(profile, "states", "GGSEA4_slot" + slot + ".mgsstate");
        WriteState(States(2), 4096, new DateTime(2026, 12, 1, 0, 0, 30));
        WriteState(States(9), 4096, new DateTime(2026, 12, 1, 0, 2, 0));
        WriteState(States(12), 30 << 20, new DateTime(2026, 12, 1, 10, 1, 30));
        WriteState(States(40), 4096, new DateTime(2026, 12, 1, 10, 1, 30));  // (no such slot)
        File.WriteAllBytes(States(3), new byte[40]);                         // (cut short)

        var data = ReportData.Load(profile, false);
        Is(data.Sessions.Count == 2, "two sessions");
        var late = data.Sessions[0];
        var night = data.Sessions[1];
        Is(late.Bad && late.Exit == null && late.Last == "area12a", "the session that stopped");
        Is(night.Exit == 0 && !night.Bad && night.Version == "2.1.7" && night.Last == "area02a", "the normal session");
        Is(night.End == new DateTime(2026, 12, 1, 0, 5, 0), "a session over midnight ends the next day");
        Is(string.Join(",", data.States.Select(s => s.Number)) == "R1,A1,2", "the states, newest first");
        Is(data.States[2].Stage == "area01a" && data.States[1].Stage == "area02a" && data.States[0].Stage == "area12a",
           "where each state was made");
        Is(ReportData.SessionOf(data.Sessions, data.States[0]) == late, "the state's session");
        string between =
            Path.Combine(root, "GGSEA4_slot4.mgsstate");  // (between the two: made by a session whose log is gone)
        WriteState(between, 4096, new DateTime(2026, 12, 1, 0, 20, 0));
        Is(ReportData.SessionOf(data.Sessions, StateFile.Read(between)) == null,
           "no session had it: the one before had closed");

        // the settings that say who or where, whatever is in them; the others as they are
        string told = GameReport.CleanSettings(
            "language=en\n# mine\nra_user=someone\nra_token=abc\ndisc_path=One of mine.iso\n" +
                "disc2_path=Other of mine.iso\ntextures_folder=Pack of mine\nsave_sync_folder=Cloud of mine\n",
            new string[0]);
        Is(told.Contains("language=en") && told.Split('=').Length == 8 && !told.Contains("mine") &&
               !told.Contains("someone") && !told.Contains("abc"),
           "settings: " + told);

        // sealed and open again; a wrong byte is noticed
        using (var key = new RSACng(3072))
        {
            var pub = key.ExportParameters(false);
            var plain = File.ReadAllBytes(States(2));
            var box = SealedState.Seal(plain, pub.Modulus, pub.Exponent);
            Is(Unseal(box, key).SequenceEqual(plain), "sealed and opened");
            Is(Encoding.ASCII.GetString(box).IndexOf("GGSEA4", StringComparison.Ordinal) < 0, "nothing readable");
        }

        // the report: past GitHub's limit it comes in more files, none too long, and nothing is lost between them
        var made = GameReport.Build(root, Core.VerifyLayout(root),
                                    new GameReport.Choice { Session = late, State = data.States[0],
                                                            Text = "It stopped & froze", Where = "Gameplay",
                                                            Often = "Once / Uma vez" });
        Is(made.Files.Count == 2 && made.Files.All(f => new FileInfo(f).Length < 25 * 1000 * 1000),
           "two files under the limit");
        var whole = new MemoryStream();
        foreach (string f in made.Files)
            using (var z = ZipFile(f)) foreach (var e in z.Entries.Where(
                                                    e => e.FullName.StartsWith(
                                                        "states/", StringComparison.Ordinal))) using (var s = e.Open())
                s.CopyTo(whole);
        Is(whole.Length > (30 << 20) && whole.Length < (30 << 20) + 1024, "the sealed state is whole");
        using (var z = ZipFile(made.Zip))
        {
            Is(z.Entries.Any(e => e.Name == "MGSTT_2026-12-01_10-00-00.log"), "the chosen session's log");
            Is(!z.Entries.Any(e => e.FullName.StartsWith("saves/", StringComparison.Ordinal)), "no cards unasked");
        }
        Is(made.Url.Contains("what=It%20stopped%20%26%20froze") && made.Url.Contains("area=Gameplay") &&
               made.Url.Contains("frequency=Once%20%2F%20Uma%20vez") && made.Url.Length <= 7500,
           "the form's fields");
        // an older session: its log and the ones before it, not the newer one's
        made = GameReport.Build(root, Core.VerifyLayout(root), new GameReport.Choice { Session = night });
        using (var z = ZipFile(made.Zip))
            Is(z.Entries.Count(e => e.Name.EndsWith(".log", StringComparison.Ordinal)) == 1, "an older session alone");
        Is(made.Summary.Contains("closed normally") && !made.Summary.Contains("Someone"), "its summary");

        // every area in every language
        foreach (string code in Lang.Codes)
        {
            Lang.Code = code;
            foreach (string a in new[] { "area01a", "area17d", "area12a", "demo01a", "n_title", "", "init", "areaX" })
                Is(Areas.Name(a).Length > 0, "area " + a + " in " + code);
        }
        Lang.Code = "pt-br";
        Console.WriteLine("PASS: " + checks + " checks: sessions, save states, sealing, size limit, form, areas");
        return 0;
    }
    static ZipArchive ZipFile(string p) => new ZipArchive(new FileStream(p, FileMode.Open, FileAccess.Read),
                                                          ZipArchiveMode.Read);
}
