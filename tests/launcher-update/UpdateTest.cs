// The updater over a bad connection: a local server that cuts every answer short, one that gives no resume, one that is
// gone for a while, a file that arrives different, and a later try that goes on with what the first one left. Then the
// files changing places: one in use, a folder that cannot be written, a full disk, and the launcher ended halfway.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Net;
using System.Net.Sockets;
using System.Security.AccessControl;
using System.Security.Cryptography;
using System.Security.Principal;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;

class UpdateTest
{
    static int checks;
    static void Is(bool ok, string what)
    {
        if (!ok) throw new Exception("failed: " + what);
        checks++;
    }

    static int Main(string[] args)
    {
        string root = args[0];
        if (args.Length > 1) return EndedHalfway(root, args[1], int.Parse(args[2]));
        foreach (string d in new[] { "bin", "Discs", "Data\\Config", "Profile" })
            Directory.CreateDirectory(Path.Combine(root, d));
        foreach (string f in new[] { "bin\\MGSTT.exe", "Discs\\1.iso", "Discs\\2.iso",
                                     "Data\\Config\\gamecontrollerdb.saved.txt", "Profile\\settings.ini" })
            File.WriteAllText(Path.Combine(root, f), "old");
        File.WriteAllText(
            Path.Combine(root, "installation.json"),
            "{\"version\":\"2.1\",\"region\":\"USA\",\"exe\":\"bin/MGSTT.exe\",\"disc1\":\"Discs\\\\1.iso\"," +
                "\"disc2\":\"Discs\\\\2.iso\",\"profile\":\"Profile\"}");
        var inst = Core.VerifyLayout(root);
        string game = Path.Combine(root, "bin", "MGSTT.exe"),
               staged = Path.Combine(root, "update", "staging", "bin", "MGSTT.exe");
        var data = new byte[3000000];
        new Random(7).NextBytes(data);
        Updater.RetryWait = 5;

        UpdateManifest M(string v, LocalServer s, string sha = null) => new UpdateManifest {
            version = v,
            files = new List<UpdateFile> { new UpdateFile { path = "bin/MGSTT.exe", bytes = data.Length,
                                                            sha256 = sha ?? Hash.Of(data), url = s.Url + "/file" } }
        };
        using (var s = new LocalServer { Data = data })
        {
            Is(Updater.Apply(root, inst, M("9.0.0", s), null) != null && s.Asked == 0, "plain http is refused");
            Environment.SetEnvironmentVariable("MGSTT_UPDATE_ALLOW_FILE", "1");
            // cut after every 700 KB: five answers, each going on from where the last one stopped
            s.Cut = 700000;
            double last = 0;
            bool back = false;
            string e = Updater.Apply(root, inst, M("9.0.1", s),
                                     (p, t) =>
                                     {
                                         if (p < last) back = true;
                                         last = p;
                                     });
            Is(e == null && File.ReadAllBytes(game).SequenceEqual(data), "updated through five cuts: " + e);
            Is(s.From.Count == 5 && s.Sent == data.Length && s.From.Last() == 2800000, "no byte asked for twice");
            Is(!back, "the bar never goes back");
            Is(Updater.InstalledVersion(root) == "9.0.1", "the new version is kept");

            // no resume on the other side: from the start, and whole
            File.WriteAllText(game, "old");
            s.Ranges = false;
            s.Cut = 0;
            Directory.CreateDirectory(Path.GetDirectoryName(staged));
            File.WriteAllBytes(staged, data.Take(1000).ToArray());
            File.WriteAllText(Path.Combine(root, "update", "staging-version"), "9.0.2");
            Is(Updater.Apply(root, inst, M("9.0.2", s), null) == null && File.ReadAllBytes(game).SequenceEqual(data),
               "no resume");

            // the network gone for good: nothing installed is touched, and what arrived stays for the next try
            File.WriteAllText(game, "old");
            s.Ranges = true;
            s.Cut = 1200000;
            int asked = 0;
            e = Updater.Apply(root, inst, M("9.0.3", s),
                              (p, t) =>
                              {
                                  if (++asked > 1) s.Dead = true;
                              });
            Is(e != null && e.Contains("E903") && File.ReadAllText(game) == "old", "without a network: " + e);
            long left = new FileInfo(staged).Length;
            Is(left > 0 && left < data.Length, "the part is kept");
            s.Dead = false;
            s.Cut = 0;
            s.From.Clear();
            Is(Updater.Apply(root, inst, M("9.0.3", s), null) == null && s.From.Single() == left,
               "the next try goes on from there");
            Is(File.ReadAllBytes(game).SequenceEqual(data), "and ends whole");

            // a part of another version is not used; a file that arrives different is refused, and nothing changes
            File.WriteAllText(game, "old");
            Directory.CreateDirectory(Path.GetDirectoryName(staged));
            File.WriteAllBytes(staged, new byte[5000]);
            s.From.Clear();
            e = Updater.Apply(root, inst, M("9.0.4", s, new string('0', 64)), null);
            Is(e != null && s.From.All(f => f == 0) && File.ReadAllText(game) == "old", "a different file is refused");
            Is(!File.Exists(staged), "and not kept");

            // a list that names a file of the player's own: refused before anything is asked for
            foreach (string own in new[] { "Profile/settings.ini", "profile\\saves\\GGSEA4_A.raw", "Discs/1.iso",
                                           "update/staging-version" })
            {
                var bad = M("9.0.5", s);
                bad.files.Add(
                    new UpdateFile { path = own, bytes = data.Length, sha256 = Hash.Of(data), url = s.Url + "/file" });
                s.Asked = 0;
                e = Updater.Apply(root, inst, bad, null);
                Is(e != null && s.Asked == 0 && File.ReadAllText(game) == "old" &&
                       File.ReadAllText(Path.Combine(root, "Profile", "settings.ini")) == "old",
                   "a list that changes " + own + " is refused");
            }

            // a processor without AVX2: its module is offered with the latest version installed, fetched by it alone, and
            // once it is there nothing is offered; the others never see it
            string module = Path.Combine(root, "bin", "mgstt_GGSEA4_base.dll"),
                   list = Path.Combine(root, "manifest.json");
            var m = M("9.0.3", s);
            File.WriteAllBytes(game, data);
            m.filesNoAvx2 =
                new List<UpdateFile> { new UpdateFile { path = "bin/mgstt_GGSEA4_base.dll", bytes = data.Length,
                                                        sha256 = Hash.Of(data), url = s.Url + "/file", region = "USA" },
                                       new UpdateFile { path = "bin/mgstt_GGSPA4_base.dll", bytes = data.Length,
                                                        sha256 = Hash.Of(data), url = s.Url + "/file",
                                                        region = "PAL" } };
            File.WriteAllText(list, Core.Json.Serialize(m));
            Environment.SetEnvironmentVariable("MGSTT_UPDATE_URL", new Uri(Path.GetFullPath(list)).AbsoluteUri);
            s.Asked = 0;
            if (!Updater.NoAvx2)
                Is(Updater.CheckAsync(root, true).Result == null && Updater.Apply(root, inst, m, null) == null &&
                       s.Asked == 0 && !File.Exists(module),
                   "not for a processor with AVX2");
            Environment.SetEnvironmentVariable("MGSTT_NO_AVX2", "1");
            var offered = Updater.CheckAsync(root).Result;
            Is(offered != null && Updater.InstalledVersion(root) == "9.0.3", "offered without waiting");
            Is(Updater.Apply(root, inst, offered, null) == null && s.Asked == 1 &&
                   File.ReadAllBytes(module).SequenceEqual(data),
               "this edition's module, and only it");
            Is(!File.Exists(Path.Combine(root, "bin", "mgstt_GGSPA4_base.dll")), "not another edition's");
            Is(Updater.CheckAsync(root, true).Result == null, "nothing more to offer");

            // a file of the version installed that is gone (an antivirus took it): offered again, and only it is fetched
            m.files.Add(new UpdateFile { path = "bin/tools/zstd.exe", bytes = data.Length, sha256 = Hash.Of(data),
                                         url = s.Url + "/file" });
            m.files.Add(new UpdateFile { path = "bin/other.dll", bytes = data.Length, sha256 = Hash.Of(data),
                                         url = s.Url + "/file", region = "PAL" });
            File.WriteAllText(list, Core.Json.Serialize(m));
            string tool = Path.Combine(root, "bin", "tools", "zstd.exe");
            s.Asked = 0;
            offered = Updater.CheckAsync(root, true).Result;
            Is(offered != null && Updater.Apply(root, inst, offered, null) == null && s.Asked == 1 &&
                   File.ReadAllBytes(tool).SequenceEqual(data),
               "a file that is gone comes back");
            Is(Updater.CheckAsync(root, true).Result == null && Updater.InstalledVersion(root) == "9.0.3",
               "once it is there nothing is offered");
            ChangingPlaces(root, inst, s);
        }
        Console.WriteLine(
            "PASS: " + checks +
            " checks: cuts, no resume, no network, next try, different file, a player's own file, a file that is gone, files in " +
            "use, no permission, a full disk, ended halfway");
        return 0;
    }

    // the launcher as another process, that ends as with the power gone once the n-th file is in its place
    static int EndedHalfway(string root, string list, int n)
    {
        Updater.Apply(root, Core.VerifyLayout(root), Core.Read<UpdateManifest>(list),
                      (p, t) =>
                      {
                          if (t.StartsWith("Instalando") && --n == 0) Process.GetCurrentProcess().Kill();
                      });
        return 0;
    }

    static readonly string[] Three = { "bin/one.dll", "bin/new/two.dll", "bin/three.dll" };

    static void ChangingPlaces(string root, Installed inst, LocalServer s)
    {
        string At(string p) => Path.Combine(root, p.Replace('/', '\\'));
        string marker = At("update/recovery-required"), list = At("list.json");
        var data = s.Data;
        int version = 0;
        // "one" and "three" are there from before, "two" is new
        UpdateManifest Begin()
        {
            if (File.Exists(At(Three[1]))) File.Delete(At(Three[1]));
            File.WriteAllText(At(Three[0]), "old one");
            File.WriteAllText(At(Three[2]), "old three");
            s.Asked = 0;
            var m = new UpdateManifest { version = "10.0." + ++version,
                                         files = Three
                                                     .Select(p => new UpdateFile { path = p, bytes = data.Length,
                                                                                   sha256 = Hash.Of(data),
                                                                                   url = s.Url + "/file" })
                                                     .ToList() };
            File.WriteAllText(list, Core.Json.Serialize(m));
            return m;
        }
        bool Before() => File.ReadAllText(At(Three[0])) == "old one" && !File.Exists(At(Three[1])) &&
                         File.ReadAllText(At(Three[2])) == "old three";
        bool After() => Three.All(p => File.Exists(At(p)) && File.ReadAllBytes(At(p)).SequenceEqual(data));
        string was = Updater.InstalledVersion(root);

        // the last file in use: the two before it go back, and the next try downloads nothing again
        var three = Begin();
        string e;
        using (new FileStream(At(Three[2]), FileMode.Open, FileAccess.Read, FileShare.Read)) e =
            Updater.Apply(root, inst, three, null);
        Is(e != null && e.Contains("E905") && Before() && !File.Exists(marker), "a file in use: all as before: " + e);
        Is(Updater.InstalledVersion(root) == was && s.Asked == 3, "and the version too");
        Is(Updater.Apply(root, inst, three, null) == null && After() && s.Asked == 3,
           "then, with it free, no download");
        Is(Updater.InstalledVersion(root) == three.version, "and it is the new version");

        // a folder that cannot be written
        three = Begin();
        was = Updater.InstalledVersion(root);
        var folder = new DirectoryInfo(At("bin"));
        var rule = new FileSystemAccessRule(WindowsIdentity.GetCurrent().User,
                                            FileSystemRights.Write | FileSystemRights.Delete |
                                                FileSystemRights.DeleteSubdirectoriesAndFiles,
                                            InheritanceFlags.ContainerInherit | InheritanceFlags.ObjectInherit,
                                            PropagationFlags.None, AccessControlType.Deny);
        var rules = folder.GetAccessControl();
        rules.AddAccessRule(rule);
        folder.SetAccessControl(rules);
        try
        {
            e = Updater.Apply(root, inst, three, null);
        }
        finally
        {
            rules.RemoveAccessRule(rule);
            folder.SetAccessControl(rules);
        }
        Is(e != null && e.Contains("E901") && Before() && Updater.InstalledVersion(root) == was, "no permission: " + e);
        Is(!File.Exists(marker), "and nothing is left to put back");

        // a full disk is told at once, as it is: not six tries as for the network
        three = Begin();
        Directory.Delete(At("update/staging"), true);
        e = Updater.Apply(root, inst, three,
                          (p, t) =>
                          { throw new IOException("full", unchecked((int)0x80070070)); });
        Is(e != null && e.Contains("E907") && s.Asked == 1 && Before(), "a full disk: " + e);

        // ended halfway: after each file, and with one out and none in its place yet
        string self = Process.GetCurrentProcess().MainModule.FileName;
        for (int n = 1; n <= 5; n++)
        {
            three = Begin();
            was = Updater.InstalledVersion(root);
            using (var p = Process.Start(new ProcessStartInfo(self, "\"" + root + "\" \"" + list + "\" " +
                                                                        Math.Min(n, 3)) { UseShellExecute = false }))
                p.WaitForExit();
            Is(File.Exists(marker) && !Before() && Updater.InstalledVersion(root) == was, "ended after file " + n);
            if (n == 4) File.Move(At(Three[2]), At("update/staging/" + Three[2]));  // (the last one never got there)
            if (n == 5)
            {
                // (as a launcher up to 2.1.14 left it: no list)
                File.WriteAllText(marker, "Update in progress. Preserve backup.");
                File.Move(At(Three[2]), At("update/staging/" + Three[2]));
            }
            using (new FileStream(marker, FileMode.Open, FileAccess.Write, FileShare.None))
                Is(!Updater.Recover(root) && Updater.Apply(root, inst, three, null) != null && !Before(),
                   "another launcher is at it: nothing is touched");
            Is(Updater.Recover(root) && !File.Exists(marker), "the next start sees to it");
            if (n == 3)
                Is(After() && Updater.InstalledVersion(root) == three.version, "every file was in its place: it ends");
            else
            {
                if (n == 5) File.Delete(At(Three[1]));  // (new, and in no list: it stays, unused)
                Is(Before() && Updater.InstalledVersion(root) == was, "all as before, after " + n);
                Is(Updater.Apply(root, inst, three, null) == null && After(), "and the next try does it");
            }
        }

        // no network at all: nothing to offer, and no error
        int port;
        using (var other = new LocalServer()) port = new Uri(other.Url).Port;
        Environment.SetEnvironmentVariable("MGSTT_UPDATE_URL", "http://127.0.0.1:" + port + "/none");
        Is(Updater.CheckAsync(root, true).Result == null, "without a network nothing is offered");
    }
}
