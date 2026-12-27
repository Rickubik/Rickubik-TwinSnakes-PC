// The updater over a bad connection: a local server that cuts every answer short, one that gives no resume, one that is
// gone for a while, a file that arrives different, and a later try that goes on with what the first one left.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Net;
using System.Net.Sockets;
using System.Security.Cryptography;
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

    // one answer per connection; Cut: bytes sent before the line drops (0: all); Ranges: whether it resumes
    sealed class Server : IDisposable
    {
        readonly TcpListener l = new TcpListener(IPAddress.Loopback, 0);
        public byte[] Data;
        public int Cut;
        public bool Ranges = true, Dead;
        public int Sent, Asked;
        public readonly List<long> From = new List<long>();
        public string Url => "http://127.0.0.1:" + ((IPEndPoint)l.LocalEndpoint).Port + "/file";
        public Server()
        {
            l.Start();
            new Thread(() =>
                       {
                           try
                           {
                               for (;;) Answer(l.AcceptTcpClient());
                           }
                           catch (SocketException)
                           {
                           }  // (stopped)
                           catch (ObjectDisposedException)
                           {
                           }
                       }) { IsBackground = true }
                .Start();
        }
        void Answer(TcpClient c)
        {
            using (c)
                try
                {
                    var s = c.GetStream();
                    var sb = new StringBuilder();
                    for (int b; !sb.ToString().EndsWith("\r\n\r\n", StringComparison.Ordinal) && (b = s.ReadByte()) >= 0;)
                        sb.Append((char)b);
                    Asked++;
                    if (Dead) return;
                    var m = Regex.Match(sb.ToString(), @"Range: bytes=(\d+)-");
                    long from = m.Success && Ranges ? long.Parse(m.Groups[1].Value) : 0;
                    From.Add(from);
                    string h = (from > 0 ? "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + from + "-" +
                                               (Data.Length - 1) + "/" + Data.Length
                                         : "HTTP/1.1 200 OK") +
                               "\r\nContent-Length: " + (Data.Length - from) + "\r\nConnection: close\r\n\r\n";
                    var hb = Encoding.ASCII.GetBytes(h);
                    s.Write(hb, 0, hb.Length);
                    int n = (int)(Data.Length - from);
                    if (Cut > 0) n = Math.Min(n, Cut);
                    s.Write(Data, (int)from, n);
                    Sent += n;
                    s.Flush();
                }
                catch (IOException)
                {
                }  // (the other side has gone)
        }
        public void Dispose() => l.Stop();
    }

    static string Sha(byte[] d)
    {
        using (var s = SHA256.Create()) return BitConverter.ToString(s.ComputeHash(d)).Replace("-", "").ToLowerInvariant();
    }

    static int Main(string[] args)
    {
        string root = args[0];
        foreach (string d in new[] { "bin", "Discs", "Data\\Config", "Profile" }) Directory.CreateDirectory(Path.Combine(root, d));
        foreach (string f in new[] { "bin\\MGSTT.exe", "Discs\\1.iso", "Discs\\2.iso", "Data\\Config\\gamecontrollerdb.saved.txt",
                                     "Profile\\settings.ini" })
            File.WriteAllText(Path.Combine(root, f), "old");
        File.WriteAllText(Path.Combine(root, "installation.json"),
                          "{\"version\":\"2.1\",\"region\":\"USA\",\"exe\":\"bin/MGSTT.exe\",\"disc1\":\"Discs\\\\1.iso\"," +
                              "\"disc2\":\"Discs\\\\2.iso\",\"profile\":\"Profile\"}");
        var inst = Core.VerifyLayout(root);
        string game = Path.Combine(root, "bin", "MGSTT.exe"), staged = Path.Combine(root, "update", "staging", "bin", "MGSTT.exe");
        var data = new byte[3000000];
        new Random(7).NextBytes(data);
        Updater.RetryWait = 5;

        UpdateManifest M(string v, Server s, string sha = null) => new UpdateManifest {
            version = v, files = new List<UpdateFile> { new UpdateFile { path = "bin/MGSTT.exe", bytes = data.Length,
                                                                         sha256 = sha ?? Sha(data), url = s.Url } }
        };
        using (var s = new Server { Data = data })
        {
            Is(Updater.Apply(root, inst, M("9.0.0", s), null) != null && s.Asked == 0, "plain http is refused");
            Environment.SetEnvironmentVariable("MGSTT_UPDATE_ALLOW_FILE", "1");
            // cut after every 700 KB: five answers, each going on from where the last one stopped
            s.Cut = 700000;
            double last = 0;
            bool back = false;
            string e = Updater.Apply(root, inst, M("9.0.1", s), (p, t) =>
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
            Is(Updater.Apply(root, inst, M("9.0.2", s), null) == null && File.ReadAllBytes(game).SequenceEqual(data), "no resume");

            // the network gone for good: nothing installed is touched, and what arrived stays for the next try
            File.WriteAllText(game, "old");
            s.Ranges = true;
            s.Cut = 1200000;
            int asked = 0;
            e = Updater.Apply(root, inst, M("9.0.3", s), (p, t) =>
                                                         {
                                                             if (++asked > 1) s.Dead = true;
                                                         });
            Is(e != null && e.Contains("E903") && File.ReadAllText(game) == "old", "without a network: " + e);
            long left = new FileInfo(staged).Length;
            Is(left > 0 && left < data.Length, "the part is kept");
            s.Dead = false;
            s.Cut = 0;
            s.From.Clear();
            Is(Updater.Apply(root, inst, M("9.0.3", s), null) == null && s.From.Single() == left, "the next try goes on from there");
            Is(File.ReadAllBytes(game).SequenceEqual(data), "and ends whole");

            // a part of another version is not used; a file that arrives different is refused, and nothing changes
            File.WriteAllText(game, "old");
            Directory.CreateDirectory(Path.GetDirectoryName(staged));
            File.WriteAllBytes(staged, new byte[5000]);
            s.From.Clear();
            e = Updater.Apply(root, inst, M("9.0.4", s, new string('0', 64)), null);
            Is(e != null && s.From.All(f => f == 0) && File.ReadAllText(game) == "old", "a different file is refused");
            Is(!File.Exists(staged), "and not kept");

            // a processor without AVX2: its module is offered with the latest version installed, fetched by it alone, and
            // once it is there nothing is offered; the others never see it
            string module = Path.Combine(root, "bin", "mgstt_GGSEA4_base.dll"), list = Path.Combine(root, "manifest.json");
            var m = M("9.0.3", s);
            File.WriteAllBytes(game, data);
            m.filesNoAvx2 = new List<UpdateFile> {
                new UpdateFile { path = "bin/mgstt_GGSEA4_base.dll", bytes = data.Length, sha256 = Sha(data), url = s.Url, region = "USA" },
                new UpdateFile { path = "bin/mgstt_GGSPA4_base.dll", bytes = data.Length, sha256 = Sha(data), url = s.Url, region = "PAL" }
            };
            File.WriteAllText(list, Core.Json.Serialize(m));
            Environment.SetEnvironmentVariable("MGSTT_UPDATE_URL", new Uri(Path.GetFullPath(list)).AbsoluteUri);
            s.Asked = 0;
            if (!Updater.NoAvx2)
                Is(Updater.CheckAsync(root, true).Result == null && Updater.Apply(root, inst, m, null) == null && s.Asked == 0 &&
                       !File.Exists(module), "not for a processor with AVX2");
            Environment.SetEnvironmentVariable("MGSTT_NO_AVX2", "1");
            var offered = Updater.CheckAsync(root).Result;
            Is(offered != null && Updater.InstalledVersion(root) == "9.0.3", "offered without waiting");
            Is(Updater.Apply(root, inst, offered, null) == null && s.Asked == 1 && File.ReadAllBytes(module).SequenceEqual(data),
               "this edition's module, and only it");
            Is(!File.Exists(Path.Combine(root, "bin", "mgstt_GGSPA4_base.dll")), "not another edition's");
            Is(Updater.CheckAsync(root, true).Result == null, "nothing more to offer");

            // a file of the version installed that is gone (an antivirus took it): offered again, and only it is fetched
            m.files.Add(new UpdateFile { path = "bin/tools/zstd.exe", bytes = data.Length, sha256 = Sha(data), url = s.Url });
            m.files.Add(new UpdateFile { path = "bin/other.dll", bytes = data.Length, sha256 = Sha(data), url = s.Url, region = "PAL" });
            File.WriteAllText(list, Core.Json.Serialize(m));
            string tool = Path.Combine(root, "bin", "tools", "zstd.exe");
            s.Asked = 0;
            offered = Updater.CheckAsync(root, true).Result;
            Is(offered != null && Updater.Apply(root, inst, offered, null) == null && s.Asked == 1 && File.ReadAllBytes(tool).SequenceEqual(data),
               "a file that is gone comes back");
            Is(Updater.CheckAsync(root, true).Result == null && Updater.InstalledVersion(root) == "9.0.3", "once it is there nothing is offered");
        }
        Console.WriteLine("PASS: " + checks + " checks: cuts, no resume, no network, next try, different file, a file that is gone");
        return 0;
    }
}
