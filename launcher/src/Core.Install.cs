// MGSTT 2.1 - installing: copying and hashing the discs' files, the data packs, the free space, checking a layout.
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
    static int Fill(Stream s, byte[] b)
    {
        int n = 0;
        for (int k; n < b.Length && (k = s.Read(b, n, b.Length - n)) > 0;) n += k;
        return n;
    }

    // one pass: read, hash and write together (the old way read every file three times). A large file in blocks: while one
    // is hashed and written, the next is read
    static string CopyHashing(string from, string to, Progress pr, CancellationToken ct)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(to));
        const int kBlock = 4 << 20;
        using var sha = Sha();
        using (var src = DiscImage.Open(from)) using (var dst = new FileStream(to, FileMode.CreateNew, FileAccess.Write,
                                                                               FileShare.None, 4096,
                                                                               FileOptions.SequentialScan))
        {
            long length = src.Length, total = 0;
            bool large = length > kBlock;
            byte[] now = new byte[large ? kBlock : (int)Math.Max(1, length)], next = large ? new byte[kBlock] : null;
            if (large) dst.SetLength(length);  // (its place on the disk in one piece)
            for (int n = Fill(src, now); n > 0;)
            {
                ct.ThrowIfCancellationRequested();
                int size = n;
                n = 0;
                if (!large)
                {
                    sha.TransformBlock(now, 0, size, null, 0);
                    dst.Write(now, 0, size);
                    n = Fill(src, now);  // (nothing, unless it grew)
                }
                else
                {
                    byte[] block = now, after = next;
                    var hash = Task.Run(() =>
                                        { sha.TransformBlock(block, 0, size, null, 0); });
                    var read = Task.Run(() => size == kBlock ? Fill(src, after) : 0);
                    Exception failed = null;
                    try
                    {
                        dst.Write(block, 0, size);
                    }
                    catch (Exception e)
                    {
                        failed = e;
                    }
                    try
                    {
                        Task.WaitAll(hash, read);  // (both ended, whatever happened, before their files close)
                    }
                    catch (AggregateException e)
                    {
                        failed = failed ?? e.InnerException;
                    }
                    if (failed != null) System.Runtime.ExceptionServices.ExceptionDispatchInfo.Capture(failed).Throw();
                    n = read.Result;
                    next = block;
                    now = after;
                }
                total += size;
                Interlocked.Add(ref pr.Done, size);
            }
            if (large && total != length) dst.SetLength(total);
            sha.TransformFinalBlock(now, 0, 0);
        }
        File.SetLastWriteTimeUtc(to, File.GetLastWriteTimeUtc(from));
        return BitConverter.ToString(sha.Hash).Replace("-", "").ToLowerInvariant();
    }
    public static DataManifest Data(out string src)
    {
        if (!s_dataTried)
        {
            s_dataTried = true;
            s_dataSrc = DataPacks.Source();
            if (s_dataSrc != null)
            {
                DataPacks.Expected(out s_dataName, out string sha);
                s_dataRaw = DataPacks.Raw(s_dataSrc, s_dataName);
                s_data = DataPacks.Parse(s_dataRaw, sha);
            }
        }
        src = s_dataSrc;
        return s_data;
    }

    public static long NeededBytes(Bundle b, DiscEntry r, string d1, string d2)
    {
        long n = b.files.Where(x => string.IsNullOrEmpty(x.region) || x.region == r.region).Sum(x => x.bytes) +
                 Math.Max(DiscImage.GcSize, DiscImage.Length(d1)) + Math.Max(DiscImage.GcSize, DiscImage.Length(d2));
        var m = Data(out _);
        return m == null ? n : n + DataPacks.UnpackedBytes(m, r.region) + DataPacks.DownloadBytes(m, r.region);
    }

    // the room still to be asked for: what an install there that did not finish has downloaded is on the disk already
    public static long RoomFor(Bundle b, DiscEntry r, string d1, string d2, string dest)
    {
        var m = Data(out string src);
        return NeededBytes(b, r, d1, d2) - DataPacks.Downloaded(src, m, r.region, Path.GetFullPath(dest));
    }

    // An install ended from outside (a power cut, the process closed) leaves its ".stage-<id>" folder next to the
    // destination, as large as the game: the next install there clears it first. The one another installer is still
    // filling has its mark open, so Windows does not let it be renamed, and it stays.
    const string kStageMark = ".instalando";
    static void SweepStages(string dest)
    {
        string parent = Path.GetDirectoryName(dest), name = Path.GetFileName(dest) + ".stage-";
        if (string.IsNullOrEmpty(parent) || !Directory.Exists(parent)) return;
        foreach (string d in Directory.GetDirectories(parent, name + "*")) try
            {
                string id = Path.GetFileName(d).Substring(name.Length);
                bool old = id.EndsWith(".old", StringComparison.Ordinal);
                if (!Guid.TryParseExact(old ? id.Substring(0, id.Length - 4) : id, "N", out _)) continue;
                if ((File.GetAttributes(d) & FileAttributes.ReparsePoint) != 0) continue;
                string gone = old ? d : d + ".old";
                if (!old) Directory.Move(d, gone);
                Directory.Delete(gone, true);
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
    }

    // The finished folder gets its name. Windows refuses that while any other program has a single file of it open, and an
    // antivirus or the search index reads new files for a moment: asked again for a minute before the install is given up.
    public const string Busy =
        "Outro programa está usando a pasta {0} (um antivírus, talvez). Feche-o e tente de novo: o que foi baixado fica guardado.";
    static void GiveItsName(string from, string to, CancellationToken ct)
    {
        for (int tries = 0;; tries++) try
            {
                Directory.Move(from, to);
                return;
            }
            catch (Exception e) when ((e is IOException || e is UnauthorizedAccessException) &&
                                      Directory.Exists(from) && !Directory.Exists(to))
            {
                Err.Ignore(e);
                ct.ThrowIfCancellationRequested();
                if (tries >= 120) throw Err.E(905, Lang.F(Busy, from));
                Thread.Sleep(500);
            }
    }

    // ---------- the new version over an older one ----------
    // It is made whole beside the old folder, like any install; then it takes a copy of the player's Profile (saves, save
    // states, settings, achievements), and only then the two folders change names. The old version stays next to it, as
    // "<folder> (<version>)": nothing in it is changed or deleted, and to go back is to give it its name again.
    public const string OldNewer = "Essa pasta tem uma versão mais nova ({0}). Escolha uma pasta nova.";
    public const string OldOther =
        "Essa pasta tem a edição {0} e os discos são de outra edição. Escolha uma pasta nova.";
    public const string OldOpen = "Feche o jogo e o launcher dessa pasta antes de atualizar.";
    public static Installed InstalledAt(string dest)
    {
        try
        {
            return !string.IsNullOrWhiteSpace(dest) && File.Exists(Path.Combine(dest, "installation.json"))
                       ? VerifyLayout(dest)
                       : null;
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
            return null;
        }
    }
    // (from the launcher there: a folder never updated has no record of its version)
    static string VersionAt(string dest)
    {
        string v = null;
        try
        {
            v = FileVersionInfo.GetVersionInfo(Safe(dest, "MGSTT.exe")).FileVersion;
        }
        catch (FileNotFoundException ignored)
        {
            Err.Ignore(ignored);
        }
        v = new string((v ?? "").Trim().Where(c => char.IsLetterOrDigit(c) || c == '.' || c == '-').ToArray());
        if (v.Split('.').Length == 4 && v.EndsWith(".0", StringComparison.Ordinal)) v = v.Substring(0, v.Length - 2);
        return v == "" ? "2.1" : v;
    }
    static void MayReplace(string dest, Installed old)
    {
        string v = VersionAt(dest);
        if (Updater.Compare(v, Updater.CurrentVersion) > 0) throw Err.E(202, Lang.F(OldNewer, v));
        foreach (string f in new[] { "MGSTT.exe", old.exe }) try
            {
                if (File.Exists(Safe(dest, f)))
                    using (new FileStream(Safe(dest, f), FileMode.Open, FileAccess.Read, FileShare.None)) {}
            }
            catch (IOException)
            {
                throw Err.E(207, Lang.S(OldOpen));
            }
    }
    static void TakeProfile(string dest, Installed old, string stage, CancellationToken ct)
    {
        string Sum(string p)
        { using (var s = Sha()) using (var i = File.OpenRead(p)) return BitConverter.ToString(s.ComputeHash(i)); }
        string from = Safe(dest, old.profile), to = Safe(stage, "Profile");
        foreach (string f in Directory.EnumerateFiles(from, "*", SearchOption.AllDirectories))
        {
            string rel = f.Substring(from.Length + 1);
            if (rel.Equals("logs\\install-times.txt", StringComparison.OrdinalIgnoreCase))
                continue;  // (this install's own)
            string dst = Path.Combine(to, rel);
            Directory.CreateDirectory(Path.GetDirectoryName(dst));
            ct.ThrowIfCancellationRequested();
            File.Copy(f, dst, true);
            if (Sum(f) != Sum(dst))  // (once more, as with the packs: a bit that flips on its way)
            {
                File.Copy(f, dst, true);
                if (Sum(f) != Sum(dst)) throw Err.E(205, "Montagem conferida falhou: Profile\\" + rel);
            }
        }
        SpanishVoices.Keep(dest, stage, old.region);
    }
    static string KeptAs(string dest)
    {
        string name = dest + " (" + VersionAt(dest) + ")", free = name;
        for (int i = 2; Directory.Exists(free) || File.Exists(free); i++) free = name + " " + i;
        return free;
    }

    // disc n copied into the new installation and checked: the editions it can be, of those left (cands)
    static List<DiscEntry> PutDisc(int n, string src, string to, List<DiscEntry> cands, Installed old, Progress pr,
                                   CancellationToken ct)
    {
        pr.Begin("disc " + n + ": copied and checked", DiscImage.Length(src));
        pr.Phase = n == 1 ? "Copiando e conferindo o Disco 1" : "Copiando e conferindo o Disco 2";
        string h = CopyHashing(src, to, pr, ct);
        var same = cands.Where(x => (n == 1 ? x.d1 : x.d2) == h).ToList();
        if (same.Count == 0)
        {
            pr.Phase = n == 1 ? "Conferindo o conteúdo do Disco 1" : "Conferindo o conteúdo do Disco 2";
            long len = new FileInfo(to).Length;
            Interlocked.Add(ref pr.Total, len);
            pr.StageBytes += len;
            string k = DiscCheck.Content(to, pr, ct);
            same = cands.Where(x => DiscCheck.IsContent(x.region, n, k)).ToList();
            // the Japanese and the Korean discs share an ID: a disc of the other one is not a "changed" dump
            string other = DiscCheck.RegionOf(k);
            if (same.Count == 0 && n == 2 && other != null)
                throw Err.E(
                    116,
                    Lang.F(
                        "O Disco 1 é da edição {0} e o Disco 2 é da edição {1}: os dois precisam ser da mesma edição.",
                        DiscCheck.RegionName(cands[0].region), DiscCheck.RegionName(other)));
            if (same.Count == 0) throw Err.E(113, DiscCheck.Mismatch(n, to));
        }
        if (old != null && !same.Any(x => x.region == old.region))
            throw Err.E(202, Lang.F(OldOther, DiscCheck.RegionName(old.region)));
        // a trimmed image (NKit, scrubbed, cut after the last file) is made whole again: the game's reads
        // are rounded up to the drive's blocks, and a read past the end of the file is the dvdfs "out of file" FATAL
        if (new FileInfo(to).Length < DiscImage.GcSize)
            using (var pad = new FileStream(to, FileMode.Open, FileAccess.Write, FileShare.None))
                pad.SetLength(DiscImage.GcSize);
        return same;
    }

    // the package's own files, each checked as it is copied
    static void PutProgram(List<FileEntry> entries, string stage, Progress pr, CancellationToken ct)
    {
        bool seeks = Seeks(stage);
        string payload = Safe(Root, "payload");
        var bad = new ConcurrentBag<string>();
        Parallel.ForEach(entries.OrderByDescending(x => x.bytes),
                         new ParallelOptions { MaxDegreeOfParallelism = seeks ? 2 : 4, CancellationToken = ct },
                         x =>
                         {
                             string src = Safe(payload, x.path);
                             if (new FileInfo(src).Length != x.bytes)
                             {
                                 bad.Add(x.path);
                                 return;
                             }
                             if (CopyHashing(src, Safe(stage, StorePath(x.path)), pr, ct) != x.sha256) bad.Add(x.path);
                         });
        if (!bad.IsEmpty)
            throw Err.E(
                204,
                Lang.F(
                    "Arquivo do instalador corrompido ou faltando: {0}. Extraia o zip de novo (download incompleto, ou o antivírus apagou algo).",
                    bad.First()));
    }

    // the finished folder takes its name; over an older version, that one is kept beside it
    static void PutInPlace(ref string stage, string dest, bool over, Progress pr, CancellationToken ct)
    {
        if (over)
        {
            // (the new folder shows first that nothing holds it: the old one leaves its place only for the moment
            // between two names. ".old": what SweepStages clears, should the power go right here)
            GiveItsName(stage, stage + ".old", ct);
            stage += ".old";
            string kept = KeptAs(dest);
            GiveItsName(dest, kept, ct);
            try
            {
                GiveItsName(stage, dest, CancellationToken.None);
            }
            catch
            {
                GiveItsName(kept, dest, CancellationToken.None);  // (the old version where it was)
                throw;
            }
            pr.Kept = kept;
        }
        else
            GiveItsName(stage, dest, ct);
    }

    // whether Windows takes the whole path of each of these files in this folder: 259 letters, and 247 for a folder's.
    // rt\\ goes before some, and a file being written has a few letters more
    public static bool Fits(string folder, IEnumerable<string> paths)
    {
        const int More = 12;
        return paths.All(p => folder.Length + 1 + p.Length + More < 260 &&
                              folder.Length + 1 + p.Replace('\\', '/').LastIndexOf('/') + More < 248);
    }

    public static Installed Install(string dest, string d1, string d2, Progress pr, CancellationToken ct,
                                    bool upgrade = false)
    {
        var b = LoadBundle();
        if (b.status != "private-review" && b.status != "beta") throw Err.E(205, "Pacote não suportado");
        if (string.IsNullOrWhiteSpace(dest)) throw Err.E(201, Lang.S("Escolha a pasta de destino"));
        dest = Path.GetFullPath(dest);
        dest = dest.TrimEnd('\\');
        var old = upgrade ? InstalledAt(dest) : null;
        if (old == null && (Directory.Exists(dest) || File.Exists(dest)))
            throw Err.E(202, Lang.S("Escolha uma pasta nova: nada existente é sobrescrito (os saves ficam seguros)"));
        if (old != null) MayReplace(dest, old);
        var cands = Candidates(b, d1, d2);
        DiscCheck.Inspect(d1);
        DiscCheck.Inspect(d2);
        SweepStages(dest);
        long need = cands.Max(c => NeededBytes(b, c, d1, d2));
        long room = cands.Max(c => RoomFor(b, c, d1, d2, dest));
        var drive = new DriveInfo(Path.GetPathRoot(dest));
        if (drive.AvailableFreeSpace < room + (256L << 20))
            throw Err.E(203,
                        Lang.F("Espaço insuficiente em {0}: precisa de {1:0.0} GB", drive.Name, room / 1073741824.0));
        string stage = dest + ".stage-" + Guid.NewGuid().ToString("N");
        // (it would stop there all the same, after gigabytes of copies)
        if (!Fits(stage, b.files.Select(f => f.path).Concat(DataPacks.Paths(Data(out _)))))
            throw new PathTooLongException();
        Directory.CreateDirectory(stage);
        FileStream mark = null;
        try
        {
            mark = new FileStream(Path.Combine(stage, kStageMark), FileMode.CreateNew, FileAccess.Write, FileShare.None,
                                  1, FileOptions.DeleteOnClose);
            pr.Total = need;
            pr.Done = 0;
            pr.Stage = 0;
            pr.Stages = Data(out _) == null ? 3 : 4;  // (the two discs, the program, the data)
            // the discs first: the edition is known for sure only after their hash, and a wrong dump fails early
            // the reference dump is known by its bytes at once; any other (full ISO, NKit, trimmed) by its content, and
            // a disc that is not the game's stops here, before the other disc and the data
            for (int n = 1; n <= 2; n++)
                cands = PutDisc(n, n == 1 ? d1 : d2, Safe(stage, "Discs\\Disc " + n + ".iso"), cands, old, pr, ct);
            var r = cands[0];
            var entries = b.files.Where(x => string.IsNullOrEmpty(x.region) || x.region == r.region).ToList();
            if (!entries.Any(x => x.path == r.exe) || !entries.Any(x => x.path == "MGSTT.exe"))
                throw Err.E(205, Lang.S("Pacote incompleto"));
            var data = Data(out string dataSrc);
            pr.Total =
                pr.Done + entries.Sum(x => x.bytes) +
                (data == null ? 0 : DataPacks.DownloadBytes(data, r.region) + DataPacks.UnpackedBytes(data, r.region));
            pr.Phase = "Instalando a edição " + r.region;
            pr.Begin("the program", entries.Sum(x => x.bytes));
            PutProgram(entries, stage, pr, ct);
            // the game's data: the required packs (downloaded or next to the installer), checked, and the mods made
            // from the player's own discs
            if (data != null)
            {
                pr.Begin("the data", DataPacks.DownloadBytes(data, r.region) + DataPacks.UnpackedBytes(data, r.region));
                entries.AddRange(DataPacks.Install(dataSrc, data, r.region, stage, pr, ct));
            }
            pr.End();
            pr.Phase = "Preparando o perfil";
            Directory.CreateDirectory(Safe(stage, "Profile"));
            // the language chosen on the installer's first screen: the game's and the launcher's (Lang.cs)
            File.WriteAllText(Safe(stage, "Profile\\settings.ini"),
                              "language=" + Lang.Code + "\nbackend=1\ncheck_updates=0\n", new UTF8Encoding(false));
            Lang.SetIni(Safe(stage, "Profile"), "ui_language", Lang.Code);
            if (old != null) TakeProfile(dest, old, stage, ct);
            pr.Without = DataPacks.Without(data, r.region);
            var inst = new Installed { version = "2.1",
                                       region = r.region,
                                       exe = r.exe,
                                       disc1 = "Discs\\Disc 1.iso",
                                       disc2 = "Discs\\Disc 2.iso",
                                       profile = "Profile" };
            File.WriteAllText(Safe(stage, "installed-resources.json"), Json.Serialize(entries),
                              new UTF8Encoding(false));
            File.WriteAllText(Safe(stage, "installation.json"), Json.Serialize(inst), new UTF8Encoding(false));
            // (the art: refused, or taken when there was some to take; else the launcher asks once there is)
            if (data != null)
                ContentUpdater.Fresh(stage, s_dataName, s_dataRaw,
                                     !DataPacks.WithOptional                                   ? false
                                     : DataPacks.For(data, r.region).Any(DataPacks.IsOptional) ? true
                                                                                               : (bool?)null);
            Directory.CreateDirectory(Safe(stage, "rt"));
            // how long each stage took, for the report a player may send
            Directory.CreateDirectory(Safe(stage, "Profile\\logs"));
            File.WriteAllLines(Safe(stage, "Profile\\logs\\install-times.txt"), pr.Times);
            mark.Dispose();
            PutInPlace(ref stage, dest, old != null, pr, ct);
            DataPacks.DropDownloads(dest);
            Tidy(dest);  // (2.1.3) the README; nothing hidden
            pr.Phase = "Instalação concluída";
            return inst;
        }
        catch
        {
            mark?.Dispose();
            try
            {
                if (Directory.Exists(stage)) Directory.Delete(stage, true);
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
            throw;
        }
    }

    public static Installed VerifyLayout(string root)
    {
        var a = Read<Installed>(Safe(root, "installation.json"));
        if (a.version != "2.1" || !Regions.Contains(a.region)) throw Err.E(206, Lang.S("Instalação inválida"));
        foreach (string p in new[] { a.exe, a.disc1, a.disc2, a.profile + "\\settings.ini",
                                     "Data\\Config\\gamecontrollerdb.saved.txt" })
            if (!File.Exists(Safe(root, p))) throw Err.E(206, Lang.S("Faltando: ") + p);
        return a;
    }
}
