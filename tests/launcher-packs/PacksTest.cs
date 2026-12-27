// The installer's packs over a bad connection: a local server that cuts every answer short or resets it, one that gives no
// resume, one that is gone, a part that arrives different, and what an install that did not finish leaves for the next one.
// Then what a release asks for: its own manifest and no other, every part, and the packs that are only the player's to have.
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

class PacksTest
{
    static int checks;
    static void Is(bool ok, string what)
    {
        if (!ok) throw new Exception("failed: " + what);
        checks++;
    }

    // one answer per connection; Cut: bytes sent before the line drops (0: all); Reset: it drops with a reset
    sealed class Server : IDisposable
    {
        readonly TcpListener l = new TcpListener(IPAddress.Loopback, 0);
        public byte[] Data;
        public int Cut, Spoil, Refuse;  // Refuse: the status it answers with instead
        public bool Ranges = true, Dead, Reset;
        public long Sent;
        public readonly List<long> From = new List<long>();
        public string Url => "http://127.0.0.1:" + ((IPEndPoint)l.LocalEndpoint).Port;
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
                    if (Dead) return;
                    if (Refuse > 0)
                    {
                        From.Add(-1);
                        var no = Encoding.ASCII.GetBytes("HTTP/1.1 " + Refuse + " No\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                        s.Write(no, 0, no.Length);
                        return;
                    }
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
                    var body = Data;
                    if (Spoil-- > 0)
                    {
                        body = (byte[])Data.Clone();
                        body[from] ^= 255;
                    }
                    s.Write(body, (int)from, n);
                    Sent += n;
                    s.Flush();
                    if (Reset)
                    {
                        Thread.Sleep(150);  // (what was sent has been read)
                        c.LingerState = new LingerOption(true, 0);
                    }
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
        Environment.SetEnvironmentVariable("MGSTT_TEST_FLIP", "arte");  // (the pack named so comes out with a bit wrong, once)
        string dest = Path.Combine(args[0], "MGSTT"), dl = dest + ".baixando";
        Directory.CreateDirectory(args[0]);
        var data = new byte[12000000];
        new Random(7).NextBytes(data);
        DataPacks.RetryWait = 2;
        var part = new PackPart { file = "hd.000.rkz", bytes = data.Length, sha256 = Sha(data) };
        string whole = Path.Combine(dl, part.file), half = whole + ".baixando";
        var none = CancellationToken.None;

        using (var s = new Server { Data = data })
        {
            bool refused = false;
            try
            {
                DataPacks.Fetch(s.Url, part, dl, new Progress(), none);
            }
            catch (Exception)
            {
                refused = s.From.Count == 0;
            }
            Is(refused, "plain http is refused");
            Environment.SetEnvironmentVariable("MGSTT_UPDATE_ALLOW_FILE", "1");

            foreach (bool reset in new[] { false, true })
            {
                // ten answers cut short, more than the tries in a row it gives up after: each goes on from the last
                if (Directory.Exists(dl)) Directory.Delete(dl, true);
                s.From.Clear();
                s.Sent = 0;
                s.Reset = reset;
                s.Cut = 1200000;
                var pr = new Progress();
                Is(File.ReadAllBytes(DataPacks.Fetch(s.Url, part, dl, pr, none)).SequenceEqual(data), "whole after ten cuts");
                Is(s.From.Count == 10 && s.From.Last() == 10800000 && s.Sent == data.Length, "no byte asked for twice");
                Is(pr.Done == data.Length, "the bar counts each byte once: " + pr.Done);
            }
            s.Reset = false;

            // a second install finds it there and asks for nothing
            s.From.Clear();
            var again = new Progress();
            Is(DataPacks.Fetch(s.Url, part, dl, again, none) == whole && s.From.Count == 0 && again.Done == data.Length, "used again");

            // one that a power cut left there as long as it should be and empty: downloaded again
            File.WriteAllBytes(whole, new byte[data.Length]);
            s.Cut = 0;
            Is(File.ReadAllBytes(DataPacks.Fetch(s.Url, part, dl, new Progress(), none)).SequenceEqual(data), "kept, but spoiled");

            // no resume on the other side: from the start, and whole
            File.Delete(whole);
            File.WriteAllBytes(half, data.Take(5000).ToArray());
            s.Ranges = false;
            s.Cut = 0;
            var fresh = new Progress();
            Is(File.ReadAllBytes(DataPacks.Fetch(s.Url, part, dl, fresh, none)).SequenceEqual(data), "no resume");
            Is(fresh.Done == data.Length, "no resume: the bar counts each byte once: " + fresh.Done);
            s.Ranges = true;

            // it arrives different: thrown away and asked for again
            File.Delete(whole);
            s.Spoil = 1;
            s.From.Clear();
            var other = new Progress();
            Is(File.ReadAllBytes(DataPacks.Fetch(s.Url, part, dl, other, none)).SequenceEqual(data), "different, then right");
            Is(s.From.SequenceEqual(new long[] { 0, 0 }) && other.Done == data.Length, "different: once more from the start");

            // the network gone for good: told as what it is, and what had come stays for the next install
            File.Delete(whole);
            s.Cut = 3000000;
            int sent = 0;
            var gone = new Thread(() =>
                                  {
                                      while (s.Sent < sent + 3000000) Thread.Sleep(1);
                                      s.Dead = true;
                                  });
            sent = (int)s.Sent;
            gone.Start();
            string why = null;
            try
            {
                DataPacks.Fetch(s.Url, part, dl, new Progress(), none);
            }
            catch (Exception e)
            {
                why = e.GetType().Name + " " + Core.Friendly(e);
            }
            gone.Join();
            Is(why != null && why.StartsWith("WebException E903"), "the network is told as the network: " + why);
            Is(new FileInfo(half).Length >= 3000000, "what had come stays");

            // the room asked for the next time leaves out what is on the disk already
            var m = new DataManifest { patches = new List<PatchEntry>(),
                                       packs = new List<Pack> { new Pack { name = "hd", parts = new List<PackPart> { part } } } };
            Is(DataPacks.Downloaded(s.Url, m, "USA", dest) == new FileInfo(half).Length, "the room: a part half here");
            s.Dead = false;
            s.Cut = 0;
            s.From.Clear();
            Is(File.ReadAllBytes(DataPacks.Fetch(s.Url, part, dl, new Progress(), none)).SequenceEqual(data) && s.From[0] >= 3000000,
               "the next install goes on from it");
            Is(DataPacks.Downloaded(s.Url, m, "USA", dest) == data.Length && DataPacks.Downloaded(args[0], m, "USA", dest) == 0 &&
                   DataPacks.Downloaded(s.Url, m, "USA", dest + "2") == 0,
               "the room: a whole part, packs next to the installer, another destination");
        }

        // a pack that comes out wrong once is opened again; one that is wrong is told as it is
        string packs = Path.Combine(args[0], "packs"), stage = Path.Combine(args[0], "MGSTT2.stage-1");
        Directory.CreateDirectory(packs);
        Directory.CreateDirectory(stage);
        var inside = data.Take(3000000).ToArray();
        var raw = Encoding.UTF8.GetBytes("RKPK1\n{\"p\":\"Config/a.bin\",\"n\":3000000}\n").Concat(inside).ToArray();
        File.WriteAllBytes(Path.Combine(packs, "arte.000.rkz"), raw);
        var file = new PackFile { path = "Config/a.bin", bytes = inside.Length, sha256 = Sha(inside) };
        var pack = new Pack { name = "arte", codec = "none", unpacked = raw.Length, files = new List<PackFile> { file },
                              parts = new List<PackPart> { new PackPart { file = "arte.000.rkz", bytes = raw.Length, sha256 = Sha(raw) } } };
        var one = new DataManifest { patches = new List<PatchEntry>(), packs = new List<Pack> { pack } };
        string placed = Path.Combine(stage, Core.StorePath("Data\\Config\\a.bin"));
        var bar = new Progress();
        Is(DataPacks.Install(packs, one, "USA", stage, bar, none).Count == 1 && File.ReadAllBytes(placed).SequenceEqual(inside),
           "wrong once: opened again, and whole");
        Is(bar.Times.Count(t => t.Contains("made again")) == 1, "wrong once: it is in the record");
        Is(bar.Done == raw.Length + inside.Length, "wrong once: the bar counts each byte once: " + bar.Done);
        file.sha256 = Sha(raw);
        string told = null;
        try
        {
            DataPacks.Install(packs, one, "USA", stage, new Progress(), none);
        }
        catch (MgsError e)
        {
            told = e.Code + " " + e.Message;
        }
        Is(told != null && told.StartsWith("205 ") && told.Contains("Config/a.bin"), "wrong for good: " + told);
        Release(args[0], packs, raw, pack, one, dl);
        Console.WriteLine("PASS: " + checks +
                          " checks: cuts, resets, no resume, different part, spoiled part, no network, next install, wrong once, missing parts, the release's own manifest, local packs");
        return 0;
    }

    static string Why(Action a)
    {
        try
        {
            a();
            return "nothing";
        }
        catch (Exception e)
        {
            return Core.Friendly(e);
        }
    }
    static void Release(string work, string packs, byte[] raw, Pack pack, DataManifest one, string dl)
    {
        var none = CancellationToken.None;
        string payload = Path.Combine(Core.Root, "payload"), beside = Path.Combine(Core.Root, "pacotes");
        Directory.CreateDirectory(payload);
        Directory.CreateDirectory(beside);
        try
        {
            // a part that is not there is named, next to the installer and on the server
            var lost = new PackPart { file = "vr.003.rkz", bytes = 5, sha256 = Sha(new byte[5]) };
            string why = Why(() => DataPacks.Fetch(packs, lost, dl, new Progress(), none));
            Is(why.StartsWith("E208") && why.Contains("vr.003.rkz"), "a missing part is named: " + why);
            using (var s = new Server { Data = raw, Refuse = 404 })
            {
                why = Why(() => DataPacks.Fetch(s.Url, lost, dl, new Progress(), none));
                Is(why.StartsWith("E208") && why.Contains("vr.003.rkz") && why.Contains("404") && s.From.Count == 2, "not on the server: " + why);
                Is(Why(() => DataPacks.Load(s.Url)).StartsWith("E208"), "no manifest on the server");
                // a part the player already has is not downloaded
                File.WriteAllBytes(Path.Combine(beside, "arte.000.rkz"), raw);
                s.From.Clear();
                Is(DataPacks.Fetch(s.Url, pack.parts[0], dl, new Progress(), none) == Path.Combine(beside, "arte.000.rkz") && s.From.Count == 0,
                   "a part next to the installer is not downloaded");
                File.Delete(Path.Combine(beside, "arte.000.rkz"));
            }

            // an entry this installer does not know is not left out in silence
            string plain = Path.Combine(beside, "dados.json");
            File.WriteAllText(plain, "{\"version\":\"1\",\"packs\":[],\"patches\":[]}");
            Is(DataPacks.Source() == beside.TrimEnd('\\') && DataPacks.Load(beside).packs.Count == 0, "an older bundle's manifest");
            File.WriteAllText(plain, "{\"version\":\"1\",\"packs\":[],\"patches\":[],\"fixes\":[]}");
            Is(Why(() => DataPacks.Load(beside)).StartsWith("E209"), "an unknown entry is refused");

            // the release's own manifest: its name, its SHA-256, and no other
            string mine = "{\"version\":\"2\",\"packs\":[],\"patches\":[]}", pin = Path.Combine(payload, "dados-manifesto.txt");
            File.WriteAllText(pin, "dados-teste.json\r\n" + Sha(Encoding.UTF8.GetBytes(mine)) + "\r\n");
            Is(Why(() => DataPacks.Source()).StartsWith("E208"), "never an install without its data: the other dados.json is not taken");
            File.WriteAllText(Path.Combine(beside, "dados-teste.json"), mine);
            Is(DataPacks.Source() == beside.TrimEnd('\\') && DataPacks.Load(beside).version == "2", "the release's own manifest");
            File.WriteAllText(Path.Combine(beside, "dados-teste.json"), mine + " ");
            Is(Why(() => DataPacks.Load(beside)).StartsWith("E209"), "a changed manifest is refused");
            File.Delete(Path.Combine(beside, "dados-teste.json"));
            using (var s = new Server { Data = Encoding.UTF8.GetBytes(mine) })
            {
                File.WriteAllText(Path.Combine(Core.Root, "dados-url.txt"), s.Url + "/");
                Is(DataPacks.Source() == s.Url && DataPacks.Load(s.Url).version == "2", "another address, the same manifest");
                s.Data = Encoding.UTF8.GetBytes(mine.Replace("2", "3"));
                Is(Why(() => DataPacks.Load(s.Url)).StartsWith("E209"), "another address, another manifest: refused");
                File.Delete(Path.Combine(Core.Root, "dados-url.txt"));
            }
            File.WriteAllText(Path.Combine(payload, "dados-url.txt"), "http://example.com/x");
            Is(Why(() => DataPacks.Source()).StartsWith("E205"), "only https");
            File.WriteAllText(pin, "..\\x.json\r\n" + new string('0', 64));
            Is(Why(() => DataPacks.Source()).StartsWith("E205"), "a name, not a path");
            File.WriteAllText(pin, "dados-teste.json");
            Is(Why(() => DataPacks.Source()).StartsWith("E204"), "a pin cut short");

            // a pack that is not ours to give away: in only when the player has it, whole
            var own = new Pack { name = "vozes", label = "PS1 voices", local = true, files = new List<PackFile>(),
                                 parts = new List<PackPart> { new PackPart { file = "vozes.000.rkz", bytes = raw.Length, sha256 = Sha(raw) }, lost } };
            var two = new DataManifest { patches = new List<PatchEntry>(), packs = new List<Pack> { pack, own } };
            Is(DataPacks.For(two, "USA").Single() == pack && DataPacks.Without(two, "USA").Single() == "PS1 voices", "a local pack left out, and said");
            File.WriteAllBytes(Path.Combine(beside, "vozes.000.rkz"), raw);
            Is(DataPacks.For(two, "USA").Count() == 2 && DataPacks.Without(two, "USA").Count == 0, "a local pack that is here");
            using (var s = new Server { Data = raw })
            {
                string stage = Path.Combine(work, "MGSTT3.stage-1");
                Directory.CreateDirectory(stage);
                pack.files[0].sha256 = Sha(raw.Skip(raw.Length - 3000000).ToArray());
                why = Why(() => DataPacks.Install(s.Url, two, "USA", stage, new Progress(), none));
                Is(why.StartsWith("E208") && why.Contains("vr.003.rkz"), "a local pack here in part: never asked of the server: " + why);
                var other = Encoding.UTF8.GetBytes("RKPK1\n{\"p\":\"Config/b.bin\",\"n\":3000000}\n").Concat(raw.Skip(raw.Length - 3000000)).ToArray();
                File.WriteAllBytes(Path.Combine(beside, "vozes.000.rkz"), other);
                own.parts = new List<PackPart> { new PackPart { file = "vozes.000.rkz", bytes = other.Length, sha256 = Sha(other) } };
                own.codec = "none";
                own.files = new List<PackFile> { new PackFile { path = "Config/b.bin", bytes = 3000000, sha256 = pack.files[0].sha256 } };
                Is(DataPacks.Install(s.Url, two, "USA", stage, new Progress(), none).Count == 2, "one downloaded, one from the player");
            }

            // each of them said in the player's language
            foreach (string code in Lang.Codes)
            {
                Lang.Code = code;
                foreach (string x in new[] { DataPacks.NoPart, DataPacks.NotThere, DataPacks.OtherData, Core.OldNewer, Core.OldOther, Core.OldOpen, Core.Busy })
                    Is(code == "pt-br" || Lang.S(x) != x, code + ": " + x);
            }
            Lang.Code = "pt-br";
        }
        finally
        {
            Directory.Delete(payload, true);
            Directory.Delete(beside, true);
        }
    }
}
