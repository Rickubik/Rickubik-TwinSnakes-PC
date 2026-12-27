// MGSTT 2.1 - the player's disc in any of the usual formats, read as the plain ISO it stands for.
// ISO/GCM (full, NKit, trimmed) is the file itself; GCZ, CISO, WIA and RVZ are opened here and read as the
// ISO they hold, so the checks and the copy see the same bytes a plain dump has. Only archives (.zip/.7z/.rar) are
// still refused: the player extracts them first. Our own code: zlib comes with .NET; zstd, LZMA/LZMA2 and bzip2 are
// decoders written here from their public format descriptions.
using System;
using System.IO;
using System.IO.Compression;
using System.Text;

static class DiscImage
{
    public const long GcSize = 1459978240;

    // CleanRip on a FAT32 card can cut a dump into GAMEID.part0.iso, GAMEID.part1.iso...: the parts, in
    // order and all in the same folder, are read as the one ISO they make
    static readonly System.Text.RegularExpressions.Regex PartName = new System.Text.RegularExpressions.Regex(
        @"^(.*)\.part(\d+)\.(iso|gcm)$", System.Text.RegularExpressions.RegexOptions.IgnoreCase);
    public static string[] Parts(string p)
    {
        var m = PartName.Match(Path.GetFileName(p));
        if (!m.Success) return null;
        string dir = Path.GetDirectoryName(Path.GetFullPath(p)), stem = m.Groups[1].Value;
        var found = new System.Collections.Generic.SortedDictionary<int, string>();
        foreach (var f in Directory.EnumerateFiles(dir))
        {
            var q = PartName.Match(Path.GetFileName(f));
            if (q.Success && string.Equals(q.Groups[1].Value, stem, StringComparison.OrdinalIgnoreCase))
                found[int.Parse(q.Groups[2].Value)] = f;
        }
        int want = 0;
        foreach (var k in found.Keys)
        {
            if (k != want) break;
            want++;
        }
        if (want == 0 || want != found.Count)
            throw Err.E(
                115,
                Lang.F(
                    "Falta a parte {0} do dump dividido ({1}.part{0}.iso). Deixe todas as partes .partN.iso juntas na mesma pasta.",
                    want, stem));
        var list = new string[want];
        for (int i = 0; i < want; i++) list[i] = found[i];
        return list;
    }
    // the file that stands for the disc: part0 for a split dump, the file itself otherwise
    public static string FirstPart(string p)
    {
        var parts = Parts(p);
        return parts == null ? p : parts[0];
    }
    // a part after the first is only a piece of the disc (the disc is its part0)
    public static bool IsLaterPart(string p)
    {
        var m = PartName.Match(Path.GetFileName(p));
        return m.Success && m.Groups[2].Value.TrimStart('0').Length > 0;
    }

    public static Stream Open(string p)
    {
        var parts = Parts(p);
        if (parts != null && parts.Length > 1) return new PartsStream(parts);
        var f =
            new FileStream(p, FileMode.Open, FileAccess.Read, FileShare.ReadWrite, 1 << 16, FileOptions.RandomAccess);
        try
        {
            var h = new byte[4];
            int got = f.Read(h, 0, 4);
            f.Position = 0;
            if (got == 4)
            {
                if (BitConverter.ToUInt32(h, 0) == 0xB10BC001) return new GczStream(f);
                string m = Encoding.ASCII.GetString(h);
                if (m == "CISO") return new CisoStream(f);
                if (m == "WIA\x01") return new WiaStream(f, false);
                if (m == "RVZ\x01") return new WiaStream(f, true);
            }
            return f;
        }
        catch
        {
            f.Dispose();
            throw;
        }
    }

    // the size of the ISO the file stands for
    public static long Length(string p)
    {
        using var s = Open(p);
        return s.Length;
    }

    // a compressed container (its ISO is written out on install)
    public static bool IsContainer(string p)
    {
        using var s = Open(p);
        return !(s is FileStream);
    }

    public static readonly string[] Extensions = { ".iso", ".gcm", ".rvz", ".wia", ".gcz", ".ciso" };

    internal static uint Be32(byte[] b, int o) => (uint)(b[o] << 24 | b[o + 1] << 16 | b[o + 2] << 8 | b[o + 3]);
    internal static ulong Be64(byte[] b, int o) => (ulong)Be32(b, o) << 32 | Be32(b, o + 4);
    internal static void ReadAt(Stream f, long off, byte[] b, int at, int n)
    {
        f.Position = off;
        for (int o = 0; o < n;)
        {
            int k = f.Read(b, at + o, n - o);
            if (k <= 0) throw Err.E(109, Lang.S("O arquivo do disco está incompleto ou danificado."));
            o += k;
        }
    }
    internal static byte[] ReadAt(Stream f, long off, int n)
    {
        var b = new byte[n];
        ReadAt(f, off, b, 0, n);
        return b;
    }
}

// a dump split in parts, read as one file
sealed class PartsStream : Stream
{
    readonly FileStream[] fs;
    readonly long[] start;
    readonly long size;
    long pos;
    public PartsStream(string[] parts)
    {
        fs = new FileStream[parts.Length];
        start = new long[parts.Length];
        try
        {
            for (int i = 0; i < parts.Length; i++)
            {
                fs[i] = new FileStream(parts[i], FileMode.Open, FileAccess.Read, FileShare.ReadWrite, 1 << 16,
                                       FileOptions.RandomAccess);
                start[i] = size;
                size += fs[i].Length;
            }
        }
        catch
        {
            foreach (var f in fs) f?.Dispose();
            throw;
        }
    }
    public override int Read(byte[] buffer, int offset, int count)
    {
        int done = 0;
        while (done < count && pos < size)
        {
            int i = Array.BinarySearch(start, pos);
            if (i < 0) i = ~i - 1;
            while (i + 1 < start.Length && start[i + 1] <= pos) i++;
            var f = fs[i];
            f.Position = pos - start[i];
            int k = f.Read(buffer, offset + done, (int)Math.Min(count - done, f.Length - f.Position));
            if (k <= 0) break;
            pos += k;
            done += k;
        }
        return done;
    }
    public override bool CanRead => true;
    public override bool CanSeek => true;
    public override bool CanWrite => false;
    public override long Length => size;
    public override long Position
    {
        get => pos;
        set => pos = value;
    }
    public override long Seek(long offset, SeekOrigin origin)
    {
        pos = origin == SeekOrigin.Begin ? offset : origin == SeekOrigin.Current ? pos + offset : size + offset;
        return pos;
    }
    public override void Flush() {}
    public override void SetLength(long value) => throw new NotSupportedException();
    public override void Write(byte[] buffer, int offset, int count) => throw new NotSupportedException();
    protected override void Dispose(bool disposing)
    {
        if (disposing)
            foreach (var f in fs) f?.Dispose();
        base.Dispose(disposing);
    }
}

// a read-only stream over decoded blocks (the last one kept: reads are mostly sequential)
abstract class BlockStream : Stream
{
    protected readonly FileStream F;
    protected long Size;
    long pos, curStart = -1;
    byte[] cur;
    protected BlockStream(FileStream f) { F = f; }
    // the decoded block holding offset 'at'; start = its first offset
    protected abstract byte[] Block(long at, out long start);

    public override int Read(byte[] buffer, int offset, int count)
    {
        int done = 0;
        while (done < count && pos < Size)
        {
            if (cur == null || pos < curStart || pos >= curStart + cur.Length) cur = Block(pos, out curStart);
            int k = (int)Math.Min(Math.Min(count - done, curStart + cur.Length - pos), Size - pos);
            Buffer.BlockCopy(cur, (int)(pos - curStart), buffer, offset + done, k);
            pos += k;
            done += k;
        }
        return done;
    }
    public override bool CanRead => true;
    public override bool CanSeek => true;
    public override bool CanWrite => false;
    public override long Length => Size;
    public override long Position
    {
        get => pos;
        set => pos = value;
    }
    public override long Seek(long offset, SeekOrigin origin)
    {
        pos = origin == SeekOrigin.Begin ? offset : origin == SeekOrigin.Current ? pos + offset : Size + offset;
        return pos;
    }
    public override void Flush() {}
    public override void SetLength(long value) => throw new NotSupportedException();
    public override void Write(byte[] buffer, int offset, int count) => throw new NotSupportedException();
    protected override void Dispose(bool disposing)
    {
        if (disposing) F.Dispose();
        base.Dispose(disposing);
    }
    protected static byte[] Zeros(long n) => new byte[n];
}

// GCZ (Dolphin's zlib blocks)
sealed class GczStream : BlockStream
{
    readonly uint bs;
    readonly ulong[] ptr;
    readonly long dataBase;
    readonly ulong compSize;
    public GczStream(FileStream f) : base(f)
    {
        var h = DiscImage.ReadAt(f, 0, 32);
        compSize = BitConverter.ToUInt64(h, 8);
        Size = (long)BitConverter.ToUInt64(h, 16);
        bs = BitConverter.ToUInt32(h, 24);
        uint n = BitConverter.ToUInt32(h, 28);
        if (bs == 0 || n == 0 || n > (1 << 24))
            throw Err.E(109, Lang.S("O arquivo do disco está incompleto ou danificado."));
        var t = DiscImage.ReadAt(f, 32, (int)n * 8);
        ptr = new ulong[n];
        for (int i = 0; i < n; i++) ptr[i] = BitConverter.ToUInt64(t, i * 8);
        dataBase = 32 + (long)n * 12;
    }
    protected override byte[] Block(long at, out long start)
    {
        long i = at / bs;
        start = i * bs;
        int len = (int)Math.Min(bs, Size - start);
        const ulong raw = 1UL << 63;
        ulong p = ptr[i] & ~raw, next = i + 1 < ptr.Length ? ptr[i + 1] & ~raw : compSize;
        var src = DiscImage.ReadAt(F, dataBase + (long)p, (int)(next - p));
        if ((ptr[i] & raw) != 0)
        {
            if (src.Length >= len)
            {
                if (src.Length > len) Array.Resize(ref src, len);
                return src;
            }
            var b = new byte[len];
            Buffer.BlockCopy(src, 0, b, 0, src.Length);
            return b;
        }
        var o = new byte[len];
        using (var z = new DeflateStream(new MemoryStream(src, 2, src.Length - 2),
                                         CompressionMode.Decompress)) for (int d = 0; d < len;)
        {
            int k = z.Read(o, d, len - d);
            if (k <= 0) break;
            d += k;
        }
        return o;
    }
}

// CISO (a map of present blocks; absent ones are zeros)
sealed class CisoStream : BlockStream
{
    readonly uint bs;
    readonly long[] phys;
    public CisoStream(FileStream f) : base(f)
    {
        var h = DiscImage.ReadAt(f, 0, 0x8000);
        bs = BitConverter.ToUInt32(h, 4);
        if (bs == 0 || bs > (64 << 20)) throw Err.E(109, Lang.S("O arquivo do disco está incompleto ou danificado."));
        int n = 0x8000 - 8, last = -1;
        phys = new long[n];
        long next = 0x8000;
        for (int i = 0; i < n; i++)
        {
            if (h[8 + i] == 1)
            {
                phys[i] = next;
                next += bs;
                last = i;
            }
            else
                phys[i] = -1;
        }
        Size = (long)(last + 1) * bs;
        // the format keeps no size: a last block that runs past a GameCube disc's end ends with it
        if (Size > DiscImage.GcSize && Size - bs < DiscImage.GcSize) Size = DiscImage.GcSize;
    }
    protected override byte[] Block(long at, out long start)
    {
        long i = at / bs;
        start = i * bs;
        if (i >= phys.Length || phys[i] < 0) return Zeros(bs);
        return DiscImage.ReadAt(F, phys[i], (int)bs);
    }
}

// WIA and RVZ (GameCube discs: the header bytes, raw data areas cut in groups, each group compressed on its own;
// RVZ also packs the disc's padding as the seed that regenerates it)
sealed class WiaStream : BlockStream
{
    readonly bool rvz;
    readonly uint method, chunk;
    readonly byte[] dhead, props;
    readonly long[] rawStart, rawEnd;
    readonly uint[] rawGroup;
    readonly long[] gOff;
    readonly uint[] gSize, gPacked;

    public WiaStream(FileStream f, bool isRvz) : base(f)
    {
        rvz = isRvz;
        var head = DiscImage.ReadAt(f, 0, 0x48);
        Size = (long)DiscImage.Be64(head, 0x24);
        uint discSize = DiscImage.Be32(head, 0x0C);
        if (discSize < 0xDC || discSize > 0x10000)
            throw Err.E(109, Lang.S("O arquivo do disco está incompleto ou danificado."));
        var d = DiscImage.ReadAt(f, 0x48, (int)discSize);
        if (DiscImage.Be32(d, 0) != 1) throw Err.E(104, Lang.S("Este arquivo não é uma imagem de disco de GameCube."));
        method = DiscImage.Be32(d, 4);
        chunk = DiscImage.Be32(d, 0x0C);
        dhead = new byte[0x80];
        Buffer.BlockCopy(d, 0x10, dhead, 0, 0x80);
        uint nRaw = DiscImage.Be32(d, 0xB4);
        long rawOff = (long)DiscImage.Be64(d, 0xB8);
        uint rawSz = DiscImage.Be32(d, 0xC0);
        uint nGroups = DiscImage.Be32(d, 0xC4);
        long groupOff = (long)DiscImage.Be64(d, 0xC8);
        uint groupSz = DiscImage.Be32(d, 0xD0);
        props = new byte[Math.Min((int)d[0xD4], 7)];
        Buffer.BlockCopy(d, 0xD5, props, 0, props.Length);
        if (chunk == 0 || nRaw > 4096 || nGroups > (1 << 24) || method > 5 || (method == 5 && !rvz))
            throw Err.E(109, Lang.S("O arquivo do disco está incompleto ou danificado."));

        var rt = Decompress(DiscImage.ReadAt(f, rawOff, (int)rawSz), (int)nRaw * 0x18);
        rawStart = new long[nRaw];
        rawEnd = new long[nRaw];
        rawGroup = new uint[nRaw];
        for (int i = 0; i < nRaw; i++)
        {
            long o = (long)DiscImage.Be64(rt, i * 0x18), n = (long)DiscImage.Be64(rt, i * 0x18 + 8);
            rawEnd[i] = o + n;
            rawStart[i] = o - o % 0x8000;   // the groups of an area start at the 32 KiB block that holds it
            rawGroup[i] = DiscImage.Be32(rt, i * 0x18 + 16);
        }
        int gs = rvz ? 12 : 8;
        var gt = Decompress(DiscImage.ReadAt(f, groupOff, (int)groupSz), (int)nGroups * gs);
        gOff = new long[nGroups];
        gSize = new uint[nGroups];
        gPacked = new uint[nGroups];
        for (int i = 0; i < nGroups; i++)
        {
            gOff[i] = (long)DiscImage.Be32(gt, i * gs) << 2;
            gSize[i] = DiscImage.Be32(gt, i * gs + 4);
            if (rvz) gPacked[i] = DiscImage.Be32(gt, i * gs + 8);
        }
    }

    protected override byte[] Block(long at, out long start)
    {
        if (at < 0x80)
        {
            start = 0;
            return dhead;
        }
        for (int r = 0; r < rawStart.Length; r++)
        {
            if (at < rawStart[r] || at >= rawEnd[r]) continue;
            long j = (at - rawStart[r]) / chunk;
            start = rawStart[r] + j * chunk;
            int len = (int)Math.Min(chunk, rawEnd[r] - start);
            var b = Group(rawGroup[r] + j, start, len);
            if (start < 0x80)
            {
                start = 0x80;
                var c = new byte[len - 0x80];
                Buffer.BlockCopy(b, 0x80, c, 0, c.Length);
                return c;
            }
            return b;
        }
        // outside every area: the format keeps nothing there
        start = at - at % 0x8000;
        return Zeros(0x8000);
    }

    byte[] Group(long g, long start, int len)
    {
        if (g >= gOff.Length) throw Err.E(109, Lang.S("O arquivo do disco está incompleto ou danificado."));
        uint sz = gSize[g];
        bool compressed = !rvz || (sz & 0x80000000) != 0;
        sz &= 0x7FFFFFFF;
        if (sz == 0) return Zeros(len);
        var src = DiscImage.ReadAt(F, gOff[g], (int)sz);
        uint packed = gPacked[g];
        byte[] data = compressed ? Decompress(src, packed != 0 ? (int)packed : len) : src;
        if (packed == 0)
        {
            if (data.Length < len) Array.Resize(ref data, len);
            return data;
        }
        return Unpack(data, start, len);
    }

    // RVZ packing: runs of real data, and runs of padding kept as the seed of the generator that makes them
    static byte[] Unpack(byte[] d, long start, int len)
    {
        var o = new byte[len];
        int i = 0, w = 0;
        var lfg = new JunkGen();
        while (w < len && i + 4 <= d.Length)
        {
            uint n = DiscImage.Be32(d, i);
            i += 4;
            bool junk = (n & 0x80000000) != 0;
            n &= 0x7FFFFFFF;
            int k = (int)Math.Min(n, (uint)(len - w));
            if (junk)
            {
                lfg.SetSeed(d, i);
                i += 68;
                lfg.Forward((int)((start + w) % 0x8000));
                lfg.GetBytes(o, w, k);
            }
            else
            {
                Buffer.BlockCopy(d, i, o, w, k);
                i += (int)n;
            }
            w += k;
        }
        return o;
    }

    byte[] Decompress(byte[] src, int outLen)
    {
        switch (method)
        {
        case 0: {
            if (src.Length >= outLen) return src;
            var b = new byte[outLen];
            Buffer.BlockCopy(src, 0, b, 0, src.Length);
            return b;
        }
        case 1:
            return Purge(src, outLen);
        case 2:
            return Bzip2.Decode(src, outLen);
        case 3:
            return Lzma.DecodeLzma(src, props, outLen);
        case 4:
            return Lzma.DecodeLzma2(src, outLen);
        case 5:
            return Zstd.Decode(src, outLen);
        }
        throw Err.E(109, Lang.S("O arquivo do disco está incompleto ou danificado."));
    }

    // purge: (offset, size, bytes) segments, zeros between them, a SHA-1 at the end
    static byte[] Purge(byte[] s, int outLen)
    {
        var o = new byte[outLen];
        int i = 0, end = s.Length - 20;
        while (i + 8 <= end)
        {
            uint off = DiscImage.Be32(s, i), n = DiscImage.Be32(s, i + 4);
            i += 8;
            if (off + n > outLen || i + n > end)
                throw Err.E(109, Lang.S("O arquivo do disco está incompleto ou danificado."));
            Buffer.BlockCopy(s, i, o, (int)off, (int)n);
            i += (int)n;
        }
        return o;
    }
}

// the generator of the GameCube disc padding (a lagged Fibonacci generator), seeded from 17 words
sealed class JunkGen
{
    const int K = 521, J = 32;
    readonly uint[] b = new uint[K];
    int pos;
    public void SetSeed(byte[] d, int at)
    {
        for (int i = 0; i < 17; i++) b[i] = DiscImage.Be32(d, at + i * 4);
        for (int i = 17; i < K; i++) b[i] = (b[i - 17] << 23) ^ (b[i - 16] >> 9) ^ b[i - 1];
        for (int i = 0; i < K; i++)
        {
            uint x = b[i];
            b[i] = (x & 0xFF00FFFF) | ((x >> 2) & 0x00FF0000);
        }
        for (int i = 0; i < 4; i++) Step();
        pos = 0;
    }
    void Step()
    {
        for (int i = 0; i < J; i++) b[i] ^= b[i + K - J];
        for (int i = J; i < K; i++) b[i] ^= b[i - J];
    }
    public void Forward(int bytes)
    {
        pos += bytes;
        while (pos >= K * 4)
        {
            Step();
            pos -= K * 4;
        }
    }
    public void GetBytes(byte[] o, int at, int n)
    {
        while (n > 0)
        {
            int w = pos >> 2, s = 24 - (pos & 3) * 8;
            o[at++] = (byte)(b[w] >> s);
            n--;
            if (++pos == K * 4)
            {
                Step();
                pos = 0;
            }
        }
    }
}

// ---------------------------------------------------------------- zstd (RFC 8878), decoder only
static class Zstd
{
    static IOException Bad() => new IOException(Lang.S("O arquivo do disco está incompleto ou danificado."));

    sealed class Fse
    {
        public int Log;
        public byte[] Sym;
        public byte[] Bits;
        public int[] Base;
        public static Fse Build(short[] norm, int maxSym, int log)
        {
            int size = 1 << log, high = size - 1;
            var t = new Fse { Log = log, Sym = new byte[size], Bits = new byte[size], Base = new int[size] };
            var next = new int[maxSym + 1];
            for (int s = 0; s <= maxSym; s++)
            {
                if (norm[s] == -1)
                {
                    t.Sym[high--] = (byte)s;
                    next[s] = 1;
                }
                else
                    next[s] = norm[s];
            }
            int step = (size >> 1) + (size >> 3) + 3, mask = size - 1, p = 0;
            for (int s = 0; s <= maxSym; s++)
                for (int i = 0; i < norm[s]; i++)
                {
                    t.Sym[p] = (byte)s;
                    do p = (p + step) & mask;
                    while (p > high);
                }
            if (p != 0) throw Bad();
            for (int u = 0; u < size; u++)
            {
                int s = t.Sym[u], ns = next[s]++;
                int nb = log - HighBit((uint)ns);
                t.Bits[u] = (byte)nb;
                t.Base[u] = (ns << nb) - size;
            }
            return t;
        }
        public static Fse Rle(byte s) => new Fse { Log = 0, Sym = new[] { s }, Bits = new byte[1], Base = new int[1] };
    }

    static int HighBit(uint v)
    {
        int r = 0;
        while ((v >>= 1) != 0) r++;
        return r;
    }

    // FSE table description (forward bit order); returns the bytes used
    static int ReadNorm(byte[] d, int at, int end, int maxSym, int maxLog, out short[] norm, out int log, out int nsym)
    {
        norm = new short[256];
        long bit = (long)at * 8;
        uint Peek(int n)
        {
            ulong v = 0;
            long by = bit >> 3;
            int sh = (int)(bit & 7);
            for (int i = 0; i < 5 && by + i < end; i++) v |= (ulong)d[by + i] << (8 * i);
            return (uint)((v >> sh) & ((1UL << n) - 1));
        }
        log = (int)Peek(4) + 5;
        bit += 4;
        if (log > maxLog) throw Bad();
        int remaining = (1 << log) + 1, threshold = 1 << log, nb = log + 1, s = 0;
        bool prev0 = false;
        while (remaining > 1 && s <= maxSym)
        {
            if (prev0)
            {
                int n0 = s;
                while (true)
                {
                    uint r = Peek(2);
                    bit += 2;
                    n0 += (int)r;
                    if (r != 3) break;
                }
                if (n0 > maxSym + 1) throw Bad();
                while (s < n0) norm[s++] = 0;
                if (s > maxSym) break;
            }
            int max = (2 * threshold - 1) - remaining;
            uint v = Peek(nb);
            int count;
            if ((v & (threshold - 1)) < max)
            {
                count = (int)(v & (threshold - 1));
                bit += nb - 1;
            }
            else
            {
                count = (int)(v & (2 * threshold - 1));
                if (count >= threshold) count -= max;
                bit += nb;
            }
            count--;
            remaining -= count < 0 ? -count : count;
            norm[s++] = (short)count;
            prev0 = count == 0;
            while (remaining < threshold)
            {
                nb--;
                threshold >>= 1;
            }
        }
        if (remaining != 1 || bit > (long)end * 8) throw Bad();
        nsym = s;
        return (int)((bit + 7) >> 3) - at;
    }

    // a backward bit stream (bits read from the end; the last byte's top set bit marks the start)
    struct BitsBack
    {
        byte[] d;
        int start;
        public long Left;
        public BitsBack(byte[] data, int s, int end)
        {
            d = data;
            start = s;
            if (end <= s || data[end - 1] == 0) throw Bad();
            Left = (long)(end - s) * 8 - (8 - HighBit(data[end - 1]));
        }
        public uint Read(int n)
        {
            if (n == 0) return 0;
            long lo = Left - n;
            Left = lo;
            ulong v;
            if (lo >= 0)
                v = Load(lo, n);
            else
            {
                int have = n + (int)lo;
                v = have > 0 ? Load(0, have) << (int)(-lo) : 0;
            }
            return (uint)v;
        }
        ulong Load(long bitAt, int n)
        {
            long by = bitAt >> 3;
            int sh = (int)(bitAt & 7);
            ulong v = 0;
            int idx = start + (int)by, lim = d.Length;
            for (int i = 0; i < 8 && idx + i < lim; i++) v |= (ulong)d[idx + i] << (8 * i);
            return (v >> sh) & ((1UL << n) - 1);
        }
    }

    static readonly short[] LLdef = { 4, 3, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1,  1,  2,  2,
                                      2, 2, 2, 2, 2, 2, 2, 3, 2, 1, 1, 1, 1, 1, -1, -1, -1, -1 };
    static readonly short[] MLdef = { 1, 4, 3, 2, 2, 2, 2, 2, 2, 1, 1,  1,  1,  1,  1,  1,  1, 1,
                                      1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,  1,  1,  1,  1,  1,  1, 1,
                                      1, 1, 1, 1, 1, 1, 1, 1, 1, 1, -1, -1, -1, -1, -1, -1, -1 };
    static readonly short[] OFdef = { 1, 1, 1, 1, 1, 1, 2, 2, 2, 1,  1,  1,  1,  1, 1,
                                      1, 1, 1, 1, 1, 1, 1, 1, 1, -1, -1, -1, -1, -1 };
    static readonly int[] LLbase = { 0,  1,  2,   3,   4,   5,    6,    7,    8,    9,     10,    11,
                                     12, 13, 14,  15,  16,  18,   20,   22,   24,   28,    32,    40,
                                     48, 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768, 65536 };
    static readonly byte[] LLbits = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,  0,  0,  0,  0,  1,  1,
                                      1, 1, 2, 2, 3, 3, 4, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
    static readonly int[] MLbase = { 3,  4,   5,   6,   7,    8,    9,    10,   11,    12,    13,   14, 15, 16,
                                     17, 18,  19,  20,  21,   22,   23,   24,   25,    26,    27,   28, 29, 30,
                                     31, 32,  33,  34,  35,   37,   39,   41,   43,    47,    51,   59, 67, 83,
                                     99, 131, 259, 515, 1027, 2051, 4099, 8195, 16387, 32771, 65539 };
    static readonly byte[] MLbits = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,  0,  0,  0,  0,  0,  0, 0,
                                      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,  0,  0,  0,  1,  1,  1, 1,
                                      2, 2, 3, 3, 4, 4, 5, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
    static Fse s_ll, s_ml, s_of;
    static Fse DefLL => s_ll ??= Fse.Build(LLdef, 35, 6);
    static Fse DefML => s_ml ??= Fse.Build(MLdef, 52, 6);
    static Fse DefOF => s_of ??= Fse.Build(OFdef, 28, 5);

    sealed class Huff
    {
        public int MaxBits;
        public byte[] Sym;
        public byte[] Bits;
    }

    sealed class State
    {
        public Huff H;
        public Fse LL, ML, OF;
        public int[] Rep = { 1, 4, 8 };
    }

    public static byte[] Decode(byte[] src, int outLen) => Decode(src, outLen, outLen);

    // the first bytes alone, of a stream that may be much longer (a block has at most 128 KB)
    public static byte[] DecodeStart(byte[] src, int want) => Decode(src, want + (1 << 17), want);

    // a whole file of one frame, at most `most` bytes: the size it states, or else what comes out
    public static byte[] DecodeAll(byte[] src, int most)
    {
        if (src.Length < 9 || BitConverter.ToUInt32(src, 0) != 0xFD2FB528) throw Bad();
        int d = src[4], flag = d >> 6, dict = d & 3, at = 5 + ((d & 0x20) != 0 ? 0 : 1) + (dict == 3 ? 4 : dict);
        long size = flag == 0   ? ((d & 0x20) != 0 ? src[at] : -1)
                    : flag == 1 ? BitConverter.ToUInt16(src, at) + 256
                    : flag == 2 ? BitConverter.ToUInt32(src, at)
                                : BitConverter.ToInt64(src, at);
        if (size > most || size < -1) throw Bad();
        if (size >= 0) return Decode(src, (int)size, (int)size);
        int made;
        var o = Decode(src, most, most, out made);
        Array.Resize(ref o, made);
        return o;
    }

    static byte[] Decode(byte[] src, int outLen, int want)
    {
        int made;
        var o = Decode(src, outLen, want, out made);
        if (made != outLen && !(want < outLen && made >= want)) throw Bad();
        return o;
    }
    static byte[] Decode(byte[] src, int outLen, int want, out int made)
    {
        var o = new byte[outLen];
        int op = 0, ip = 0;
        made = 0;
        while (ip + 4 <= src.Length && op < want)
        {
            uint magic = BitConverter.ToUInt32(src, ip);
            if ((magic & 0xFFFFFFF0) == 0x184D2A50)
            {
                ip += 8 + (int)BitConverter.ToUInt32(src, ip + 4);
                continue;
            }
            if (magic != 0xFD2FB528) throw Bad();
            ip += 4;
            int fhd = src[ip++];
            int fcsFlag = fhd >> 6;
            bool single = (fhd & 0x20) != 0, check = (fhd & 4) != 0;
            int didFlag = fhd & 3;
            if (!single) ip++;
            ip += didFlag == 0 ? 0 : didFlag == 1 ? 1 : didFlag == 2 ? 2 : 4;
            ip += fcsFlag == 0 ? (single ? 1 : 0) : fcsFlag == 1 ? 2 : fcsFlag == 2 ? 4 : 8;
            var st = new State();
            while (true)
            {
                if (ip + 3 > src.Length) throw Bad();
                int bh = src[ip] | src[ip + 1] << 8 | src[ip + 2] << 16;
                ip += 3;
                bool last = (bh & 1) != 0;
                int type = (bh >> 1) & 3, size = bh >> 3;
                if (type == 0)
                {
                    Need(op, size, outLen);
                    Buffer.BlockCopy(src, ip, o, op, size);
                    op += size;
                    ip += size;
                }
                else if (type == 1)
                {
                    Need(op, size, outLen);
                    byte v = src[ip++];
                    for (int i = 0; i < size; i++) o[op++] = v;
                }
                else if (type == 2)
                {
                    op = Block(src, ip, ip + size, o, op, st);
                    ip += size;
                }
                else
                    throw Bad();
                if (want < outLen && op >= want)
                {
                    made = op;
                    return o;
                }
                if (last) break;
            }
            if (check) ip += 4;
        }
        made = op;
        return o;
    }

    static void Need(int op, int n, int len)
    {
        if (op + n > len) throw Bad();
    }

    static int Block(byte[] d, int ip, int end, byte[] o, int op, State st)
    {
        // literals
        int b0 = d[ip], lt = b0 & 3, sf = (b0 >> 2) & 3;
        int regen, comp = 0, hsz;
        if (lt < 2)
        {
            if ((sf & 1) == 0)
            {
                regen = b0 >> 3;
                hsz = 1;
            }
            else if (sf == 1)
            {
                regen = (b0 >> 4) | d[ip + 1] << 4;
                hsz = 2;
            }
            else
            {
                regen = (b0 >> 4) | d[ip + 1] << 4 | d[ip + 2] << 12;
                hsz = 3;
            }
        }
        else
        {
            if (sf < 2)
            {
                int h = b0 | d[ip + 1] << 8 | d[ip + 2] << 16;
                regen = (h >> 4) & 0x3FF;
                comp = (h >> 14) & 0x3FF;
                hsz = 3;
            }
            else if (sf == 2)
            {
                long h = (long)b0 | (long)d[ip + 1] << 8 | (long)d[ip + 2] << 16 | (long)d[ip + 3] << 24;
                regen = (int)((h >> 4) & 0x3FFF);
                comp = (int)((h >> 18) & 0x3FFF);
                hsz = 4;
            }
            else
            {
                long h =
                    (long)b0 | (long)d[ip + 1] << 8 | (long)d[ip + 2] << 16 | (long)d[ip + 3] << 24 | (long)d[ip + 4] << 32;
                regen = (int)((h >> 4) & 0x3FFFF);
                comp = (int)((h >> 22) & 0x3FFFF);
                hsz = 5;
            }
        }
        ip += hsz;
        byte[] lit;
        int litAt = 0;
        if (lt == 0)
        {
            lit = d;
            litAt = ip;
            ip += regen;
        }
        else if (lt == 1)
        {
            lit = new byte[regen];
            byte v = d[ip++];
            for (int i = 0; i < regen; i++) lit[i] = v;
        }
        else
        {
            int cend = ip + comp;
            if (lt == 2) { ip += ReadHuff(d, ip, cend, st); }
            else if (st.H == null)
                throw Bad();
            lit = new byte[regen];
            if (sf == 0)
                HuffStream(d, ip, cend, lit, 0, regen, st.H);
            else
            {
                int s1 = d[ip] | d[ip + 1] << 8, s2 = d[ip + 2] | d[ip + 3] << 8, s3 = d[ip + 4] | d[ip + 5] << 8;
                int p1 = ip + 6, p2 = p1 + s1, p3 = p2 + s2, p4 = p3 + s3;
                int q = (regen + 3) / 4;
                HuffStream(d, p1, p2, lit, 0, q, st.H);
                HuffStream(d, p2, p3, lit, q, q, st.H);
                HuffStream(d, p3, p4, lit, 2 * q, q, st.H);
                HuffStream(d, p4, cend, lit, 3 * q, regen - 3 * q, st.H);
            }
            ip = cend;
        }
        // sequences
        if (ip >= end)
        {
            Need(op, regen, o.Length);
            Buffer.BlockCopy(lit, litAt, o, op, regen);
            return op + regen;
        }
        int nseq = d[ip++];
        if (nseq >= 128)
        {
            if (nseq < 255)
                nseq = ((nseq - 128) << 8) + d[ip++];
            else
            {
                nseq = d[ip] + (d[ip + 1] << 8) + 0x7F00;
                ip += 2;
            }
        }
        if (nseq == 0)
        {
            Need(op, regen, o.Length);
            Buffer.BlockCopy(lit, litAt, o, op, regen);
            return op + regen;
        }
        int modes = d[ip++];
        st.LL = Table(d, ref ip, end, (modes >> 6) & 3, st.LL, DefLL, 35, 9);
        st.OF = Table(d, ref ip, end, (modes >> 4) & 3, st.OF, DefOF, 31, 8);
        st.ML = Table(d, ref ip, end, (modes >> 2) & 3, st.ML, DefML, 52, 9);
        var br = new BitsBack(d, ip, end);
        Fse LL = st.LL, OF = st.OF, ML = st.ML;
        int sLL = (int)br.Read(LL.Log), sOF = (int)br.Read(OF.Log), sML = (int)br.Read(ML.Log);
        int litEnd = litAt + regen;
        var rep = st.Rep;
        for (int n = 0; n < nseq; n++)
        {
            int ofc = OF.Sym[sOF], mlc = ML.Sym[sML], llc = LL.Sym[sLL];
            if (ofc > 31 || mlc > 52 || llc > 35) throw Bad();
            long ofv = (1L << ofc) + br.Read(ofc);
            int ml = MLbase[mlc] + (int)br.Read(MLbits[mlc]);
            int ll = LLbase[llc] + (int)br.Read(LLbits[llc]);
            int off;
            if (ofv > 3)
            {
                off = (int)(ofv - 3);
                rep[2] = rep[1];
                rep[1] = rep[0];
                rep[0] = off;
            }
            else
            {
                int a = (int)ofv + (ll == 0 ? 1 : 0);
                if (a == 1)
                    off = rep[0];
                else
                {
                    off = a == 4 ? rep[0] - 1 : rep[a - 1];
                    if (a != 2) rep[2] = rep[1];
                    rep[1] = rep[0];
                    rep[0] = off;
                }
            }
            if (n + 1 < nseq)
            {
                sLL = LL.Base[sLL] + (int)br.Read(LL.Bits[sLL]);
                sML = ML.Base[sML] + (int)br.Read(ML.Bits[sML]);
                sOF = OF.Base[sOF] + (int)br.Read(OF.Bits[sOF]);
            }
            if (litAt + ll > litEnd) throw Bad();
            Need(op, ll + ml, o.Length);
            Buffer.BlockCopy(lit, litAt, o, op, ll);
            litAt += ll;
            op += ll;
            if (off <= 0 || off > op) throw Bad();
            int from = op - off;
            if (off >= ml)
            {
                Buffer.BlockCopy(o, from, o, op, ml);
                op += ml;
            }
            else
                for (int i = 0; i < ml; i++) o[op++] = o[from + i];
        }
        int rest = litEnd - litAt;
        Need(op, rest, o.Length);
        Buffer.BlockCopy(lit, litAt, o, op, rest);
        return op + rest;
    }

    static Fse Table(byte[] d, ref int ip, int end, int mode, Fse prev, Fse def, int maxSym, int maxLog)
    {
        switch (mode)
        {
        case 0:
            return def;
        case 1:
            return Fse.Rle(d[ip++]);
        case 2: {
            ip += ReadNorm(d, ip, end, maxSym, maxLog, out var norm, out int log, out int ns);
            return Fse.Build(norm, ns - 1, log);
        }
        default:
            return prev ?? throw Bad();
        }
    }

    static int ReadHuff(byte[] d, int ip, int end, State st)
    {
        int hb = d[ip];
        var w = new byte[256];
        int nw, used;
        if (hb >= 128)
        {
            nw = hb - 127;
            for (int i = 0; i < nw; i++) w[i] = (byte)((i & 1) == 0 ? d[ip + 1 + i / 2] >> 4 : d[ip + 1 + i / 2] & 15);
            used = 1 + (nw + 1) / 2;
        }
        else
        {
            int fend = ip + 1 + hb;
            int hs = ReadNorm(d, ip + 1, fend, 255, 6, out var norm, out int log, out int ns);
            var t = Fse.Build(norm, ns - 1, log);
            var br = new BitsBack(d, ip + 1 + hs, fend);
            int s1 = (int)br.Read(log), s2 = (int)br.Read(log);
            nw = 0;
            while (true)
            {
                if (nw >= 255) throw Bad();
                w[nw++] = t.Sym[s1];
                s1 = t.Base[s1] + (int)br.Read(t.Bits[s1]);
                if (br.Left < 0)
                {
                    w[nw++] = t.Sym[s2];
                    break;
                }
                if (nw >= 255) throw Bad();
                w[nw++] = t.Sym[s2];
                s2 = t.Base[s2] + (int)br.Read(t.Bits[s2]);
                if (br.Left < 0)
                {
                    w[nw++] = t.Sym[s1];
                    break;
                }
            }
            used = 1 + hb;
        }
        // the last weight is implied
        long total = 0;
        for (int i = 0; i < nw; i++)
        {
            if (w[i] > 11) throw Bad();
            if (w[i] > 0) total += 1L << (w[i] - 1);
        }
        if (total == 0) throw Bad();
        int maxBits = HighBit((uint)total) + 1;
        long left = (1L << maxBits) - total;
        if ((left & (left - 1)) != 0) throw Bad();
        w[nw++] = (byte)(HighBit((uint)left) + 1);
        if (maxBits > 11) throw Bad();
        var h = new Huff { MaxBits = maxBits, Sym = new byte[1 << maxBits], Bits = new byte[1 << maxBits] };
        var rank = new int[maxBits + 2];
        var count = new int[maxBits + 2];
        for (int i = 0; i < nw; i++) count[w[i]]++;
        int next = 0;
        for (int r = 1; r <= maxBits; r++)
        {
            rank[r] = next;
            next += count[r] << (r - 1);
        }
        for (int s = 0; s < nw; s++)
        {
            int r = w[s];
            if (r == 0) continue;
            int len = 1 << (r - 1);
            for (int i = 0; i < len; i++)
            {
                h.Sym[rank[r] + i] = (byte)s;
                h.Bits[rank[r] + i] = (byte)(maxBits + 1 - r);
            }
            rank[r] += len;
        }
        st.H = h;
        return used;
    }

    static void HuffStream(byte[] d, int s, int e, byte[] o, int at, int n, Huff h)
    {
        var br = new BitsBack(d, s, e);
        int mb = h.MaxBits;
        for (int i = 0; i < n; i++)
        {
            long save = br.Left;
            int v = (int)br.Read(mb);
            o[at + i] = h.Sym[v];
            br.Left = save - h.Bits[v];
        }
        if (br.Left != 0) throw Bad();
    }
}

// ---------------------------------------------------------------- LZMA / LZMA2, decoder only
static class Lzma
{
    static IOException Bad() => new IOException(Lang.S("O arquivo do disco está incompleto ou danificado."));

    sealed class Rc
    {
        byte[] d;
        int p, end;
        uint range, code;
        public void Init(byte[] data, int at, int e)
        {
            d = data;
            p = at;
            end = e;
            range = 0xFFFFFFFF;
            code = 0;
            if (Next() != 0) throw Bad();
            for (int i = 0; i < 4; i++) code = (code << 8) | Next();
        }
        byte Next() => p < end ? d[p++] : (byte)0;
        public int Bit(ushort[] pr, int i)
        {
            uint bound = (range >> 11) * pr[i];
            int b;
            if (code < bound)
            {
                range = bound;
                pr[i] += (ushort)((2048 - pr[i]) >> 5);
                b = 0;
            }
            else
            {
                range -= bound;
                code -= bound;
                pr[i] -= (ushort)(pr[i] >> 5);
                b = 1;
            }
            if (range < (1u << 24))
            {
                range <<= 8;
                code = (code << 8) | Next();
            }
            return b;
        }
        public uint Direct(int n)
        {
            uint r = 0;
            while (n-- > 0)
            {
                range >>= 1;
                uint t = code >= range ? 1u : 0u;
                if (t != 0) code -= range;
                r = (r << 1) | t;
                if (range < (1u << 24))
                {
                    range <<= 8;
                    code = (code << 8) | Next();
                }
            }
            return r;
        }
        public int Tree(ushort[] pr, int at, int bits)
        {
            int m = 1;
            for (int i = 0; i < bits; i++) m = (m << 1) | Bit(pr, at + m);
            return m - (1 << bits);
        }
        public int TreeRev(ushort[] pr, int at, int bits)
        {
            int m = 1, r = 0;
            for (int i = 0; i < bits; i++)
            {
                int b = Bit(pr, at + m);
                m = (m << 1) | b;
                r |= b << i;
            }
            return r;
        }
    }

    sealed class Dec
    {
        public int lc, lp, pb;
        ushort[] isMatch = new ushort[192], isRep = new ushort[12], g0 = new ushort[12], g1 = new ushort[12],
                 g2 = new ushort[12], rep0L = new ushort[192];
        ushort[] slot = new ushort[4 * 64], spec = new ushort[115], align = new ushort[16];
        ushort[] lit;
        Len len = new Len(), repLen = new Len();
        int state;
        uint r0, r1, r2, r3;
        public Rc rc = new Rc();

        sealed class Len
        {
            public ushort[] p = new ushort[2 + 16 * 8 + 16 * 8 + 256];
            public void Reset()
            {
                for (int i = 0; i < p.Length; i++) p[i] = 1024;
            }
            public int Get(Rc rc, int ps)
            {
                if (rc.Bit(p, 0) == 0) return rc.Tree(p, 2 + ps * 8 - 1 + 0, 3);
                if (rc.Bit(p, 1) == 0) return 8 + rc.Tree(p, 2 + 128 + ps * 8 - 1, 3);
                return 16 + rc.Tree(p, 2 + 256 - 1, 8);
            }
        }

        public void Props(int lcv, int lpv, int pbv)
        {
            lc = lcv;
            lp = lpv;
            pb = pbv;
            lit = new ushort[0x300 << (lc + lp)];
        }
        public void Reset()
        {
            foreach (var a in new[] { isMatch, isRep, g0, g1, g2, rep0L, slot, spec, align, lit })
                for (int i = 0; i < a.Length; i++) a[i] = 1024;
            len.Reset();
            repLen.Reset();
            state = 0;
            r0 = r1 = r2 = r3 = 0;
        }

        // decode until o[op..stop) is full (or the end marker)
        public int Run(byte[] o, int op, int stop)
        {
            int pbMask = (1 << pb) - 1, lpMask = (1 << lp) - 1;
            while (op < stop)
            {
                int ps = op & pbMask;
                if (rc.Bit(isMatch, (state << 4) + ps) == 0)
                {
                    int prev = op > 0 ? o[op - 1] : 0;
                    int b = 0x300 * (((op & lpMask) << lc) + (prev >> (8 - lc)));
                    int sym = 1;
                    if (state >= 7)
                    {
                        if (r0 >= op) throw Bad();
                        int mb = o[op - (int)r0 - 1];
                        while (sym < 0x100)
                        {
                            int mbit = (mb >> 7) & 1;
                            mb <<= 1;
                            int bit = rc.Bit(lit, b + ((1 + mbit) << 8) + sym);
                            sym = (sym << 1) | bit;
                            if (mbit != bit) break;
                        }
                    }
                    while (sym < 0x100) sym = (sym << 1) | rc.Bit(lit, b + sym);
                    o[op++] = (byte)sym;
                    state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
                    continue;
                }
                int n;
                if (rc.Bit(isRep, state) != 0)
                {
                    if (op == 0) throw Bad();
                    if (rc.Bit(g0, state) == 0)
                    {
                        if (rc.Bit(rep0L, (state << 4) + ps) == 0)
                        {
                            if (r0 >= op) throw Bad();
                            state = state < 7 ? 9 : 11;
                            o[op] = o[op - (int)r0 - 1];
                            op++;
                            continue;
                        }
                    }
                    else
                    {
                        uint dist;
                        if (rc.Bit(g1, state) == 0)
                            dist = r1;
                        else
                        {
                            if (rc.Bit(g2, state) == 0)
                                dist = r2;
                            else
                            {
                                dist = r3;
                                r3 = r2;
                            }
                            r2 = r1;
                        }
                        r1 = r0;
                        r0 = dist;
                    }
                    n = repLen.Get(rc, ps);
                    state = state < 7 ? 8 : 11;
                }
                else
                {
                    r3 = r2;
                    r2 = r1;
                    r1 = r0;
                    n = len.Get(rc, ps);
                    state = state < 7 ? 7 : 10;
                    int ls = n < 4 ? n : 3;
                    int sl = rc.Tree(slot, ls * 64 - 1 + 0, 6);
                    uint dist;
                    if (sl < 4)
                        dist = (uint)sl;
                    else
                    {
                        int nd = (sl >> 1) - 1;
                        dist = (uint)((2 | (sl & 1)) << nd);
                        if (sl < 14)
                            dist += (uint)rc.TreeRev(spec, (int)dist - sl - 1, nd);
                        else
                        {
                            dist += rc.Direct(nd - 4) << 4;
                            dist += (uint)rc.TreeRev(align, -1, 4);
                        }
                        if (dist == 0xFFFFFFFF) return op;   // end marker
                    }
                    r0 = dist;
                }
                n += 2;
                if (r0 >= op) throw Bad();
                int from = op - (int)r0 - 1;
                int k = Math.Min(n, stop - op);
                for (int i = 0; i < k; i++) o[op++] = o[from + i];
            }
            return op;
        }
    }

    public static byte[] DecodeLzma(byte[] src, byte[] props, int outLen)
    {
        if (props.Length < 1) throw Bad();
        int p = props[0];
        var d = new Dec();
        d.Props(p % 9, (p / 9) % 5, p / 45);
        d.Reset();
        d.rc.Init(src, 0, src.Length);
        var o = new byte[outLen];
        int op = d.Run(o, 0, outLen);
        if (op != outLen) throw Bad();
        return o;
    }

    public static byte[] DecodeLzma2(byte[] s, int outLen)
    {
        var o = new byte[outLen];
        int ip = 0, op = 0;
        var d = new Dec();
        bool haveProps = false;
        while (ip < s.Length)
        {
            int c = s[ip++];
            if (c == 0) break;
            if (c < 0x80)
            {
                if (c > 2) throw Bad();
                int n = ((s[ip] << 8) | s[ip + 1]) + 1;
                ip += 2;
                if (op + n > outLen) throw Bad();
                Buffer.BlockCopy(s, ip, o, op, n);
                ip += n;
                op += n;
                continue;
            }
            int un = ((c & 0x1F) << 16) + (s[ip] << 8) + s[ip + 1] + 1;
            int pk = (s[ip + 2] << 8) + s[ip + 3] + 1;
            ip += 4;
            int mode = (c >> 5) & 3;
            if (mode >= 2)
            {
                int p = s[ip++];
                d.Props(p % 9, (p / 9) % 5, p / 45);
                haveProps = true;
            }
            if (!haveProps) throw Bad();
            if (mode >= 1) d.Reset();
            if (op + un > outLen) throw Bad();
            d.rc.Init(s, ip, ip + pk);
            int got = d.Run(o, op, op + un);
            if (got != op + un) throw Bad();
            op = got;
            ip += pk;
        }
        if (op != outLen) throw Bad();
        return o;
    }
}

// ---------------------------------------------------------------- bzip2, decoder only
static class Bzip2
{
    static IOException Bad() => new IOException(Lang.S("O arquivo do disco está incompleto ou danificado."));

    sealed class Bits
    {
        readonly byte[] d;
        long bit;
        public Bits(byte[] data) { d = data; }
        public int Get(int n)
        {
            int v = 0;
            while (n-- > 0)
            {
                long by = bit >> 3;
                if (by >= d.Length) throw Bad();
                v = (v << 1) | ((d[by] >> (7 - (int)(bit & 7))) & 1);
                bit++;
            }
            return v;
        }
        public long GetL(int n)
        {
            long v = 0;
            while (n > 0)
            {
                int k = Math.Min(n, 24);
                v = (v << k) | (uint)Get(k);
                n -= k;
            }
            return v;
        }
        public bool End => (bit >> 3) >= d.Length;
    }

    public static byte[] Decode(byte[] src, int outLen)
    {
        var o = new byte[outLen];
        int op = 0;
        var b = new Bits(src);
        while (op < outLen && !b.End)
        {
            if (b.Get(8) != 'B' || b.Get(8) != 'Z' || b.Get(8) != 'h') throw Bad();
            int level = b.Get(8) - '0';
            if (level < 1 || level > 9) throw Bad();
            int max = level * 100000;
            var tt = new int[max];
            while (true)
            {
                long magic = b.GetL(48);
                if (magic == 0x177245385090L)
                {
                    b.Get(32);
                    break;
                }
                if (magic != 0x314159265359L) throw Bad();
                b.Get(32);
                if (b.Get(1) != 0) throw Bad();   // randomized blocks: not written for decades
                int orig = b.Get(24);
                // symbols in use
                var used = new bool[256];
                int nUsed = 0;
                int groups16 = b.Get(16);
                for (int i = 0; i < 16; i++)
                    if ((groups16 & (0x8000 >> i)) != 0)
                    {
                        int m = b.Get(16);
                        for (int j = 0; j < 16; j++)
                            if ((m & (0x8000 >> j)) != 0) used[i * 16 + j] = true;
                    }
                var seq = new byte[256];
                for (int i = 0; i < 256; i++)
                    if (used[i]) seq[nUsed++] = (byte)i;
                if (nUsed == 0) throw Bad();
                int alpha = nUsed + 2;
                int nGroups = b.Get(3), nSel = b.Get(15);
                if (nGroups < 2 || nGroups > 6 || nSel == 0) throw Bad();
                var mtfG = new byte[6];
                for (int i = 0; i < 6; i++) mtfG[i] = (byte)i;
                var sel = new byte[nSel];
                for (int i = 0; i < nSel; i++)
                {
                    int j = 0;
                    while (b.Get(1) != 0)
                    {
                        j++;
                        if (j >= nGroups) throw Bad();
                    }
                    byte v = mtfG[j];
                    for (; j > 0; j--) mtfG[j] = mtfG[j - 1];
                    mtfG[0] = v;
                    sel[i] = v;
                }
                var lens = new int[nGroups, alpha];
                for (int g = 0; g < nGroups; g++)
                {
                    int l = b.Get(5);
                    for (int s = 0; s < alpha; s++)
                    {
                        while (true)
                        {
                            if (l < 1 || l > 20) throw Bad();
                            if (b.Get(1) == 0) break;
                            l += b.Get(1) == 0 ? 1 : -1;
                        }
                        lens[g, s] = l;
                    }
                }
                // canonical codes per group: (limit, base, perm)
                var limit = new int[nGroups, 22];
                var bas = new int[nGroups, 22];
                var perm = new int[nGroups, 258];
                var minLen = new int[nGroups];
                for (int g = 0; g < nGroups; g++)
                {
                    int mn = 32, mx = 0;
                    for (int s = 0; s < alpha; s++)
                    {
                        mn = Math.Min(mn, lens[g, s]);
                        mx = Math.Max(mx, lens[g, s]);
                    }
                    minLen[g] = mn;
                    int pp = 0;
                    for (int l = mn; l <= mx; l++)
                        for (int s = 0; s < alpha; s++)
                            if (lens[g, s] == l) perm[g, pp++] = s;
                    int code = 0, idx = 0;
                    for (int l = mn; l <= 20; l++)
                    {
                        int cnt = 0;
                        for (int s = 0; s < alpha; s++)
                            if (lens[g, s] == l) cnt++;
                        bas[g, l] = idx - code;          // perm index = code + bas
                        code += cnt;
                        idx += cnt;
                        limit[g, l] = code - 1;          // largest code of this length
                        code <<= 1;
                    }
                }
                // MTF + RLE2 symbols -> tt
                var mtf = new byte[256];
                for (int i = 0; i < 256; i++) mtf[i] = (byte)i;
                var cnts = new int[256];
                int n = 0, gsel = 0, left = 0, run = 0, runBit = 1, cur = 0;
                while (true)
                {
                    if (left == 0)
                    {
                        if (gsel >= nSel) throw Bad();
                        cur = sel[gsel++];
                        left = 50;
                    }
                    left--;
                    int len = minLen[cur], c = b.Get(len);
                    while (len <= 20 && c > limit[cur, len])
                    {
                        len++;
                        c = (c << 1) | b.Get(1);
                    }
                    if (len > 20) throw Bad();
                    int sym = perm[cur, c + bas[cur, len]];
                    if (sym <= 1)
                    {
                        run += (sym + 1) * runBit;
                        runBit <<= 1;
                        if (run > max) throw Bad();
                        continue;
                    }
                    if (run > 0)
                    {
                        byte v = seq[mtf[0]];
                        if (n + run > max) throw Bad();
                        cnts[v] += run;
                        for (int i = 0; i < run; i++) tt[n++] = v;
                        run = 0;
                        runBit = 1;
                    }
                    if (sym == alpha - 1) break;
                    int k = sym - 1;
                    byte m = mtf[k];
                    for (; k > 0; k--) mtf[k] = mtf[k - 1];
                    mtf[0] = m;
                    byte ch = seq[m];
                    if (n >= max) throw Bad();
                    cnts[ch]++;
                    tt[n++] = ch;
                }
                if (orig >= n) throw Bad();
                // inverse BWT
                var cf = new int[256];
                int sum = 0;
                for (int i = 0; i < 256; i++)
                {
                    cf[i] = sum;
                    sum += cnts[i];
                }
                for (int i = 0; i < n; i++)
                {
                    int ch = tt[i] & 0xFF;
                    tt[cf[ch]++] |= i << 8;
                }
                int pos = tt[orig] >> 8;
                // RLE1: four equal bytes then a count
                int last = -1, same = 0;
                for (int i = 0; i < n; i++)
                {
                    int e = tt[pos];
                    int ch = e & 0xFF;
                    pos = e >> 8;
                    if (same == 4)
                    {
                        if (op + ch > outLen) throw Bad();
                        for (int r = 0; r < ch; r++) o[op++] = (byte)last;
                        same = 0;
                        last = -1;
                        continue;
                    }
                    if (ch == last)
                        same++;
                    else
                    {
                        last = ch;
                        same = 1;
                    }
                    if (op >= outLen) throw Bad();
                    o[op++] = (byte)ch;
                }
            }
            break;   // one stream per group
        }
        if (op != outLen) throw Bad();
        return o;
    }
}
