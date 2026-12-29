// MGSTT 2.1 - the player's discs: what a file is before the long copy, and what it holds after it.
// A dump is accepted by its content, not by its bytes. The full ISO (Redump), the NKit one and a trimmed or
// scrubbed copy hold the same game files; the game and the data packs read the disc through its file table, never at
// fixed places on it (the PAL edition itself is tested from NKit discs). Content = the disc ID and revision, the
// apploader, main.dol and every file of the table, each by name and SHA-256. A modified, translated or damaged dump
// still fails, now with the reason and the way out in the player's language.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Threading;

static class DiscCheck
{
    // the content of the discs this installer knows (--disc-content <iso> on the reference discs)
    // An edition may have more than one: the Korean patch's versions (1.11 and 1.12 differ in 4 bytes of the game's
    // module; the game runs both), told apart after the ':'
    static readonly Dictionary<string, string> Known = new Dictionary<string, string> {
        ["PAL1"] = "858c75a75a5b92b845fefc887c1005a95a4a6fdad523783154a04139793db19d",
        ["PAL2"] = "c03b31731f2e684c4121309f9268a23a1967eea68adf7cc59c9ef5d1d4c77a2a",
        ["USA1"] = "5425b9d4dee2d4ad75cbfd4e957c3c4d22b15d0bc751d83d62f949159ee9273a",
        ["USA2"] = "0aa155ad348ebcf706d665e2704ca2ac916adc14d1c52f85de72554ef7ecb69b",
        ["JAP1"] = "f286fcd18e067bc948d91660828e9bc883f795880cca3115df7006d118949039",
        ["JAP2"] = "133cdff86e5a96c88ab4cd0a1165758b859bbd94caaf99a57f0ed1eb1d22c0e1",
        ["KO1"] = "67c3f4a983e5fe94198112adaaeac7e8b7fdfd248a6f302e5cf47eaaf610ab1d",
        ["KO2"] = "d3ea7ea15da8645e28e380550841cdb73199597d3533b84b7ab13d28efcf11f8",
        ["KO1:1.12"] = "adda1d3586b82a59221b8a2eb31634cc6da7b833222a9b30efd6fa175211e5f5",
        ["KO2:1.12"] = "e9f950a22c366fc268ec07db9010bb6e04d58b5b9953178c103c569011e8dc6c",
    };
    static string Disc(string key) => key.Split(':')[0];
    // whether a content is this edition's disc, in any version known
    public static bool IsContent(string region, int disc,
                                 string content) => Known.Any(kv => kv.Value == content &&
                                                                    Disc(kv.Key) == region + disc);
    // the edition whose disc has this content (null: none we know)
    public static string RegionOf(string content)
    {
        foreach (var kv in Known)
            if (kv.Value == content) return Disc(kv.Key).TrimEnd('1', '2');
        return null;
    }
    public static string RegionName(string region) => region == "PAL"   ? Lang.S("Europa (PAL)")
                                                      : region == "JAP" ? Lang.S("Japão")
                                                      : region == "KO"  ? Lang.S("Coreia")
                                                                        : region;
    // which original disc a content is (USA1, PAL2, KO1:1.12...), or null
    public static string KnownName(string content) => Known.FirstOrDefault(kv => kv.Value == content).Key;

    static readonly Encoding Raw = Encoding.GetEncoding(28591);  // names as their bytes (Shift-JIS stays as it is)
    static uint Be32(byte[] b, int o) => (uint)(b[o] << 24 | b[o + 1] << 16 | b[o + 2] << 8 | b[o + 3]);
    static void ReadAt(Stream f, long off, byte[] b, int n)
    {
        f.Position = off;
        for (int o = 0; o < n;)
        {
            int k = f.Read(b, o, n - o);
            if (k <= 0) throw new EndOfStreamException();
            o += k;
        }
    }

    public static string Edition(string id) => id == "GGSEA4"   ? "USA"
                                               : id == "GGSPA4" ? Lang.S("Europa (PAL)")
                                               : id == "GGSJA4" ? Lang.S("Japão/Coreia")
                                                                : id;

    // (name, offset, size) of everything the content covers
    static List<(string name, long off, long size)> Items(Stream f, long len)
    {
        var h = new byte[0x440];
        ReadAt(f, 0, h, h.Length);
        var items = new List<(string, long, long)> { ("\0id", 0, 0x20) };
        var app = new byte[0x20];
        ReadAt(f, 0x2440, app, 0x20);
        items.Add(("\0apploader", 0x2440, 0x20L + Be32(app, 0x14) + Be32(app, 0x18)));
        long dolOff = Be32(h, 0x420);
        var dol = new byte[0x100];
        ReadAt(f, dolOff, dol, 0x100);
        long dolSize = 0x100;
        for (int i = 0; i < 18; i++) dolSize = Math.Max(dolSize, (long)Be32(dol, i * 4) + Be32(dol, 0x90 + i * 4));
        items.Add(("\0main.dol", dolOff, dolSize));
        long fstOff = Be32(h, 0x424), fstSize = Be32(h, 0x428);
        if (fstSize < 12 || fstSize > (64 << 20) || fstOff + fstSize > len)
            throw Err.E(108, Incomplete(len, fstOff + fstSize));
        var fst = new byte[fstSize];
        ReadAt(f, fstOff, fst, (int)fstSize);
        long n = Be32(fst, 8);
        if (n < 1 || n * 12 > fstSize) throw Err.E(108, Lang.S("A tabela de arquivos do disco está danificada."));
        long names = n * 12;
        var dirs = new Stack<(long end, string path)>();
        dirs.Push((n, ""));
        for (long i = 1; i < n; i++)
        {
            while (dirs.Count > 1 && i >= dirs.Peek().end) dirs.Pop();
            int e = (int)(i * 12);
            long nameOff = names + (Be32(fst, e) & 0xFFFFFF);
            int z = (int)nameOff;
            while (z < fst.Length && fst[z] != 0) z++;
            string name = dirs.Peek().path + Raw.GetString(fst, (int)nameOff, z - (int)nameOff);
            if (fst[e] != 0)
                dirs.Push((Be32(fst, e + 8), name + "/"));
            else
                items.Add((name, Be32(fst, e + 4), Be32(fst, e + 8)));
        }
        return items;
    }

    static string Incomplete(long len, long end) => Lang.F(
        "O arquivo do disco está incompleto: faltam {0:0} MB no fim (download ou cópia interrompidos). Baixe ou copie de novo.",
        Math.Max(1, (end - len) / 1048576.0));

    // before anything is copied: a clear reason when this file cannot be one of the game's discs
    public static void Inspect(string p)
    {
        var h = new byte[0x440];
        using (var raw = new FileStream(p, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
        {
            int r = raw.Read(h, 0, 8);
            string a4 = Encoding.ASCII.GetString(h, 0, 4);
            if (r >= 4 && ((h[0] == 'P' && h[1] == 'K') || a4.StartsWith("7z") || a4 == "Rar!"))
                throw Err.E(
                    101,
                    Lang.S("Este arquivo está compactado (.zip, .7z ou .rar): extraia a ISO de dentro dele primeiro."));
            if (a4 == "WBFS") throw Err.E(102, Lang.S("Este é um disco de Wii, não de GameCube."));
        }
        // ISO/GCM (full, NKit, trimmed), RVZ, WIA, GCZ and CISO: all read as the ISO they hold (DiscImage.cs)
        using var f = DiscImage.Open(p);
        long len = f.Length;
        Array.Clear(h, 0, h.Length);
        int got = 0;
        for (int k; got < h.Length && (k = f.Read(h, got, h.Length - got)) > 0;) got += k;
        if (got < h.Length || len < 0x2460) throw Err.E(103, Lang.S("Este arquivo não é uma imagem de disco."));
        if (Be32(h, 0x18) == 0x5D1C9EA3) throw Err.E(102, Lang.S("Este é um disco de Wii, não de GameCube."));
        if (Be32(h, 0x1C) != 0xC2339F3D)
            throw Err.E(104, Lang.S("Este arquivo não é uma imagem de disco de GameCube."));
        string id = Encoding.ASCII.GetString(h, 0, 6);
        if (!id.StartsWith("GGS") || !id.EndsWith("A4"))
            throw Err.E(
                105, Lang.F("Este disco é de outro jogo ({0}). Escolha os discos de Metal Gear Solid: The Twin Snakes.",
                            id.Trim('\0', ' ')));
        if (h[6] > 1) throw Err.E(106, Lang.S("Não parece um disco do jogo"));
        // the files must fit in the file: a download or a copy that stopped halfway shows here, before the long copy
        var items = Items(f, len);
        long end = items.Max(x => x.off + x.size);
        if (end > len) throw Err.E(107, Incomplete(len, end));
    }

    // what the disc holds, independent of where it keeps it
    public static string Content(string p, Progress pr, CancellationToken ct)
    {
        using var f = DiscImage.Open(p);
        long len = f.Length;
        var items = Items(f, len);
        var hashes = new Dictionary<string, (long size, byte[] sha)>(StringComparer.Ordinal);
        var buf = new byte[1 << 20];
        foreach (var it in items.OrderBy(x => x.off))
        {
            if (it.off + it.size > len) throw Err.E(107, Incomplete(len, it.off + it.size));
            using var sha = Core.Sha();
            f.Position = it.off;
            for (long left = it.size; left > 0;)
            {
                ct.ThrowIfCancellationRequested();
                int k = f.Read(buf, 0, (int)Math.Min(buf.Length, left));
                if (k <= 0) throw Err.E(107, Incomplete(len, it.off + it.size));
                sha.TransformBlock(buf, 0, k, null, 0);
                left -= k;
                if (pr != null) Interlocked.Add(ref pr.Done, k);
            }
            sha.TransformFinalBlock(buf, 0, 0);
            hashes[it.name] = (it.size, sha.Hash);
        }
        using var all = SHA256.Create();
        using (var ms = new MemoryStream())
        {
            foreach (var kv in hashes.OrderBy(x => x.Key, StringComparer.Ordinal))
            {
                var nb = Raw.GetBytes(kv.Key);
                ms.Write(nb, 0, nb.Length);
                ms.WriteByte(0);
                ms.Write(BitConverter.GetBytes(kv.Value.size), 0, 8);
                ms.Write(kv.Value.sha, 0, 32);
            }
            return BitConverter.ToString(all.ComputeHash(ms.ToArray())).Replace("-", "").ToLowerInvariant();
        }
    }

    // a disc with the right ID whose content is not the original's
    public static string Mismatch(int disc, string p)
    {
        var h = new byte[8];
        using (var f = DiscImage.Open(p)) f.Read(h, 0, 8);
        string id = Encoding.ASCII.GetString(h, 0, 6);
        string s = Lang.F(
            "O Disco {0} ({1}) não é o jogo original: o conteúdo foi alterado (tradução, patch ou mod) ou está danificado. Use um dump limpo dos seus próprios discos.",
            disc, id);
        if (h[7] != 0) s += " " + Lang.F("(revisão {0} do disco; o instalador conhece a revisão 0)", h[7]);
        return s;
    }
}
