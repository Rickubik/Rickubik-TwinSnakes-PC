// The game's content brought up to date by the launcher (ContentUpdater.cs), with packs made here and a server on this
// computer: what is asked for and what is not, in the four editions; damaged and missing files; a line that drops, a part and
// a list that arrive different; an update undone, by a file in use and by the power going at every step; the game open; the
// player's saves, settings, mods and changed files; the packs that only the player can have; the optional art.
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Net;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;

static class ContentTest
{
    static int checks, homes;
    static string work;
    static readonly CancellationToken none = CancellationToken.None;
    static void Is(bool ok, string what)
    {
        if (!ok) throw new Exception("failed: " + what);
        checks++;
    }
    static byte[] Bytes(string seed, int n)
    {
        var b = new byte[n];
        new Random(seed.Aggregate(17, (a, c) => a * 31 + c)).NextBytes(b);
        return b;
    }

    // ---------- the server ----------
    sealed class Server : IDisposable
    {
        readonly TcpListener l = new TcpListener(IPAddress.Loopback, 0);
        public readonly ConcurrentDictionary<string, byte[]> Files = new ConcurrentDictionary<string, byte[]>();
        public readonly ConcurrentQueue<(string name, long from)> Asked = new ConcurrentQueue<(string, long)>();
        public string Bad;  // this one always arrives with a byte changed
        public long Sent, Left = long.MaxValue;  // the network goes after so many bytes
        public string Url => "http://127.0.0.1:" + ((IPEndPoint)l.LocalEndpoint).Port;
        public Server()
        {
            l.Start();
            new Thread(() =>
                       {
                           try
                           {
                               for (;;)
                               {
                                   var c = l.AcceptTcpClient();
                                   new Thread(() => Answer(c)) { IsBackground = true }.Start();
                               }
                           }
                           catch (Exception e) when (e is SocketException || e is ObjectDisposedException)
                           {
                           }  // (stopped)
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
                string name = sb.ToString().Split(' ') [1].TrimStart('/');
                if (Interlocked.Read(ref Left) <= 0) return;
                var m = Regex.Match(sb.ToString(), @"Range: bytes=(\d+)-");
                long from = m.Success ? long.Parse(m.Groups[1].Value) : 0;
                Asked.Enqueue((name, from));
                void Head(string t)
                {
                    var h = Encoding.ASCII.GetBytes(t + "\r\nConnection: close\r\n\r\n");
                    s.Write(h, 0, h.Length);
                }
                if (!Files.TryGetValue(name, out var data))
                {
                    Head("HTTP/1.1 404 No\r\nContent-Length: 0");
                    return;
                }
                if (name == Bad)
                {
                    data = (byte[])data.Clone();
                    data[data.Length - 1] ^= 1;
                }
                Head((from > 0 ? "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + from + "-" +
                                     (data.Length - 1) + "/" + data.Length
                               : "HTTP/1.1 200 OK") +
                     "\r\nContent-Length: " + (data.Length - from));
                for (long at = from; at < data.Length;)
                {
                    int n = (int)Math.Min(65536, data.Length - at);
                    if (Interlocked.Add(ref Left, -n) < 0) return;
                    s.Write(data, (int)at, n);
                    Interlocked.Add(ref Sent, n);
                    at += n;
                }
                s.Flush();
            }
            catch (IOException)
            {
            }  // (the other side has gone)
        }
        // the packs asked for since the last time, by name
        public string Took()
        {
            var all = new HashSet<string>();
            while (Asked.TryDequeue(out var a)) all.Add(a.name.Split('.')[0]);
            return string.Join(" ", all.OrderBy(x => x, StringComparer.Ordinal));
        }
        public void Dispose() => l.Stop();
    }

    // ---------- packs ----------
    static Pack Make(Server s, string name, params(string path, byte[] data)[] files) => Cut(s, name, 1, files);
    static Pack Cut(Server s, string name, int parts, params(string path, byte[] data)[] files)
    {
        var all = new MemoryStream();
        void Line(string t) => all.Write(Encoding.UTF8.GetBytes(t + "\n"), 0, Encoding.UTF8.GetByteCount(t) + 1);
        Line("RKPK1");
        foreach (var f in files)
        {
            Line("{\"p\":\"" + f.path + "\",\"n\":" + f.data.Length + "}");
            all.Write(f.data, 0, f.data.Length);
        }
        var raw = all.ToArray();
        var pack = new Pack {
            name = name, codec = "none", unpacked = files.Sum(f => (long)f.data.Length), parts = new List<PackPart>(),
            files = files.Select(f => new PackFile { path = f.path, bytes = f.data.Length, sha256 = Hash.Of(f.data) })
                        .ToList()
        };
        for (int i = 0; i < parts; i++)
        {
            var part =
                raw.Skip(i * (raw.Length / parts)).Take(i == parts - 1 ? raw.Length : raw.Length / parts).ToArray();
            string file = name + "." + Hash.Of(part).Substring(0, 6) + ".rkz";
            s.Files[file] = part;
            pack.parts.Add(new PackPart { file = file, bytes = part.Length, sha256 = Hash.Of(part) });
        }
        return pack;
    }
    static long Weight(params Pack[] p) => p.Sum(x => x.parts.Sum(y => y.bytes));

    // ---------- an installation ----------
    static readonly byte[] same = Bytes("same", 300000), hd = Bytes("hd", 200000), map1 = Bytes("map1", 900),
                           map2 = Bytes("map2", 950), two1 = Bytes("two1", 5000), two2 = Bytes("two2", 7000),
                           voice = Bytes("voice", 2500000), tail = Bytes("tail", 4000),
                           joined = same.Take(100000).Concat(tail).ToArray();
    // what 2.1.10 had: no state of its content anywhere, only the record
    sealed class Home
    {
        public string Root;
        public Installed Inst;
        public string At(string rel) => Path.Combine(Root, rel);
        public string Mod(string rel) => Path.Combine(Root, "rt\\mods", rel);
        public void Put(string rel, byte[] d)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(At(rel)));
            File.WriteAllBytes(At(rel), d);
        }
        public Home(string region = "PAL", bool withHd = true)
        {
            Root = Path.Combine(work, "home" + ++homes);
            var record = new List<FileEntry>();
            void Ours(string path, byte[] d)
            {
                Put(Core.StorePath(path), d);
                record.Add(new FileEntry { path = path, bytes = d.Length, sha256 = Hash.Of(d), region = "" });
            }
            Directory.CreateDirectory(At("rt"));
            Ours("MGSTT.exe", Bytes("launcher", 100));
            Ours("bin\\MGSTT.exe", Bytes("game", 100));
            Ours("Data\\mods\\a\\one.bin", same);
            Ours("Data\\mods\\a\\two.bin", two1);
            Ours("Data\\mods\\a\\old\\gone.bin", Bytes("gone", 100));
            if (withHd) Ours("Data\\textures\\t.rkz", hd);
            Ours("Data\\Config\\gamecontrollerdb.saved.txt", map1);
            Ours("Data\\Config\\pad.txt", map1);
            Put("Data\\Config\\pad.txt", Bytes("the player's buttons", 40));
            foreach (string p in new[] { "Discs\\1.iso", "Discs\\2.iso", "Profile\\settings.ini",
                                         "Profile\\saves\\card.raw", "Profile\\states\\1.st" })
                Put(p, Bytes(p, 5000));
            Put("rt\\mods\\mine\\skin.bin", Bytes("the player's mod", 5000));
            Put("rt\\mods\\a\\note.txt", Bytes("the player's too", 50));
            File.WriteAllText(At("installation.json"),
                              "{\"version\":\"2.1\",\"region\":\"" + region +
                                  "\",\"exe\":\"bin/MGSTT.exe\",\"disc1\":\"Discs\\\\1.iso\"," +
                                  "\"disc2\":\"Discs\\\\2.iso\",\"profile\":\"Profile\"}");
            File.WriteAllText(At("installed-resources.json"), Core.Json.Serialize(record));
            Inst = Core.VerifyLayout(Root);
        }
        public void Wants(Server s, DataManifest m, string url = null)
        {
            var raw = Encoding.UTF8.GetBytes(Core.Json.Serialize(m));
            string name = "dados-" + Hash.Of(raw).Substring(0, 8) + ".json";
            s.Files[name] = raw;
            Put(ContentUpdater.DescriptorFile, Encoding.UTF8.GetBytes(Core.Json.Serialize(new ContentDescriptor {
                format = 1, manifest = name, sha256 = Hash.Of(raw), url = url ?? s.Url + "/"
            })));
        }
        public ContentPlan Check(bool all = false, bool? art = null) => ContentUpdater.Check(Root, Inst, all, art,
                                                                                             new Progress(), none);
        public ContentPlan Apply(bool? art = null, Progress pr = null,
                                 CancellationToken ct = default) => ContentUpdater.Apply(Root, Inst, art,
                                                                                         pr ?? new Progress(), ct);
        public bool Has(string mod, byte[] d) => File.Exists(Mod(mod)) && File.ReadAllBytes(Mod(mod)).SequenceEqual(d);
        // everything but the updates' own folder
        public string Shot() => string.Join("\n", Directory.GetFiles(Root, "*", SearchOption.AllDirectories)
                                                      .Select(f => f.Substring(Root.Length + 1))
                                                      .Where(f => !f.StartsWith("update\\"))
                                                      .OrderBy(f => f, StringComparer.Ordinal)
                                                      .Select(f => f + " " + Hash.Of(File.ReadAllBytes(At(f)))));
        public string[] Recorded() =>
            Core.Read<List<FileEntry>>(At("installed-resources.json")).Select(f => f.path).ToArray();
    }
    static DataManifest Set(params Pack[] packs) => new DataManifest { version = "2", packs = packs.ToList(),
                                                                       patches = new List<PatchEntry>() };
    static string Why(Action a)
    {
        try
        {
            a();
            return "nothing";
        }
        catch (Exception e)
        {
            return e is OperationCanceledException ? "stopped" : Core.Friendly(e);
        }
    }

    // what the steps below share: the packs of the list, the installation at hand, how it was
    static Pack kept, tex, mods, config, voices, end, art;
    static Pack[] editions;
    static DataManifest full;
    static Home h;
    static string before, why;

    // only https
    static void OnlyHttps(Server s)
    {
        h = new Home();
        h.Wants(s, full);
        before = h.Shot();
        Is(h.Check() == null && Why(() => h.Apply()) != "nothing" && s.Asked.Count == 0 && h.Shot() == before,
           "plain http is refused");
        Environment.SetEnvironmentVariable("MGSTT_UPDATE_ALLOW_FILE", "1");
    }

    // the whole path, in each edition
    static void EachEdition(Server s)
    {
        foreach (string region in Core.Regions)
        {
            h = new Home(region);
            Is(h.Check() == null && s.Asked.Count == 0, "no descriptor: nothing is asked");
            h.Wants(s, full);
            before = h.Shot();
            var own = editions.Single(p => p.region == region);
            var plan = h.Check();
            Is(plan != null && plan.Download == Weight(mods, config, voices, end, own) && !plan.Optional &&
                   !plan.AskOptional && plan.LeftOut.Count == 0 &&
                   plan.Old.Single() == "Data\\mods\\a\\old\\gone.bin" && plan.Mine.Count == 0,
               region + ": what there is to download: " + plan?.Download);
            Is(s.Took().StartsWith("dados-") && h.Shot() == before, region + ": looking changes nothing");
            var stamp = File.GetCreationTimeUtc(h.Mod("a\\one.bin"));
            var pr = new Progress();
            plan = h.Apply(null, pr);
            Is(s.Took() == "config end mods only-" + region + " voices",
               region + ": only the packs with something new");
            Is(h.Has("a\\two.bin", two2) && h.Has("a\\three.bin", two1) && h.Has("v\\1.bin", voice) &&
                   h.Has("v\\deep\\er\\2.bin", two1) && h.Has("r\\" + region + ".bin", Bytes(region, 3000)) &&
                   h.Has("j\\x.bin", joined) && !File.Exists(h.Mod("j\\x.tail")),
               region + ": the new files");
            Is(h.Has("a\\one.bin", same) && File.GetCreationTimeUtc(h.Mod("a\\one.bin")) == stamp,
               region + ": an equal file is not touched");
            Is(!Directory.Exists(h.Mod("a\\old")) && !Directory.Exists(h.At("rt\\case3d")) &&
                   Directory.GetFiles(h.Mod("r")).Length == 1,
               region + ": gone what is no longer ours; no art, no other edition's");
            Is(File.ReadAllBytes(h.At("Data\\Config\\gamecontrollerdb.saved.txt")).SequenceEqual(map2) &&
                   File.ReadAllBytes(h.At("Data\\Config\\pad.txt")).SequenceEqual(Bytes("the player's buttons", 40)),
               region + ": our mappings are the new ones, the player's stay");
            foreach (string line in before.Split('\n').Where(x => x.StartsWith("Profile") || x.StartsWith("Discs") ||
                                                                  x.Contains("mine\\") || x.Contains("note.txt") ||
                                                                  x.StartsWith("MGSTT") || x.StartsWith("bin")))
                Is(h.Shot().Contains(line), region + ": untouched: " + line);
            Is(h.Recorded().SequenceEqual(
                   new[] { "MGSTT.exe", "bin\\MGSTT.exe", "Data\\Config\\gamecontrollerdb.saved.txt",
                           "Data\\Config\\pad.txt", "Data\\mods\\a\\one.bin", "Data\\mods\\a\\three.bin",
                           "Data\\mods\\a\\two.bin", "Data\\mods\\j\\x.bin", "Data\\mods\\r\\" + region + ".bin",
                           "Data\\mods\\v\\1.bin", "Data\\mods\\v\\deep\\er\\2.bin", "Data\\textures\\t.rkz" }),
               region + ": the record");
            Is(Directory.GetFileSystemEntries(h.At("update"))
                   .Select(Path.GetFileName)
                   .OrderBy(x => x, StringComparer.Ordinal)
                   .SequenceEqual(new[] { "content-log.txt", "content-manifest.json", "content.json" }),
               region + ": nothing is left behind");
            Is(h.Check() == null && h.Check(true) == null && s.Asked.Count == 0,
               region + ": up to date, and without the network");
        }
    }

    // a damaged file, a missing one: only its pack, and what the player had changed is kept
    static void Damaged(Server s)
    {
        var wrong = (byte[])same.Clone();
        wrong[7] ^= 1;
        File.WriteAllBytes(h.Mod("a\\one.bin"), wrong);
        Is(h.Check() == null, "looking for what is missing reads nothing");
        var found = h.Check(true);
        Is(found != null && found.Put.Single() == "Data\\mods\\a\\one.bin" && found.Mine.Count == 1 &&
               found.Download == Weight(kept),
           "a changed file is found");
        found = h.Apply();
        Is(s.Took() == "kept" && h.Has("a\\one.bin", same) &&
               File.ReadAllBytes(h.At(found.Kept + "\\rt\\mods\\a\\one.bin")).SequenceEqual(wrong),
           "it is right again, and the changed one is kept: " + found.Kept);
        File.Delete(h.Mod("a\\three.bin"));
        Is(h.Check()?.Put.Single() == "Data\\mods\\a\\three.bin", "a missing file is found");
        Is(h.Apply().Kept == null && s.Took() == "mods" && h.Has("a\\three.bin", two1) && h.Check(true) == null,
           "it is there again");
        File.Delete(h.Mod("j\\x.bin"));
        h.Apply();
        Is(s.Took() == "end" && h.Has("j\\x.bin", joined) && h.Has("a\\one.bin", same),
           "one made from a file that is here: only its end is asked for");
    }

    // a later list where one file has other bytes and the same length: noticed, though everything is where it was
    static void Newer(Server s)
    {
        var other = Bytes("two3", two2.Length);
        var list = Set(full.packs.Where(p => p != mods)
                           .Concat(new[] { Make(s, "mods", ("mods/a/two.bin", other), ("mods/a/three.bin", two1)) })
                           .ToArray());
        list.joins = full.joins;
        h.Wants(s, list);
        var plan = h.Check();
        Is(plan != null && plan.Put.Single() == "Data\\mods\\a\\two.bin",
           "a later list: a file of the same length is another one");
        h.Apply();
        Is(h.Has("a\\two.bin", other) && h.Check() == null, "a later list: it is here");
        h.Wants(s, full);
        h.Apply();
        Is(h.Has("a\\two.bin", two2) && h.Check(true) == null, "and the one before again");
        s.Took();
    }

    // the network goes in the middle; then the player stops it; then it goes on, and no byte is asked for twice
    static void NetworkCut(Server s)
    {
        h = new Home();
        h.Wants(s, full);
        before = h.Shot();
        s.Sent = 0;
        s.Left = 1500000;
        why = Why(() => h.Apply());
        Is(why.StartsWith("E903") && h.Shot() == before && File.Exists(h.At("installation.json")),
           "no network: nothing changed: " + why);
        Is(!Directory.GetDirectories(h.At("update"), "content.stage-*").Any() &&
               Directory.Exists(h.At("update\\content.baixando")),
           "what came is kept");
        s.Left = long.MaxValue;
        long left = h.Check().Download;
        Is(left > 0 && left < Weight(mods, config, voices, end, editions[1]), "and is not counted again: " + left);
        using (var stop = new CancellationTokenSource())
        {
            stop.Cancel();
            Is(Why(() => h.Apply(null, null, stop.Token)) == "stopped" && h.Shot() == before,
               "stopped: nothing changed");
        }
        h.Apply();
        long names = s.Files.Where(f => f.Key.StartsWith("dados-")).Select(f => (long)f.Value.Length).Max();
        Is(h.Has("v\\1.bin", voice) && s.Sent <= Weight(mods, config, voices, end, editions[1]) + names + 3 * 65536 &&
               s.Asked.Any(a => a.from > 0),
           "it goes on from there: " + s.Sent);
        Is(!Directory.Exists(h.At("update\\content.baixando")) && h.Check(true) == null, "and ends");
        s.Took();
    }

    // a part and a list that arrive different
    static void Different(Server s)
    {
        h = new Home();
        h.Wants(s, full);
        before = h.Shot();
        s.Bad = voices.parts[1].file;
        why = Why(() => h.Apply());
        Is(why.StartsWith("E2") && h.Shot() == before, "a part that is not the listed one: " + why);
        s.Bad = null;
        var listed = s.Files.Keys.Where(k => k.StartsWith("dados-")).ToDictionary(k => k, k => s.Files[k]);
        Directory.Delete(h.At("update"), true);
        foreach (string k in listed.Keys) s.Files[k] = Encoding.UTF8.GetBytes(Encoding.UTF8.GetString(listed[k]) + " ");
        why = Why(() => h.Apply());
        Is(h.Check() == null && why.StartsWith("E209") && why.Contains(Lang.S(ContentUpdater.OtherList)) &&
               h.Shot() == before,
           "a list that is not this version's: " + why);
        foreach (string k in listed.Keys) s.Files[k] = listed[k];

        // a file in use when it is to change place: everything back
        using (File.Open(h.Mod("a\\two.bin"), FileMode.Open, FileAccess.Read, FileShare.Read)) why =
            Why(() => h.Apply());
        Is(why != "nothing" && h.Shot() == before && h.Check() != null, "a file in use: undone: " + why);
    }

    // the power goes at every step, the undoing's too
    static void PowerCuts(Server s)
    {
        s.Took();
        int cuts = 0;
        for (ContentUpdater.StopAt = 0;; ContentUpdater.StopAt++)
        {
            try
            {
                h.Apply();
                break;  // (there was no such step: it went to its end)
            }
            catch (ContentUpdater.PowerCut)
            {
                cuts++;
            }
            int at = ContentUpdater.StopAt;
            if (at > 3) Is(h.Shot() != before, "in the middle: " + at);
            ContentUpdater.StopAt = at / 2;
            try
            {
                ContentUpdater.Recover(h.Root);
            }
            catch (ContentUpdater.PowerCut)
            {
            }
            ContentUpdater.StopAt = -1;
            if (at % 2 == 0)
                ContentUpdater.Recover(h.Root);
            else
                using (ContentUpdater.ForGame(h.Root))
                    Is(!File.Exists(h.At("update\\content-undo.json")), "the game does not start over half of it");
            Is(h.Shot() == before && !Directory.Exists(h.At("update\\content.backup")), "the power went at step " + at);
            ContentUpdater.StopAt = at;
        }
        ContentUpdater.StopAt = -1;
        Is(cuts == 2 * 10 && s.Took() == "" && h.Check(true) == null,
           "and then to its end, with what was downloaded the first time: " + cuts);

        // the list of what was moving cannot be read: what was here comes back all the same
        h = new Home();
        h.Wants(s, full);
        before = h.Shot();
        ContentUpdater.StopAt = 13;
        Is(Why(() => h.Apply()) != "nothing", "cut");
        ContentUpdater.StopAt = -1;
        File.WriteAllText(h.At("update\\content-undo.json"), "{");
        Is(ContentUpdater.Recover(h.Root) && before.Split('\n').All(h.Shot().Contains) &&
               Core.VerifyLayout(h.Root) != null,
           "a list that cannot be read");
    }

    // the game open: it waits, and the game does not start in the middle
    static void GameOpen(Server s)
    {
        File.Copy(Path.Combine(Environment.SystemDirectory, "PING.EXE"), h.At("bin\\MGSTT.exe"), true);
        var game = Process.Start(new ProcessStartInfo(h.At("bin\\MGSTT.exe"), "-n 90 127.0.0.1") {
            UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true
        });
        before = h.Shot();
        var bar = new Progress();
        var run = Task.Run(() => h.Apply(null, bar));
        for (int i = 0; i < 300 && bar.Phase != ContentUpdater.CloseGame && !run.IsCompleted; i++) Thread.Sleep(50);
        Thread.Sleep(300);
        Is(!run.IsCompleted && bar.Phase == ContentUpdater.CloseGame && h.Shot() == before,
           "with the game open: " + bar.Phase);
        game.Kill();
        Is(run.Wait(20000) && h.Has("a\\two.bin", two2), "closed: it ends");
        using (
            new FileStream(h.At("update\\content.lock"), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None))
            Is(Why(() => ContentUpdater.ForGame(h.Root)).StartsWith("E207"), "the game waits for the files");
        using (ContentUpdater.ForGame(h.Root)) {}
    }

    // packs that only the player can have: said, not asked for, and nothing older goes; from the player's folder, in
    static void LocalPacks(Server s)
    {
        s.Took();
        voices.local = true;
        voices.label = "PS1 voices";
        h = new Home();
        h.Wants(s, full);
        var some = h.Check();
        Is(some.LeftOut.Single() == "PS1 voices" && some.Old.Count == 0 &&
               some.Download == Weight(mods, config, end, editions[1]),
           "a pack that is not given away");
        h.Apply();
        Is(!s.Took().Contains("voices") && !File.Exists(h.Mod("v\\1.bin")) && File.Exists(h.Mod("a\\old\\gone.bin")) &&
               h.Recorded().Contains("Data\\mods\\a\\old\\gone.bin") && h.Check() == null && h.Check(true) == null,
           "it is not asked for, and what was here stays");
        Directory.CreateDirectory(h.At("pacotes"));
        foreach (var p in voices.parts) File.WriteAllBytes(h.At("pacotes\\" + p.file), s.Files[p.file]);
        Is(h.Check()?.Download == 0, "the player has it");
        h.Apply();
        Is(s.Took() == "" && h.Has("v\\1.bin", voice) && !File.Exists(h.Mod("a\\old\\gone.bin")) &&
               h.Check(true) == null,
           "from the player's own folder");
        voices.local = false;
    }

    // the optional art: refused once, never offered; nobody asked: offered, and the answer stays
    static void OptionalArt(Server s)
    {
        h = new Home("PAL", false);
        h.Wants(s, full);
        var some = h.Check();
        Is(some.AskOptional && some.Optional &&
               some.Download == Weight(tex, mods, config, voices, end, art, editions[1]),
           "nobody asked this player");
        voices.local = true;  // (as the list of 2.1.11: little to download, the rest only the player's)
        h.Wants(s, Set(kept, voices));
        voices.local = false;
        Is(h.Check() == null && File.Exists(h.At("update\\content.json")) && !h.Has("a\\three.bin", two1),
           "a list with less: nothing to bring");
        h.Wants(s, full);
        Is(h.Check().AskOptional, "still to be asked");
        s.Took();
        h.Apply(false);
        Is(!s.Took().Contains("arte") && !Directory.Exists(h.At("rt\\case3d")) && h.Check() == null &&
               h.Check(true) == null,
           "refused");
        Is(h.Check(true, true)?.Download == Weight(art), "and wanted after all");
        h.Apply(true);
        Is(s.Took() == "arte" && File.Exists(h.At("rt\\case3d\\cover.png")) && h.Check(true) == null, "the art");
        File.Delete(h.At("rt\\case3d\\cover.png"));
        Is(h.Check()?.Download == Weight(art), "the answer is remembered");
    }

    // no room, no tool: told before anything is downloaded
    static void NoRoom(Server s)
    {
        h = new Home();
        mods.unpacked = 1L << 60;
        h.Wants(s, full);
        before = h.Shot();
        why = Why(() => h.Apply());
        Is(why.StartsWith("E203") && s.Took().StartsWith("dados-") && h.Shot() == before, "no room: " + why);
        mods.unpacked = two2.Length + two1.Length;
        mods.codec = "zstd";
        h.Wants(s, full);
        h.Put("bin\\tools\\zstd.exe", two1);
        why = Why(() => h.Apply());
        Is(why.StartsWith("E402") && why.Contains("zstd.exe") && !s.Took().Contains("mods") &&
               !File.Exists(h.At("bin\\tools\\zstd.exe")),
           "a tool that is not the listed one: " + why);
        mods.codec = "none";

        // a new install is at its own list from the start
        h.Wants(s, full);
        h.Apply();
        var d = Core.Read<ContentDescriptor>(h.At(ContentUpdater.DescriptorFile));
        Directory.Delete(h.At("update"), true);
        ContentUpdater.Fresh(h.Root, d.manifest, s.Files[d.manifest], false);
        s.Took();
        Is(h.Check() == null && s.Asked.Count == 0, "a new install");
    }

    static int Main(string[] args)
    {
        work = args[0];
        DataPacks.RetryWait = 2;
        Lang.Code = "pt-br";
        using (var s = new Server())
        {
            kept = Make(s, "kept", ("mods/a/one.bin", same));
            tex = Make(s, "hd", ("textures/t.rkz", hd));
            mods = Make(s, "mods", ("mods/a/two.bin", two2), ("mods/a/three.bin", two1));
            config = Make(s, "config", ("Config/gamecontrollerdb.saved.txt", map2), ("Config/pad.txt", map2));
            voices = Cut(s, "voices", 2, ("mods/v/1.bin", voice), ("mods/v/deep/er/2.bin", two1));
            end = Make(s, "end", ("mods/j/x.tail", tail));
            art = Make(s, "arte", ("caixa3d/cover.png", two1));
            editions = Core.Regions
                           .Select(r =>
                                   {
                                       var p = Make(s, "only-" + r, ("mods/r/" + r + ".bin", Bytes(r, 3000)));
                                       p.region = r;
                                       return p;
                                   })
                           .ToArray();
            full = Set(new[] { kept, tex, mods, config, voices, end, art }.Concat(editions).ToArray());
            full.joins = new List<JoinEntry> { new JoinEntry { path = "mods/j/x.bin", prefix = "mods/a/one.bin",
                                                               prefix_bytes = 100000, tail = "mods/j/x.tail",
                                                               bytes = joined.Length, sha256 = Hash.Of(joined) } };
            OnlyHttps(s);
            EachEdition(s);
            Damaged(s);
            Newer(s);
            NetworkCut(s);
            Different(s);
            PowerCuts(s);
            GameOpen(s);
            LocalPacks(s);
            OptionalArt(s);
            NoRoom(s);
        }

        foreach (string code in Lang.Codes)
        {
            Lang.Code = code;
            foreach (
                string x in new[] {
                    ContentUpdater.Reading, ContentUpdater.Placing, ContentUpdater.CloseGame, ContentUpdater.Changing,
                    ContentUpdater.NoTool, ContentUpdater.OtherList, "CONTEÚDO NOVO", "CONTEÚDO NOVO: {0} PARA BAIXAR",
                    "BAIXAR  ·  {0}", "ATUALIZAR O CONTEÚDO", "PARAR  ·  {0}%", "CONTEÚDO DO JOGO",
                    "Há {0} para baixar. Seus saves, ajustes e mods ficam como estão, e dá para jogar enquanto baixa.",
                    "Parado. O que já foi baixado fica guardado e continua daqui.", "CONTEÚDO ATUALIZADO",
                    "Conteúdo atualizado. Os arquivos que você tinha mudado estão guardados em {0}.",
                    "Baixar também as capas, a caixa 3D e os rostos em HD do Codec? São opcionais."
                })
                Is(code == "pt-br" || Lang.S(x) != x && Lang.S(x).Contains("{0}") == x.Contains("{0}"),
                   code + ": " + x);
        }
        Console.WriteLine(
            "PASS: " + checks +
            " checks: the four editions, equal and damaged files, cuts, other parts and lists, undone, the power, the game open, local packs, the art");
        return 0;
    }
}
