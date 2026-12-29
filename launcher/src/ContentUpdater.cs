// MGSTT 2.1 - the content of an installation (mods, voices, textures) brought to the set its version names, by the
// launcher itself: no installer, and the discs are the ones already installed. The program's own files come from GitHub
// (Updater.cs), and with them the descriptor, Data\Config\content.json: the server, the manifest's name there and its SHA-256:
//   { "format": 1, "manifest": "dados-....json", "sha256": "...", "url": "https://..." }
//
// What is downloaded: the packs with a file that is missing here or is not the manifest's (its real SHA-256 is read; a
// record is not enough). A pack marked "local" is never asked of the server: what the player has of it stays, and then nothing
// older is taken away either. The optional art goes by what the player chose when installing.
// How it goes in: everything is unpacked, made from the installation's own discs and checked in update\content.stage-<id>.
// Only then do the files change places, one by one; the ones before wait in update\content.backup, and the list of what
// moves is in update\content-undo.json first. Whatever ends it there, the next start puts all of them back (Recover).
// Downloads stay in update\content.baixando and go on from where they stopped.
// The player's own: Profile, mods that are not ours and controller mappings they changed are never touched; Otacon's lines
// imported from their disc go on into the new file; one of our files that they had changed is kept in update\content-kept.
// update\content.json, apart from the program's version: the manifest this content is at. It is written last.
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading;
using System.Web.Script.Serialization;

class ContentDescriptor
{
    public int format { get; set; }
    public string manifest { get; set; }
    public string sha256 { get; set; }
    public string url { get; set; }
}
class ContentState
{
    public string manifest { get; set; }
    public string sha256 { get; set; }
    public bool? optional { get; set; }  // whether the optional art is part of it (null: this player was never asked)
    public string at { get; set; }
}
class ContentMove
{
    public string path { get; set; }  // as in the record (Data\mods\...)
    public bool put { get; set; }  // a new file goes there
    public bool had { get; set; }  // there was one: it waits in the backup
    public bool mine { get; set; }  // the player had changed it: it waits, and stays, in the kept folder
}
class ContentUndo
{
    public string kept { get; set; }
    public List<ContentMove> moves { get; set; }
}

// what an installation is to have, and what of it is not here
sealed class ContentPlan
{
    public Dictionary<string, FileEntry> Wanted;  // every file, by its path in the record
    public DataManifest Fetch;  // the packs, patches and joins that bring what is missing
    public HashSet<string> Put = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
    public List<string> Old = new List<string>();  // ours from before, that this content no longer has
    public HashSet<string> Mine = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
    public List<string> LeftOut = new List<string>();  // packs only the player can have
    public bool Optional, AskOptional;  // the art is in; nobody asked this player yet
    public long Download, Room;
    public string Kept;  // where the files the player had changed are now
    public bool Nothing => Put.Count == 0 && Old.Count == 0;
}

static class ContentUpdater
{
    public const string DescriptorFile = "Data\\Config\\content.json";
    const string RecordFile = "installed-resources.json", StateFile = "update\\content.json",
                 CopyFile = "update\\content-manifest.json", UndoFile = "update\\content-undo.json",
                 DoorFile = "update\\content.lock", LogFile = "update\\content-log.txt",
                 BackupDir = "update\\content.backup", KeptDir = "update\\content-kept", Work = "update\\content",
                 ConfigDir = "Data\\Config\\";
    const string Voices = "Data\\mods\\voice-es\\disc1\\demo.dat";

    // the free tools that open the packs (their licenses in LICENCAS): they come with the update, and run only as they are here
    public const string ToolsDir = "bin\\tools";
    public static readonly Dictionary<string, string> Tools =
        new Dictionary<string,
                       string> { ["zstd.exe"] = "059bf21f741cc615670a9c9d14b8b3d6a31d07d02c1dc4b7ea7e7682ff8d8b81",
                                 ["libzstd.dll"] = "a4a29141c6dc489c59c260b5d4f781c195cea11ed231ee0cbfc6d3803b0708b7",
                                 ["xzdec.exe"] = "f79e864d34875d4a435a57660feba197306f64b95767fef8b9387f4fc7ea04ce",
                                 ["liblzma-5.dll"] = "0f69f59022c350bb1afd15a8ba68aa41aff32db73ba7f6776c1633e6d0b1df4b",
                                 ["xdelta.exe"] = "6855c01cf4a1662ba421e6f95370cf9afa2b3ab6c148473c63efe60d634dfb9a" };

    // the keys of Lang.cs
    public const string Reading = "Conferindo os arquivos do jogo";
    public const string Placing = "Trocando os arquivos";
    public const string CloseGame = "Feche o jogo para terminar a atualização";
    public const string Changing = "O conteúdo do jogo está sendo atualizado: espere terminar.";
    public const string NoTool =
        "Falta uma ferramenta do launcher, ou ela mudou: {0}. Clique em VERIFICAR para baixá-la de novo.";
    public const string OtherList =
        "A lista de conteúdo do servidor não é a desta versão. Nada foi mudado: tente mais tarde.";

    static JavaScriptSerializer Json => new JavaScriptSerializer { MaxJsonLength = int.MaxValue };
    static string In(string root, string rel) => Core.Safe(root, rel);
    static T Read<T>(string p)
        where T : class => File.Exists(p) ? Json.Deserialize<T>(File.ReadAllText(p)) : null;
    static byte[] Text(object o) => new UTF8Encoding(false).GetBytes(Json.Serialize(o));
    // whole and on the disk before it has its name
    static void Write(string p, byte[] b)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(p));
        string temp = p + ".tmp";
        using (var f = new FileStream(temp, FileMode.Create, FileAccess.Write, FileShare.None))
        {
            f.Write(b, 0, b.Length);
            f.Flush(true);
        }
        if (File.Exists(p))
            File.Replace(temp, p, null);
        else
            File.Move(temp, p);
    }
    static void Log(string root, string line)
    {
        try
        {
            string p = In(root, LogFile);
            if (File.Exists(p) && new FileInfo(p).Length > 512 << 10) File.Delete(p);
            File.AppendAllText(p, DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss") + " " + line + "\r\n");
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
    }

    // ---------- what this version wants, and what is here ----------
    static ContentDescriptor Descriptor(string root)
    {
        var d = Read<ContentDescriptor>(In(root, DescriptorFile));
        return d == null || d.format != 1 || string.IsNullOrWhiteSpace(d.manifest) ||
                       string.IsNullOrWhiteSpace(d.url) || d.sha256 == null || d.sha256.Length != 64 ||
                       !d.sha256.All(Uri.IsHexDigit)
                   ? null
                   : d;
    }
    static PackSource From(string root, Installed inst, ContentDescriptor d) => new PackSource {
        Local = Path.Combine(root, "pacotes"),
        Tools = In(root, ToolsDir),
        Url = d.url,
        Name = d.manifest,
        Sha256 = d.sha256.ToLowerInvariant(),
        Disc = n => In(root, n == 1 ? inst.disc1 : inst.disc2)
    };
    // the manifest, from the copy kept here or from the server: in both cases only the one with that SHA-256
    static DataManifest Manifest(string root, PackSource at)
    {
        string copy = In(root, CopyFile);
        if (File.Exists(copy)) try
            {
                return DataPacks.Parse(File.ReadAllBytes(copy), at.Sha256);
            }
            catch (MgsError ignored)
            {
                Err.Ignore(ignored);  // (another version's)
            }
        byte[] raw = DataPacks.Raw(DataPacks.Source(at), at.Name);
        DataManifest m;
        try
        {
            m = DataPacks.Parse(raw, at.Sha256);
        }
        catch (MgsError e) when (e.Code == 209)
        {
            throw Err.E(209, Lang.S(OtherList));
        }
        Write(copy, raw);
        return m;
    }

    static List<FileEntry> Record(string root) => Read<List<FileEntry>>(In(root, RecordFile)) ?? new List<FileEntry>();
    static bool IsOurs(string path) => path.StartsWith("Data\\", StringComparison.OrdinalIgnoreCase) &&
                                       !path.Equals(DescriptorFile, StringComparison.OrdinalIgnoreCase);
    static Dictionary<string, FileEntry> Ours(List<FileEntry> record)
    {
        var d = new Dictionary<string, FileEntry>(StringComparer.OrdinalIgnoreCase);
        foreach (var f in record)
            if (IsOurs(f.path.Replace('/', '\\'))) d[f.path.Replace('/', '\\')] = f;
        return d;
    }

    sealed class Origin
    {
        public FileEntry File;
        public Pack Pack;
        public PatchEntry Patch;
        public JoinEntry Join;
    }
    // every file one edition's content has, with what it is made from; count: the packs that count
    static Dictionary<string, Origin> Files(DataManifest m, string region, Func<Pack, bool> count)
    {
        var d = new Dictionary<string, Origin>(StringComparer.OrdinalIgnoreCase);
        void Add(string rel, long bytes, string sha, string of, Origin o)
        {
            string p = DataPacks.DataPath(rel);
            o.File = new FileEntry { path = p, sha256 = sha.ToLowerInvariant(), region = of ?? "", bytes = bytes };
            d[p] = o;
        }
        var packs = m.packs.Where(p => (string.IsNullOrEmpty(p.region) || p.region == region) && count(p)).ToList();
        foreach (var p in packs)
            foreach (var f in p.files) Add(f.path, f.bytes, f.sha256, p.region, new Origin { Pack = p });
        foreach (var e in m.patches)
        {
            var f = e.from.FirstOrDefault(x => x.region == region);
            var p = f == null ? null : packs.FirstOrDefault(x => x.name == (f.pack ?? "patch-" + region));
            if (p != null) Add(e.path, e.bytes, e.sha256, region, new Origin { Pack = p, Patch = e });
        }
        foreach (var j in m.joins ?? new List<JoinEntry>())
        {
            if (!d.TryGetValue(DataPacks.DataPath(j.tail), out var tail)) continue;
            d.Remove(DataPacks.DataPath(j.tail));
            Add(j.path, j.bytes, j.sha256, "", new Origin { Pack = tail.Pack, Join = j });
        }
        return d;
    }

    // The optional art: as the player chose here, or as the installation shows. One that has the HD textures was asked, and
    // said no if the art is not there; the installer of 2.1.11 had neither to give, so nobody knows: in, and asked.
    static bool Optional(string root, DataManifest m, Dictionary<string, FileEntry> ours, out bool ask)
    {
        ask = false;
        var s = Read<ContentState>(In(root, StateFile));
        if (s?.optional != null) return s.optional.Value;
        bool Has(Func<Pack, bool> which) =>
            m.packs.Where(which).Any(p => p.files.Any(f => ours.ContainsKey(DataPacks.DataPath(f.path))));
        if (Has(DataPacks.IsOptional)) return true;
        ask = !Has(p => p.name == "hd");
        return ask;
    }

    // There: whether each file is there. Listed: and is the one the record says. Read: and what is in it.
    enum Look
    {
        There,
        Listed,
        Read
    }
    static ContentPlan Plan(string root, Installed inst, DataManifest m, PackSource at, bool? optional, Look look,
                            Progress pr, CancellationToken cancel)
    {
        var plan = new ContentPlan();
        var ours = Ours(Record(root));
        plan.Optional = optional ?? Optional(root, m, ours, out plan.AskOptional);
        bool Chosen(Pack p) => plan.Optional || !DataPacks.IsOptional(p);
        var here = new HashSet<Pack>(DataPacks.For(m, inst.region, at).Where(Chosen));
        var wanted = Files(m, inst.region, here.Contains);
        plan.Wanted = wanted.ToDictionary(x => x.Key, x => x.Value.File, StringComparer.OrdinalIgnoreCase);
        plan.LeftOut = m.packs
                           .Where(p => (string.IsNullOrEmpty(p.region) || p.region == inst.region) && Chosen(p) &&
                                       !here.Contains(p))
                           .Select(p => p.label ?? p.name)
                           .ToList();
        // what was ours and no longer is: only when all of the new content is to be here
        var old = new List<string>();
        if (plan.LeftOut.Count == 0 && look != Look.There)
        {
            var all = Files(m, inst.region, p => true);
            old = ours.Keys.Where(p => !all.ContainsKey(p) && File.Exists(Core.Placed(root, p))).ToList();
        }
        var missing = new ConcurrentBag<string>();
        var mine = new ConcurrentBag<string>();
        void One(string path)
        {
            string p = Core.Placed(root, path);
            var file = new FileInfo(p);
            wanted.TryGetValue(path, out var w);
            ours.TryGetValue(path, out var was);
            bool ourConfig = path.StartsWith(ConfigDir, StringComparison.OrdinalIgnoreCase);
            if (!file.Exists)
            {
                missing.Add(path);
                return;
            }
            if (look == Look.There) return;
            // (this very file, with the lines from the player's disc)
            bool Imported() => path.Equals(Voices, StringComparison.OrdinalIgnoreCase) &&
                               was?.sha256 == w.File.sha256 &&
                               SpanishVoices.Check(root, inst.region) == SpanishVoices.State.Done;
            if (look == Look.Listed && !ourConfig)
            {
                if (w != null && (was?.sha256 != w.File.sha256 || file.Length != w.File.bytes && !Imported()))
                    missing.Add(path);
                return;
            }
            string sha = DataPacks.ShaFile(p);
            // (read once more before it is called wrong: a bit that flips on its way is enough)
            if (w != null && sha != w.File.sha256 || w == null && sha != was.sha256) sha = DataPacks.ShaFile(p);
            Interlocked.Add(ref pr.Done, file.Length);
            bool changed = was == null || sha != was.sha256;
            if (w != null)
            {
                if (sha == w.File.sha256) return;
                if (ourConfig && changed || Imported()) return;  // (the player's own mappings)
                missing.Add(path);
            }
            if (changed) mine.Add(path);
        }
        var paths = wanted.Keys.Concat(old).ToList();
        if (look == Look.Read)
            pr.Begin("the files here",
                     paths.Select(p => new FileInfo(Core.Placed(root, p))).Where(f => f.Exists).Sum(f => f.Length));
        using (var stop = CancellationTokenSource.CreateLinkedTokenSource(cancel)) DataPacks.Lanes(
            look == Look.Read && !Core.Seeks(root) ? Math.Max(1, Math.Min(6, Environment.ProcessorCount / 2)) : 1,
            paths.Select(p => (Action)(() => One(p))), stop);
        if (look == Look.Read) pr.End();
        foreach (string p in missing)
            if (wanted.ContainsKey(p)) plan.Put.Add(p);
        plan.Old = old;
        plan.Mine.UnionWith(mine);

        var need = plan.Put.Select(p => wanted[p]).ToList();
        var packs = new HashSet<Pack>(need.Select(o => o.Pack));
        plan.Fetch = new DataManifest { version = m.version, packs = m.packs.Where(packs.Contains).ToList(),
                                        patches = need.Where(o => o.Patch != null).Select(o => o.Patch).ToList(),
                                        joins = need.Where(o => o.Join != null).Select(o => o.Join).ToList() };
        // (a disc's file is taken out to make a mod from it, about as large as the mod)
        plan.Room = DataPacks.DownloadBytes(plan.Fetch, inst.region, at) +
                    DataPacks.UnpackedBytes(plan.Fetch, inst.region, at) + plan.Fetch.patches.Sum(e => e.bytes);
        long got = plan.Fetch.packs.Count == 0 ? 0
                                               : DataPacks.Downloaded(DataPacks.Source(at), plan.Fetch, inst.region,
                                                                      Path.Combine(root, Work), at);
        plan.Download = plan.Fetch.packs.Where(p => !p.local).Sum(p => p.parts.Sum(x => x.bytes)) - got;
        plan.Room -= got;
        return plan;
    }

    // ---------- the launcher asks ----------
    static readonly object one = new object();  // (one check or update at a time)
    // What there is to bring; null: nothing, or it cannot be told now (no network). Never throws. all: every file is read,
    // not only looked for. optional: the player's answer about the art, once there is one.
    public static ContentPlan Check(string root, Installed inst, bool all, bool? optional, Progress pr,
                                    CancellationToken ct)
    {
        if (!Updater.Enabled || root == null || inst == null) return null;
        try
        {
            lock (one) return Checked(root, inst, all, optional, pr, ct);
        }
        catch (OperationCanceledException)
        {
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
        return null;
    }
    static ContentPlan Checked(string root, Installed inst, bool all, bool? optional, Progress pr, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        Recover(root);
        Sweep(root);
        var d = Descriptor(root);
        if (d == null) return null;
        var at = From(root, inst, d);
        bool done = Read<ContentState>(In(root, StateFile))?.sha256 == at.Sha256;
        var m = Manifest(root, at);
        var plan = Plan(root, inst, m, at, optional, all ? Look.Read : done ? Look.There : Look.Listed, pr, ct);
        // (nothing seems to be missing: true only once the files have been read)
        if (plan.Nothing && !done && !all) plan = Plan(root, inst, m, at, optional, Look.Read, pr, ct);
        if (!plan.Nothing) return plan;
        if (!done)
        {
            Write(In(root, RecordFile), Text(NewRecord(root, plan)));
            Write(In(root, StateFile), Text(NewState(at, plan)));
            Log(root, at.Name + ": everything was here already");
        }
        return null;
    }

    static ContentState NewState(PackSource at, ContentPlan plan) => new ContentState {
        manifest = at.Name, sha256 = at.Sha256, optional = plan.AskOptional ? (bool?)null : plan.Optional,
        at = DateTime.UtcNow.ToString("o")
    };
    // the program's files as they are listed, then the content's: the new one, and what stays of the one before
    static List<FileEntry> NewRecord(string root, ContentPlan plan)
    {
        var record = Record(root);
        var gone = new HashSet<string>(plan.Old, StringComparer.OrdinalIgnoreCase);
        var content = Ours(record)
                          .Where(x => !plan.Wanted.ContainsKey(x.Key) && !gone.Contains(x.Key) &&
                                      File.Exists(Core.Placed(root, x.Key)))
                          .Select(x => x.Value)
                          .Concat(plan.Wanted.Values)
                          .ToList();
        content.Sort((a, b) => string.CompareOrdinal(a.path, b.path));
        return record.Where(f => !IsOurs(f.path.Replace('/', '\\'))).Concat(content).ToList();
    }

    // a new install is at its own manifest from the start: every file was checked as it was written
    public static void Fresh(string stage, string name, byte[] manifest, bool? optional)
    {
        string sha;
        using (var s = Core.Sha()) sha = DataPacks.Hex(s.ComputeHash(manifest));
        Write(In(stage, CopyFile), manifest);
        Write(In(stage, StateFile), Text(new ContentState { manifest = name, sha256 = sha, optional = optional,
                                                            at = DateTime.UtcNow.ToString("o") }));
    }

    // ---------- the update ----------
    static void CheckTools(string folder)
    {
        foreach (var t in Tools)
        {
            string p = Path.Combine(folder, t.Key);
            bool Right() => File.Exists(p) && DataPacks.ShaFile(p) == t.Value;
            if (Right() || Right()) continue;
            if (File.Exists(p)) File.Delete(p);  // (never run; a file that is gone is offered again: Updater.Lost)
            throw Err.E(402, Lang.F(NoTool, t.Key));
        }
    }

    // Everything that is missing downloaded, made, checked and put in place. Whatever goes wrong is thrown, with the
    // installation as it was; what was downloaded stays for the next time. The game may be open until the files change places.
    public static ContentPlan Apply(string root, Installed inst, bool? optional, Progress pr, CancellationToken ct)
    {
        pr.Phase = Reading;
        lock (one) return Applied(root, inst, optional, pr, ct);
    }
    static ContentPlan Applied(string root, Installed inst, bool? optional, Progress pr, CancellationToken ct)
    {
        Recover(root);
        Sweep(root);
        var d = Descriptor(root);
        if (d == null) throw Err.E(206, Lang.S("Faltando: ") + DescriptorFile);
        var at = From(root, inst, d);
        var m = Manifest(root, at);
        var plan = Plan(root, inst, m, at, optional, Look.Read, pr, ct);
        string stage = Path.Combine(root, Work) + ".stage-" + Guid.NewGuid().ToString("N").Substring(0, 8);
        Directory.CreateDirectory(stage);
        try
        {
            if (plan.Fetch.packs.Count > 0)
            {
                if (plan.Fetch.patches.Count > 0 || plan.Fetch.packs.Any(p => p.codec != "none")) CheckTools(at.Tools);
                var drive = new DriveInfo(Path.GetPathRoot(Path.GetFullPath(root)));
                if (drive.AvailableFreeSpace < plan.Room + (256L << 20))
                    throw Err.E(203, Lang.F("Espaço insuficiente em {0}: precisa de {1:0.0} GB", drive.Name,
                                            plan.Room / 1073741824.0));
                // (a file joined to one that is right here already starts from a copy of it)
                foreach (string p in plan.Fetch.joins.Select(j => DataPacks.DataPath(j.prefix))
                             .Distinct()
                             .Where(p => !plan.Put.Contains(p)))
                {
                    string to = In(stage, Core.StorePath(p));
                    Directory.CreateDirectory(Path.GetDirectoryName(to));
                    File.Copy(Core.Placed(root, p), to);
                }
                long work = DataPacks.DownloadBytes(plan.Fetch, inst.region, at) +
                            DataPacks.UnpackedBytes(plan.Fetch, inst.region, at);
                pr.Total = pr.Done + work;
                pr.Begin("the new content", work);
                DataPacks.Install(DataPacks.Source(at), plan.Fetch, inst.region, stage, pr, ct, at);
                pr.End();
                CarryVoices(root, stage, inst.region, plan);
                foreach (string p in plan.Put)
                {
                    var f = new FileInfo(In(stage, Core.StorePath(p)));
                    if (!f.Exists || f.Length != plan.Wanted[p].bytes)
                        throw Err.E(205, "Montagem conferida falhou: " + p);
                }
            }
            Write(In(stage, RecordFile), Text(NewRecord(root, plan)));
            Write(In(stage, StateFile), Text(NewState(at, plan)));
            Swap(root, inst, stage, plan, pr, ct);
        }
        catch (Exception e)
        {
            Log(root,
                at.Name + ": " +
                    (e is OperationCanceledException ? "stopped" : "not done: E" + Err.CodeOf(e) + " " + e.Message));
            throw;
        }
        finally
        {
            Drop(stage);
        }
        DataPacks.DropDownloads(Path.Combine(root, Work));
        foreach (string line in pr.Times) Log(root, line);
        Log(root,
            string.Format("{0}: {1} files placed, {2} taken away, {3} of the player's kept{4}{5}", at.Name,
                          plan.Put.Count, plan.Old.Count, plan.Mine.Count, plan.Kept == null ? "" : " in " + plan.Kept,
                          plan.LeftOut.Count == 0 ? "" : "; not given away: " + string.Join(", ", plan.LeftOut)));
        return plan;
    }

    // Otacon's lines from the player's own disc (SpanishVoices.cs), into the file that replaces the one that has them
    static void CarryVoices(string root, string stage, string region, ContentPlan plan)
    {
        if (!plan.Put.Contains(Voices) || SpanishVoices.Check(root, region) != SpanishVoices.State.Done) return;
        SpanishVoices.Keep(root, stage, region);
        if (SpanishVoices.Check(stage, region) == SpanishVoices.State.Done) plan.Mine.Remove(Voices);
    }

    // ---------- the files change places ----------
    static string Saved(string root, ContentUndo u,
                        ContentMove x) => In(root, (x.mine ? KeptDir + "\\" + u.kept : BackupDir) + "\\" +
                                                       Core.StorePath(x.path));
    static void Move(string from, string to)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(to));
        for (int tries = 0;; tries++) try
            {
                File.Move(from, to);
                return;
            }
            catch (Exception e) when ((e is IOException || e is UnauthorizedAccessException) && tries < 12 &&
                                      File.Exists(from) && !File.Exists(to))
            {
                Thread.Sleep(250);  // (an antivirus reads a new file for a moment)
            }
    }
    // whether files are changing places right now: the launcher does not close meanwhile
    public static volatile bool Swapping;
    // (tests: the power goes before this step; without MGSTT_TESTS nothing calls it)
    public static int StopAt = -1;
    static int steps;
    public sealed class PowerCut : Exception
    {
    }
    [System.Diagnostics.Conditional("MGSTT_TESTS")]
    static void Step()
    {
        if (steps++ == StopAt) throw new PowerCut();
    }
    static void Swap(string root, Installed inst, string stage, ContentPlan plan, Progress pr, CancellationToken ct)
    {
        var u = new ContentUndo { kept = DateTime.Now.ToString("yyyyMMdd-HHmmss"), moves = new List<ContentMove>() };
        foreach (string p in plan.Put.OrderBy(p => p, StringComparer.Ordinal))
            u.moves.Add(new ContentMove { path = p, put = true, mine = plan.Mine.Contains(p) });
        foreach (string p in plan.Old) u.moves.Add(new ContentMove { path = p, mine = plan.Mine.Contains(p) });
        foreach (string p in new[] { RecordFile, StateFile }) u.moves.Add(new ContentMove { path = p, put = true });
        using (Hold(root, inst, pr, ct))
        {
            pr.Phase = Placing;
            pr.Begin("the files in their places", u.moves.Count);
            Swapping = true;
            try
            {
                foreach (var x in u.moves) x.had = File.Exists(Core.Placed(root, x.path));
                Write(In(root, UndoFile), Text(u));
                steps = 0;
                foreach (var x in u.moves)
                {
                    string now = Core.Placed(root, x.path);
                    Step();
                    if (x.had) Move(now, Saved(root, u, x));
                    Step();
                    if (x.put) Move(In(stage, Core.StorePath(x.path)), now);
                    Interlocked.Increment(ref pr.Done);
                }
                Core.VerifyLayout(root);
                File.Delete(In(root, UndoFile));  // (from here on it is the new content)
                pr.End();
            }
            catch (Exception e) when (!(e is PowerCut))
            {
                Undo(root);
                throw;
            }
            finally
            {
                Swapping = false;
            }
        }
        foreach (string p in plan.Old) Prune(root, Core.Placed(root, p));
        Drop(Path.Combine(root, BackupDir));
        if (u.moves.Any(x => x.had && x.mine)) plan.Kept = KeptDir + "\\" + u.kept;
    }

    // every file back where it was
    static void Undo(string root)
    {
        string list = In(root, UndoFile), backup = Path.Combine(root, BackupDir);
        ContentUndo u = null;
        try
        {
            u = Read<ContentUndo>(list);
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
        // (a list that cannot be read: what waits in the backup goes back all the same)
        if (u?.moves == null)
            u = new ContentUndo {
                kept = "-",
                moves = (Directory.Exists(backup) ? Directory.GetFiles(backup, "*", SearchOption.AllDirectories)
                                                  : new string[0])
                            .Select(f => new ContentMove { path = f.Substring(backup.Length + 1), had = true })
                            .ToList()
            };
        steps = 0;
        foreach (var x in Enumerable.Reverse(u.moves))
        {
            Step();
            string now = Core.Placed(root, x.path);
            if (x.had)
            {
                string saved = Saved(root, u, x);
                if (!File.Exists(saved)) continue;  // (it never left, or is back already)
                if (File.Exists(now)) File.Delete(now);
                Step();
                Move(saved, now);
            }
            else if (File.Exists(now))
            {
                File.Delete(now);
                Prune(root, now);
            }
        }
        File.Delete(list);
        Drop(backup);
        string kept = Path.Combine(root, KeptDir, u.kept);
        if (Directory.Exists(kept) && !Directory.EnumerateFiles(kept, "*", SearchOption.AllDirectories).Any())
            Drop(kept);
        Log(root, "an update that did not finish was undone");
    }
    // An update cut short while files changed places (a power cut, the process ended): the installation as it was before it.
    public static bool Recover(string root)
    {
        if (!File.Exists(In(root, UndoFile))) return false;
        using (var door = Door(root))
        {
            if (door == null) throw Err.E(207, Lang.S(Changing));
            if (File.Exists(In(root, UndoFile))) Undo(root);
        }
        return true;
    }

    // Files change places and the game starts through the same door, one at a time.
    static FileStream Door(string root)
    {
        string p = In(root, DoorFile);
        Directory.CreateDirectory(Path.GetDirectoryName(p));
        try
        {
            return new FileStream(p, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None, 1,
                                  FileOptions.DeleteOnClose);
        }
        catch (IOException)
        {
            return null;  // (somebody is in it)
        }
    }
    static FileStream Hold(string root, Installed inst, Progress pr, CancellationToken ct)
    {
        for (;; Thread.Sleep(400))
        {
            ct.ThrowIfCancellationRequested();
            var door = Door(root);
            if (door != null && !GameReport.GameRunning(root, inst)) return door;
            door?.Dispose();
            pr.Phase = CloseGame;
        }
    }
    // held while the game is being started (Core.Launch): never in the middle of a change, never over half of one
    public static IDisposable ForGame(string root)
    {
        try
        {
            if (!Directory.Exists(Path.Combine(root, "update"))) return null;
            var door = Door(root);
            if (door == null) throw Err.E(207, Lang.S(Changing));
            try
            {
                if (File.Exists(In(root, UndoFile))) Undo(root);
                return door;
            }
            catch
            {
                door.Dispose();
                throw;
            }
        }
        catch (
            UnauthorizedAccessException ignored)  // (a folder that cannot be written: nothing is updated there either)
        {
            Err.Ignore(ignored);
            return null;
        }
    }

    // folders left empty by files that went away, up to the store's own
    static void Prune(string root, string file)
    {
        try
        {
            string top = Path.GetFullPath(root).TrimEnd('\\');
            for (string dir = Path.GetDirectoryName(file);
                 dir.Length > top.Length && Directory.Exists(dir) && !Directory.EnumerateFileSystemEntries(dir).Any();
                 dir = Path.GetDirectoryName(dir))
            {
                string rel = dir.Substring(top.Length + 1);
                if (rel.IndexOf('\\') < 0 ||
                    rel.StartsWith("rt\\", StringComparison.OrdinalIgnoreCase) && rel.IndexOf('\\', 3) < 0)
                    return;
                Directory.Delete(dir);
            }
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
    }
    static void Drop(string dir)
    {
        try
        {
            if (Directory.Exists(dir)) Directory.Delete(dir, true);
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);  // (the next time)
        }
    }
    // what an update that was ended left behind; the downloads stay
    static void Sweep(string root)
    {
        string dir = Path.Combine(root, "update");
        if (!Directory.Exists(dir) || File.Exists(In(root, UndoFile))) return;
        foreach (string d in Directory.GetDirectories(dir, "content.stage-*")) Drop(d);
        Drop(Path.Combine(root, BackupDir));
    }
}
