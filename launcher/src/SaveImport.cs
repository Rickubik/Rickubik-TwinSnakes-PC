// MGSTT 2.1 - GameCube saves from any region (Dolphin, Nintendont, a console through GCI) into the installed edition:
// any save region to any disc region, converted when imported.
//
// The game's save (PAL->USA gives the same bytes as original USA saves):
//   a 3-block file; from +0x2020 in its data:
//     the main block (USA 0x1B64 bytes; PAL and Japan 0x1B68: 4 more at +0xDE)
//     AA 00 00 00 | stamp (codec.dat's first word: USA 401C5CC3, PAL 402291D9, Japan/Korea 4021AA44)
//     55 | semente (4) | CRC (crc(principal) ^ crc(segundo); CRC32 0xEDB88320 com o byte de sinal estendido)
//     the second block, 0x1C00 bytes
//   The two encoded blocks: output = input + LFSR byte + previous output byte (one running LFSR).
// The game's card: <profile>\saves\GGS?A4_A.raw, 4 Mbit (59 blocks), ANSI encoding even in Japan (hw.cpp
// cardFormatBlank: the Japanese disc calls a Shift-JIS card corrupted). Korea uses Japan's ID (GGSJA4).
// Writing follows card_image.cpp putFile (the same name replaces; blocks after the last one used; both copies of the
// directory and the table with the new counter). The card is copied to saves\backup before it changes.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;

class CardSave
{
    public byte[] Gci;              // directory entry (0x40) + blocks, as found
    public char Region;             // 'P' PAL, 'E' USA, 'J' Japan / Korea
    public string Name = "", Line2 = "", Source = "";
    public uint Time;               // seconds since 2000-01-01
    public bool Ok, Selected = true, Present;   // Present: the game's card already has a save of that name
    public string Problem;
    public string Area =>
        Name.Length >= 4 && Name.StartsWith("gN", StringComparison.Ordinal) ? Name.Substring(2, 2) : "--";
}

class SaveImportResult
{
    public int Added, Replaced, Same, NoSpace, Bad;
    public string Card, Backup;
    public bool Changed => Added + Replaced > 0;
}

static class SaveImport
{
    public const int B = 0x2000, E = 0x40;
    const int Second = 0x1C00, ExtraAt = 0xDE, MaxFiles = 127, CardMbit = 4;
    // room for one new save (3 blocks) always stays: with less, the game warns at start that the card is full
    // (19 saves, 2 blocks free -> "There is not enough free space" before the title)
    public const int Reserve = 3;
    static readonly uint[] Known = { 0x402291D9u, 0x401C5CC3u, 0x4021AA44u };
    static readonly int[] Taps = { 0, 1, 3, 4, 6, 7, 9, 10, 11, 15, 21, 22, 31, 25 };

    static int MainLen(char r) => r == 'E' ? 0x1B64 : 0x1B68;
    static uint StampOf(char r) => r == 'P' ? 0x402291D9u : r == 'E' ? 0x401C5CC3u : 0x4021AA44u;
    public static char RegionOfInstall(string r) => r == "PAL" ? 'P' : r == "USA" ? 'E' : 'J';
    public static string GameId(char r) => "GGS" + r + "A4";
    public static string RegionName(char r) => r == 'P' ? "PAL" : r == 'E' ? "USA" : "JAP/KO";
    public static string CardPath(string profDir, char r) => Path.Combine(profDir, "saves", GameId(r) + "_A.raw");

    // ---------- bytes ----------
    static ushort Be16(byte[] p, int o) => (ushort)(p[o] << 8 | p[o + 1]);
    static uint Be32(byte[] p, int o) => (uint)(p[o] << 24 | p[o + 1] << 16 | p[o + 2] << 8 | p[o + 3]);
    static void Put16(byte[] p, int o, int v)
    {
        p[o] = (byte)(v >> 8);
        p[o + 1] = (byte)v;
    }
    static void Put32(byte[] p, int o, uint v)
    {
        p[o] = (byte)(v >> 24);
        p[o + 1] = (byte)(v >> 16);
        p[o + 2] = (byte)(v >> 8);
        p[o + 3] = (byte)v;
    }
    static string Ascii(byte[] p, int o, int n)
    {
        int len = 0;
        while (len < n && o + len < p.Length && p[o + len] != 0) len++;
        return Encoding.ASCII.GetString(p, o, len).Trim();
    }

    // ---------- the game's save ----------
    static uint Lfsr(uint s)
    {
        uint bit = 0;
        foreach (int t in Taps) bit ^= (s >> t) & 1;
        return (s << 1) | bit;
    }
    static byte[] Decode(byte[] src, int off, int len, ref uint seed)
    {
        var o = new byte[len];
        byte prev = 0;
        for (int i = 0; i < len; i++)
        {
            seed = Lfsr(seed);
            byte c = src[off + i];
            o[i] = (byte)(c - prev - (seed & 0xFF));
            prev = c;
        }
        return o;
    }
    static void Encode(byte[] plain, byte[] dst, int off, ref uint seed)
    {
        byte prev = 0;
        for (int i = 0; i < plain.Length; i++)
        {
            seed = Lfsr(seed);
            prev = (byte)(plain[i] + (seed & 0xFF) + prev);
            dst[off + i] = prev;
        }
    }
    static uint Crc(byte[] d)
    {
        uint r = 0xFFFFFFFF;
        foreach (byte b in d)
        {
            r ^= (b & 0x80) != 0 ? (b | 0xFFFFFF00u) : b;
            for (int k = 0; k < 8; k++) r = (r & 1) != 0 ? (r >> 1) ^ 0xEDB88320u : r >> 1;
        }
        return r ^ 0xFFFFFFFF;
    }
    // f: the file's data (without the directory entry)
    // why a save cannot be used (keys of Lang.cs) and their codes (Err.cs)
    public const string ShortSave = "Arquivo curto demais: não é um save completo.";
    public const string NotSave = "Não é um save do Twin Snakes.";
    public const string BadCrc = "Save danificado: a conferência (CRC) não bate.";
    public const string UnknownStamp = "Save de uma versão desconhecida do jogo.";
    public static int ProblemCode(string p) => p == BadCrc ? 302 : p == UnknownStamp ? 303 : p == null ? 0 : 301;
    static string ReadSave(byte[] f, char r, out byte[] main, out byte[] second, out uint stamp)
    {
        int L = MainLen(r), mark = 0x2020 + L;
        main = second = null;
        stamp = 0;
        if (f.Length < mark + 0x11 + Second) return ShortSave;
        if (f[mark] != 0xAA || f[mark + 8] != 0x55) return NotSave;
        uint seed = Be32(f, mark + 9);
        main = Decode(f, 0x2020, L, ref seed);
        second = Decode(f, mark + 0x11, Second, ref seed);
        stamp = Be32(f, mark + 4);
        if ((Crc(main) ^ Crc(second)) != Be32(f, mark + 13)) return BadCrc;
        if (Array.IndexOf(Known, stamp) < 0) return UnknownStamp;
        return null;
    }
    static byte[] WriteSave(byte[] f, char r, byte[] main, byte[] second)
    {
        int L = MainLen(r), mark = 0x2020 + L;
        var o = (byte[])f.Clone();  // (what follows the second block: buffer leftovers, kept)
        uint ck = Crc(main) ^ Crc(second), seed = 0;
        Encode(main, o, 0x2020, ref seed);
        o[mark] = 0xAA;
        o[mark + 1] = o[mark + 2] = o[mark + 3] = 0;
        Put32(o, mark + 4, StampOf(r));
        o[mark + 8] = 0x55;
        Put32(o, mark + 9, 0);
        Put32(o, mark + 13, ck);
        Encode(second, o, mark + 0x11, ref seed);
        return o;
    }
    static byte[] ConvertMain(byte[] m, char from, char to)
    {
        int a = MainLen(from), b = MainLen(to);
        if (a == b) return m;
        var o = new byte[b];
        Buffer.BlockCopy(m, 0, o, 0, ExtraAt);
        if (a > b) Buffer.BlockCopy(m, ExtraAt + 4, o, ExtraAt, a - ExtraAt - 4);  // USA: sem os 4 bytes do idioma
        // from USA: the value PAL saves (31 of 33) and Japanese saves loaded in the game (area 02a) have: 1.
        // (0 there is a value no Japanese game ever loaded)
        else
        {
            Put32(o, ExtraAt, 1u);
            Buffer.BlockCopy(m, ExtraAt, o, ExtraAt + 4, a - ExtraAt);
        }
        return o;
    }

    // the save converted to the installed game's region (the directory entry with its code)
    public static byte[] Convert(CardSave s, char to)
    {
        var data = new byte[s.Gci.Length - E];
        Buffer.BlockCopy(s.Gci, E, data, 0, data.Length);
        string err = ReadSave(data, s.Region, out var main, out var second, out uint stamp);
        if (err != null) throw Err.E(ProblemCode(err), Lang.S(err));
        if (s.Region == to && stamp == StampOf(to)) return (byte[])s.Gci.Clone();
        var nd = WriteSave(data, to, ConvertMain(main, s.Region, to), second);
        var g = new byte[s.Gci.Length];
        Buffer.BlockCopy(s.Gci, 0, g, 0, E);
        g[3] = (byte)to;
        Buffer.BlockCopy(nd, 0, g, E, nd.Length);
        return g;
    }

    // ---------- ler o que o jogador trouxe ----------
    static bool IsOurs(byte[] g, int o) =>
        g.Length >= o + 6 && g[o] == 'G' && g[o + 1] == 'G' && g[o + 2] == 'S' &&
        (g[o + 3] == 'P' || g[o + 3] == 'E' || g[o + 3] == 'J') && g[o + 4] == 'A' && g[o + 5] == '4';

    static CardSave Describe(byte[] gci, string source)
    {
        var s = new CardSave { Gci = gci, Region = (char)gci[3], Source = source };
        s.Name = Ascii(gci, 8, 32);
        s.Time = Be32(gci, 0x28);
        uint com = Be32(gci, 0x3C);
        if ((ulong)com + 64 <= (ulong)(gci.Length - E)) s.Line2 = Ascii(gci, E + (int)com + 32, 32);
        var data = new byte[gci.Length - E];
        Buffer.BlockCopy(gci, E, data, 0, data.Length);
        s.Problem = ReadSave(data, s.Region, out _, out _, out _);
        s.Ok = s.Problem == null;
        s.Selected = s.Ok;
        return s;
    }

    // a GCI: the entry + exactly the blocks it says it has
    static byte[] CutGci(byte[] b, int off)
    {
        if (b.Length < off + E + B || !IsOurs(b, off)) return null;
        int n = Be16(b, off + 0x38);
        if (n == 0 || b.Length < off + E + n * B) return null;
        var g = new byte[E + n * B];
        Buffer.BlockCopy(b, off, g, 0, g.Length);
        return g;
    }

    public static List<CardSave> ReadFile(string path)
    {
        var list = new List<CardSave>();
        var fi = new FileInfo(path);
        if (!fi.Exists || fi.Length > 64L << 20) return list;
        byte[] b = File.ReadAllBytes(path);
        string ext = Path.GetExtension(path).ToLowerInvariant();
        byte[] one = null;
        if (ext == ".gcs" && b.Length > 0x110)
            one = CutGci(b, 0x110);  // GameShark: a 0x110 header
        else if (ext == ".sav" && b.Length >= 0x80 + E)  // MaxDrive: a 0x80 header, the entry with swapped pairs
        {
            var c = (byte[])b.Clone();
            foreach (int o in new[] { 0x06, 0x2C, 0x2E, 0x30, 0x32, 0x34, 0x3C, 0x3E })
            {
                byte t = c[0x80 + o];
                c[0x80 + o] = c[0x80 + o + 1];
                c[0x80 + o + 1] = t;
            }
            one = CutGci(c, 0x80);
        }
        else if (ext == ".gci" || IsOurs(b, 0))
            one = CutGci(b, 0);
        if (one != null)
        {
            list.Add(Describe(one, path));
            return list;
        }
        foreach (var g in CardFiles(b))
            if (IsOurs(g, 0)) list.Add(Describe(g, path));
        return list;
    }

    // ---------- the card's file system ----------
    static void Sum(byte[] p, int off, int len, out ushort s, out ushort inv)
    {
        int a = 0, c = 0;
        for (int i = 0; i + 1 < len; i += 2)
        {
            int w = Be16(p, off + i);
            a += w;
            c += w ^ 0xFFFF;
        }
        s = (ushort)a;
        inv = (ushort)c;
        if (s == 0xFFFF) s = 0;
        if (inv == 0xFFFF) inv = 0;
    }
    static bool SumOk(byte[] p, int off, int len, int at)
    {
        Sum(p, off, len, out var s, out var i);
        return Be16(p, at) == s && Be16(p, at + 2) == i;
    }
    static void SetSum(byte[] p, int off, int len, int at)
    {
        Sum(p, off, len, out var s, out var i);
        Put16(p, at, s);
        Put16(p, at + 2, i);
    }
    static bool DirOk(byte[] img, int blk) => SumOk(img, blk *B, 0x1FFC, blk *B + 0x1FFC);
    static bool FatOk(byte[] img, int blk) => SumOk(img, blk *B + 4, B - 4, blk *B);
    static int Current(byte[] img, int first, bool dir)
    {
        int a = first, b = first + 1, ctr = dir ? 0x1FFA : 4;
        bool va = dir ? DirOk(img, a) : FatOk(img, a), vb = dir ? DirOk(img, b) : FatOk(img, b);
        if (va && vb) return (short)(Be16(img, b * B + ctr) - Be16(img, a * B + ctr)) > 0 ? b : a;
        return va ? a : vb ? b : 0;
    }
    static bool Formatted(byte[] img) => img.Length >= 5 * B && img.Length % B == 0 && Be16(img, 0x20) == 0 &&
                                         SumOk(img, 0, 0x1FC, 0x1FC);

    static List<byte[]> CardFiles(byte[] img)
    {
        var o = new List<byte[]>();
        if (img.Length < 5 * B || img.Length % B != 0) return o;
        int d = Current(img, 1, true), f = Current(img, 3, false), n = img.Length / B;
        if (d == 0 || f == 0) return o;
        for (int i = 0; i < MaxFiles; i++)
        {
            int e = d * B + i * E;
            if (Be32(img, e) == 0xFFFFFFFF) continue;
            int len = Be16(img, e + 0x38), blk = Be16(img, e + 0x36);
            var g = new byte[E + len * B];
            Buffer.BlockCopy(img, e, g, 0, E);
            bool ok = len > 0;
            for (int k = 0; ok && k < len; k++)
            {
                if (blk < 5 || blk >= n)
                {
                    ok = false;
                    break;
                }
                Buffer.BlockCopy(img, blk * B, g, E + k * B, B);
                blk = Be16(img, f * B + blk * 2);
            }
            if (ok) o.Add(g);
        }
        return o;
    }

    public static int FreeBlocks(byte[] img)
    {
        int f = Current(img, 3, false);
        return f == 0 ? 0 : Be16(img, f * B + 6);
    }

    // a new card as the game makes one (hw.cpp cardFormatBlank): 4 Mbit, ANSI, empty
    public static byte[] NewCard()
    {
        var d = Enumerable.Repeat((byte)0xFF, CardMbit * 1024 * 1024 / 8).ToArray();
        Array.Clear(d, 0, 0x200);
        ulong t = (ulong)DateTimeOffset.UtcNow.ToUnixTimeSeconds() * 40500000UL;
        long rnd = (long)t;
        for (int i = 0; i < 12; i++)
        {
            rnd = (long)((ulong)rnd * 1103515245UL + 12345UL) >> 16;
            d[i] = (byte)rnd;
            rnd = ((long)((ulong)rnd * 1103515245UL + 12345UL) >> 16) & 0x7FFF;
        }
        for (int i = 0; i < 8; i++) d[12 + i] = (byte)(t >> (56 - 8 * i));
        Put16(d, 0x20, 0);
        Put16(d, 0x22, CardMbit);
        Put16(d, 0x24, 0);
        for (int i = 0x26; i < 0x1FC; i++) d[i] = 0xFF;
        SetSum(d, 0, 0x1FC, 0x1FC);
        int blocks = d.Length / B;
        for (int k = 0; k < 2; k++)
        {
            int dir = (1 + k) * B;
            Put16(d, dir + 0x1FFA, k);
            SetSum(d, dir, 0x1FFC, dir + 0x1FFC);
            int bat = (3 + k) * B;
            Array.Clear(d, bat, B);
            Put16(d, bat + 4, k);
            Put16(d, bat + 6, blocks - 5);
            Put16(d, bat + 8, 4);
            SetSum(d, bat + 4, B - 4, bat);
        }
        return d;
    }

    class NoSpaceException : Exception
    {
    }

    // card_image.cpp putFile: a file of the same name goes; blocks after the last one used; both copies new
    static bool Put(byte[] img, byte[] gci)
    {
        int dirBlk = Current(img, 1, true), fatBlk = Current(img, 3, false), n = img.Length / B;
        var dir = new byte[B];
        Buffer.BlockCopy(img, dirBlk * B, dir, 0, B);
        var fat = new byte[B];
        Buffer.BlockCopy(img, fatBlk * B, fat, 0, B);
        int free = Be16(fat, 6), slot = -1;
        bool replaced = false;
        for (int i = 0; i < MaxFiles; i++)
        {
            int e = i * E;
            if (Be32(dir, e) == 0xFFFFFFFF) continue;
            bool same = true;
            for (int k = 0; k < 6 && same; k++) same = dir[e + k] == gci[k];
            for (int k = 8; k < 40 && same; k++) same = dir[e + k] == gci[k];
            if (!same) continue;
            int blk = Be16(dir, e + 0x36);
            for (int c = Be16(dir, e + 0x38); c > 0 && blk >= 5 && blk < n; c--)
            {
                int next = Be16(fat, blk * 2);
                Put16(fat, blk * 2, 0);
                free++;
                blk = next;
            }
            for (int k = 0; k < E; k++) dir[e + k] = 0xFF;
            if (slot < 0) slot = i;
            replaced = true;
        }
        for (int i = 0; i < MaxFiles && slot < 0; i++)
            if (Be32(dir, i * E) == 0xFFFFFFFF) slot = i;
        int len = Be16(gci, 0x38);
        if (slot < 0 || len > free - (replaced ? 0 : Reserve)) throw new NoSpaceException();
        var chain = new List<int>();
        int b = Be16(fat, 8);
        for (int tries = 0; chain.Count < len && tries < n; tries++)
        {
            if (++b < 5 || b >= n) b = 5;
            if (Be16(fat, b * 2) == 0) chain.Add(b);
        }
        if (chain.Count < len) throw new NoSpaceException();
        for (int i = 0; i < chain.Count; i++)
        {
            Put16(fat, chain[i] * 2, i + 1 < chain.Count ? chain[i + 1] : 0xFFFF);
            Buffer.BlockCopy(gci, E + i * B, img, chain[i] * B, B);
        }
        Put16(fat, 6, free - len);
        Put16(fat, 8, chain[chain.Count - 1]);
        Buffer.BlockCopy(gci, 0, dir, slot * E, E);
        Put16(dir, slot * E + 0x36, chain[0]);
        Put16(dir, 0x1FFA, Be16(dir, 0x1FFA) + 1);
        SetSum(dir, 0, 0x1FFC, 0x1FFC);
        Put16(fat, 4, Be16(fat, 4) + 1);
        SetSum(fat, 4, B - 4, 0);
        for (int k = 0; k < 2; k++)
        {
            Buffer.BlockCopy(dir, 0, img, (1 + k) * B, B);
            Buffer.BlockCopy(fat, 0, img, (3 + k) * B, B);
        }
        return replaced;
    }

    // the game's card as it is (or a new one if there is none yet); null if the file exists and is damaged
    public static byte[] OurCard(string path, out bool existed)
    {
        existed = File.Exists(path);
        if (!existed) return NewCard();
        var img = File.ReadAllBytes(path);
        return Formatted(img) && Current(img, 1, true) != 0 && Current(img, 3, false) != 0 ? img : null;
    }
    public static List<CardSave> OurSaves(byte[] img)
    {
        var l = new List<CardSave>();
        if (img != null)
            foreach (var g in CardFiles(img))
                if (IsOurs(g, 0)) l.Add(Describe(g, ""));
        return l;
    }

    // converts and writes; the card as it was goes to saves\backup; nothing is written if nothing changes
    public static SaveImportResult Import(string profDir, char region, IEnumerable<CardSave> saves)
    {
        var r = new SaveImportResult { Card = CardPath(profDir, region) };
        byte[] img = OurCard(r.Card, out bool existed);
        if (img == null) throw Err.E(304, Lang.S("O cartão de memória do jogo está danificado: nada foi mudado."));
        var have = new Dictionary<string, byte[]>();
        foreach (var g in CardFiles(img)) have[Ascii(g, 0, 6) + "/" + Ascii(g, 8, 32)] = g;
        foreach (var s in saves)
        {
            if (!s.Ok)
            {
                r.Bad++;
                continue;
            }
            byte[] g;
            try
            {
                g = Convert(s, region);
            }
            catch (InvalidDataException)
            {
                r.Bad++;
                continue;
            }
            string key = GameId(region) + "/" + s.Name;
            if (have.TryGetValue(key, out var old) && old.Skip(E).SequenceEqual(g.Skip(E)))
            {
                r.Same++;
                continue;
            }
            try
            {
                if (Put(img, g))
                    r.Replaced++;
                else
                    r.Added++;
                have[key] = g;
            }
            catch (NoSpaceException)
            {
                r.NoSpace++;
            }
        }
        if (!r.Changed) return r;
        Directory.CreateDirectory(Path.GetDirectoryName(r.Card));
        if (existed)
        {
            string bdir = Path.Combine(Path.GetDirectoryName(r.Card), "backup");
            Directory.CreateDirectory(bdir);
            r.Backup = Path.Combine(bdir, Path.GetFileNameWithoutExtension(r.Card) + "-" +
                                              DateTime.Now.ToString("yyyyMMdd-HHmmss") + "-" +
                                              Guid.NewGuid().ToString("N") + ".raw");
            File.Copy(r.Card, r.Backup, false);
        }
        string tmp = r.Card + ".import";
        File.WriteAllBytes(tmp, img);
        if (existed)
            File.Replace(tmp, r.Card, null);
        else
            File.Move(tmp, r.Card);
        return r;
    }

    // ---------- where Dolphin keeps its cards ----------
    public static List<string> DolphinFiles()
    {
        var users = new List<string> {
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), "Dolphin Emulator"),
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "Dolphin Emulator"),
        };
        try
        {
            using (var k = Microsoft.Win32.Registry.CurrentUser.OpenSubKey(
                       @"Software\Dolphin Emulator")) if (k?.GetValue("UserConfigPath") is string u && u.Length > 0)
                users.Add(u);
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
        var files = new List<string>();
        void AddRaw(string p)
        {
            if (string.IsNullOrEmpty(p)) return;
            string dir = Path.GetDirectoryName(p) ?? "", stem = Path.GetFileNameWithoutExtension(p),
                   ext = Path.GetExtension(p);
            files.Add(p);
            foreach (var reg in new[] { "USA", "EUR", "JAP" })
                files.Add(Path.Combine(dir, stem + "." + reg + ext));  // (Dolphin adds the region)
        }
        void AddDir(string d)
        {
            try
            {
                if (Directory.Exists(d)) files.AddRange(Directory.GetFiles(d, "*.gci"));
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
        }
        foreach (var u in users.Distinct(StringComparer.OrdinalIgnoreCase))
        {
            string gc = Path.Combine(u, "GC");
            try
            {
                if (Directory.Exists(gc)) files.AddRange(Directory.GetFiles(gc, "*.raw"));
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
            foreach (var reg in new[] { "USA", "EUR", "JAP" })
                foreach (var card in new[] { "Card A", "Card B" }) AddDir(Path.Combine(gc, reg, card));
            try
            {
                foreach (var line in File.ReadAllLines(Path.Combine(u, "Config", "Dolphin.ini")))
                {
                    int eq = line.IndexOf('=');
                    if (eq < 0) continue;
                    string key = line.Substring(0, eq).Trim(), val = line.Substring(eq + 1).Trim();
                    if (key == "MemcardAPath" || key == "MemcardBPath")
                        AddRaw(val);
                    else if (key == "GCIFolderAPath" || key == "GCIFolderBPath")
                        AddDir(val);
                }
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
        }
        return files
            .Where(f =>
                   {
                       try
                       {
                           return File.Exists(f);
                       }
                       catch
                       {
                           return false;
                       }
                   })
            .Distinct(StringComparer.OrdinalIgnoreCase)
            .ToList();
    }

    // several files: the game's saves, each save once (same name and same data), newest first
    public static List<CardSave> Collect(IEnumerable<string> paths)
    {
        var all = new List<CardSave>();
        foreach (var p in paths)
        {
            try
            {
                foreach (var s in ReadFile(p))
                    if (!all.Any(o => o.Name == s.Name && o.Gci.Skip(E).SequenceEqual(s.Gci.Skip(E)))) all.Add(s);
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
        }
        return all.OrderByDescending(s => s.Time).ToList();
    }
}
