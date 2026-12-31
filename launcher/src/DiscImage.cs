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
        catch (Exception e)
        {
            f.Dispose();
            var d = Err.Damaged(e, "its tables");
            if (d != e) throw d;
            throw;
        }
    }

    // the size of the ISO the file stands for
    public static long Length(string p)
    {
        using var s = Open(p);
        return s.Length;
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
    protected virtual string Kind => "";
    byte[] Decoded(long at, out long start)
    {
        try
        {
            return Block(at, out start);
        }
        catch (Exception e)
        {
            var d = Err.Damaged(e, "at 0x" + at.ToString("X") + " of the image" + Kind);
            if (d != e) throw d;
            throw;
        }
    }

    public override int Read(byte[] buffer, int offset, int count)
    {
        int done = 0;
        while (done < count && pos < Size)
        {
            if (cur == null || pos < curStart || pos >= curStart + cur.Length) cur = Decoded(pos, out curStart);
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

    protected override string Kind => ", method " + method + ", blocks of " + chunk;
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
