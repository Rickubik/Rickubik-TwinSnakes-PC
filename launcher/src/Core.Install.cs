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
    // one pass: read, hash and write together (the old way read every file three times)
    static string CopyHashing(string from, string to, Progress pr, CancellationToken ct)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(to));
        using var sha = SHA256.Create();
        var buf = new byte[1 << 20];
        using (var src = DiscImage.Open(from)) using (var dst = new FileStream(to, FileMode.CreateNew, FileAccess.Write,
                                                                               FileShare.None, 1 << 20,
                                                                               FileOptions.SequentialScan))
        {
            int n;
            while ((n = src.Read(buf, 0, buf.Length)) > 0)
            {
                ct.ThrowIfCancellationRequested();
                sha.TransformBlock(buf, 0, n, null, 0);
                dst.Write(buf, 0, n);
                Interlocked.Add(ref pr.Done, n);
            }
            sha.TransformFinalBlock(buf, 0, 0);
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
            if (s_dataSrc != null) s_data = DataPacks.Load(s_dataSrc);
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

    public static Installed Install(string dest, string d1, string d2, Progress pr, CancellationToken ct)
    {
        var b = LoadBundle();
        if (b.status != "private-review" && b.status != "beta") throw Err.E(205, "Pacote não suportado");
        if (string.IsNullOrWhiteSpace(dest)) throw Err.E(201, Lang.S("Escolha a pasta de destino"));
        dest = Path.GetFullPath(dest);
        if (Directory.Exists(dest) || File.Exists(dest))
            throw Err.E(202, Lang.S("Escolha uma pasta nova: nada existente é sobrescrito (os saves ficam seguros)"));
        var cands = Candidates(b, d1, d2);
        DiscCheck.Inspect(d1);
        DiscCheck.Inspect(d2);
        long need = cands.Max(c => NeededBytes(b, c, d1, d2));
        var drive = new DriveInfo(Path.GetPathRoot(dest));
        if (drive.AvailableFreeSpace < need + (256L << 20))
            throw Err.E(203,
                        Lang.F("Espaço insuficiente em {0}: precisa de {1:0.0} GB", drive.Name, need / 1073741824.0));
        string stage = dest + ".stage-" + Guid.NewGuid().ToString("N");
        Directory.CreateDirectory(stage);
        try
        {
            pr.Total = need;
            pr.Done = 0;
            // the discs first: the edition is known for sure only after their hash, and a wrong dump fails early
            // the reference dump is known by its bytes at once; any other (full ISO, NKit, trimmed) by its content, and
            // a disc that is not the game's stops here, before the other disc and the data
            for (int n = 1; n <= 2; n++)
            {
                string src = n == 1 ? d1 : d2, to = Safe(stage, "Discs\\Disc " + n + ".iso");
                pr.Phase = n == 1 ? "Copiando e conferindo o Disco 1" : "Copiando e conferindo o Disco 2";
                string h = CopyHashing(src, to, pr, ct);
                var same = cands.Where(x => (n == 1 ? x.d1 : x.d2) == h).ToList();
                if (same.Count == 0)
                {
                    pr.Phase = n == 1 ? "Conferindo o conteúdo do Disco 1" : "Conferindo o conteúdo do Disco 2";
                    long len = new FileInfo(to).Length;
                    Interlocked.Add(ref pr.Total, len);
                    string k = DiscCheck.Content(to, pr, ct);
                    same = cands.Where(x => DiscCheck.KnownContent(x.region, n) == k).ToList();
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
                cands = same;
                // a trimmed image (NKit, scrubbed, cut after the last file) is made whole again: the game's reads
                // are rounded up to the drive's blocks, and a read past the end of the file is the dvdfs "out of file" FATAL
                if (new FileInfo(to).Length < DiscImage.GcSize)
                    using (var pad = new FileStream(to, FileMode.Open, FileAccess.Write, FileShare.None))
                        pad.SetLength(DiscImage.GcSize);
            }
            var r = cands[0];
            var entries = b.files.Where(x => string.IsNullOrEmpty(x.region) || x.region == r.region).ToList();
            if (!entries.Any(x => x.path == r.exe) || !entries.Any(x => x.path == "MGSTT.exe"))
                throw Err.E(205, Lang.S("Pacote incompleto"));
            var data = Data(out string dataSrc);
            pr.Total =
                pr.Done + entries.Sum(x => x.bytes) +
                (data == null ? 0 : DataPacks.DownloadBytes(data, r.region) + DataPacks.UnpackedBytes(data, r.region));
            pr.Phase = "Instalando a edição " + r.region;
            string payload = Safe(Root, "payload");
            var bad = new ConcurrentBag<string>();
            Parallel.ForEach(entries.OrderByDescending(x => x.bytes),
                             new ParallelOptions { MaxDegreeOfParallelism = 2, CancellationToken = ct },
                             x =>
                             {
                                 string src = Safe(payload, x.path);
                                 if (new FileInfo(src).Length != x.bytes)
                                 {
                                     bad.Add(x.path);
                                     return;
                                 }
                                 if (CopyHashing(src, Safe(stage, StorePath(x.path)), pr, ct) != x.sha256)
                                     bad.Add(x.path);
                             });
            if (!bad.IsEmpty)
                throw Err.E(
                    204,
                    Lang.F(
                        "Arquivo do instalador corrompido ou faltando: {0}. Extraia o zip de novo (download incompleto, ou o antivírus apagou algo).",
                        bad.First()));
            // the game's data: the required packs (downloaded or next to the installer), checked, and the mods made
            // from the player's own discs
            if (data != null) entries.AddRange(DataPacks.Install(dataSrc, data, r.region, stage, pr, ct));
            pr.Phase = "Preparando o perfil";
            Directory.CreateDirectory(Safe(stage, "Profile"));
            // the language chosen on the installer's first screen: the game's and the launcher's (Lang.cs)
            File.WriteAllText(Safe(stage, "Profile\\settings.ini"),
                              "language=" + Lang.Code + "\nbackend=1\ncheck_updates=0\n",
                              new UTF8Encoding(false));
            Lang.SetIni(Safe(stage, "Profile"), "ui_language", Lang.Code);
            var inst = new Installed { version = "2.1",
                                       region = r.region,
                                       exe = r.exe,
                                       disc1 = "Discs\\Disc 1.iso",
                                       disc2 = "Discs\\Disc 2.iso",
                                       profile = "Profile" };
            File.WriteAllText(Safe(stage, "installed-resources.json"), Json.Serialize(entries),
                              new UTF8Encoding(false));
            File.WriteAllText(Safe(stage, "installation.json"), Json.Serialize(inst), new UTF8Encoding(false));
            Directory.CreateDirectory(Safe(stage, "rt"));
            Directory.Move(stage, dest);
            Tidy(dest);  // (2.1.3) the README; nothing hidden
            pr.Phase = "Instalação concluída";
            return inst;
        }
        catch
        {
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
