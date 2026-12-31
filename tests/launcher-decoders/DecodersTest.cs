// The decoders of the disc images' formats (DiscDecoders.cs): files compressed by the reference programs come out whole
// (Vectors.cs), and damaged or short ones end in an error or in bytes of the right number, never in a loop. A damaged RVZ is
// E109, "damaged", with the place for the report, whatever the decoder stopped on (issue 25: it was E999, "unexpected").
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Security.Cryptography;

static class DecodersTest
{
    static int checks, bad;

    static void Is(bool ok, string what)
    {
        checks++;
        if (ok) return;
        bad++;
        Console.WriteLine("FAIL " + what);
    }

    static string Sha(byte[] b)
    { using (var h = SHA256.Create()) return string.Concat(h.ComputeHash(b).Select(x => x.ToString("x2"))); }

    static byte[] Decode(string codec, byte[] src, byte[] props, int length)
    {
        switch (codec)
        {
        case "zstd":
            return Zstd.Decode(src, length);
        case "bzip2":
            return Bzip2.Decode(src, length);
        case "lzma":
            return Lzma.DecodeLzma(src, props, length);
        default:
            return Lzma.DecodeLzma2(src, length);
        }
    }

    static byte[] Be(params ulong[] sized)  // (value, bytes)...
    {
        var o = new List<byte>();
        for (int i = 0; i < sized.Length; i += 2)
            for (int k = (int)sized[i + 1] - 1; k >= 0; k--) o.Add((byte)(sized[i] >> (8 * k)));
        return o.ToArray();
    }
    // a zstd frame that keeps its bytes as they are
    static byte[] Frame(byte[] d) => new byte[] { 0x28, 0xB5, 0x2F, 0xFD, 0xA0 }
                                         .Concat(BitConverter.GetBytes(d.Length))
                                         .Concat(BitConverter.GetBytes(d.Length << 3 | 1).Take(3))
                                         .Concat(d)
                                         .ToArray();

    // an RVZ of one group: the image `whole`, packed as `packed`
    static byte[] Rvz(byte[] whole, byte[] packed, Action<byte[]> table = null)
    {
        const int At = 0x200;
        var raw = Frame(Be(0x80, 8, (ulong)whole.Length - 0x80, 8, 0, 4, 1, 4));
        var groups = Frame(Be(At >> 2, 4, (uint)packed.Length | 0x80000000, 4, 0, 4));
        table?.Invoke(groups);
        int rawAt = (At + packed.Length + 3) & ~3, groupsAt = (rawAt + raw.Length + 3) & ~3;
        var disc = Be(1, 4, 5, 4, 5, 4, 0x20000, 4)
                       .Concat(whole.Take(0x80))
                       .Concat(Be(0, 4, 0x30, 4, 0, 8))
                       .Concat(new byte[20])
                       .Concat(Be(1, 4, (ulong)rawAt, 8, (ulong)raw.Length, 4, 1, 4, (ulong)groupsAt, 8,
                                  (ulong)groups.Length, 4))
                       .Concat(new byte[8])
                       .ToArray();
        var f = new byte[groupsAt + groups.Length];
        new byte[] { (byte)'R', (byte)'V', (byte)'Z', 1 }.CopyTo(f, 0);
        Be(0x01000000, 4, 0x00030000, 4, (ulong)disc.Length, 4).CopyTo(f, 4);
        Be((ulong)whole.Length, 8, (ulong)f.Length, 8).CopyTo(f, 0x24);
        disc.CopyTo(f, 0x48);
        packed.CopyTo(f, At);
        raw.CopyTo(f, rawAt);
        groups.CopyTo(f, groupsAt);
        return f;
    }

    static Exception Reading(string path, byte[] file, out byte[] got)
    {
        got = null;
        File.WriteAllBytes(path, file);
        try
        {
            using (var s = DiscImage.Open(path))
            {
                var b = new byte[s.Length];
                for (int at = 0, k; at < b.Length && (k = s.Read(b, at, b.Length - at)) > 0;) at += k;
                got = b;
            }
            return null;
        }
        catch (Exception e)
        {
            return e;
        }
    }

    static void DamagedDiscs(string work)
    {
        Directory.CreateDirectory(work);
        string path = Path.Combine(work, "disc.rvz");
        foreach (string name in new[] { "text", "rows", "runs" })
        {
            var v = Vectors.All.First(x => x[0] == name && x[1] == "zstd");
            byte[] packed = Convert.FromBase64String(v[5]), whole = Zstd.Decode(packed, int.Parse(v[2]));
            Is(Reading(path, Rvz(whole, packed), out var got) == null && got.SequenceEqual(whole),
               name + ": an RVZ whole");
            var rnd = new Random(25);
            int stopped = 0;
            for (int i = 0; i < 200; i++)
            {
                var d = (byte[])packed.Clone();
                d[rnd.Next(d.Length)] ^= (byte)(1 << rnd.Next(8));
                var e = Reading(path, Rvz(whole, d), out got);
                if (e == null) continue;  // (another image: its content tells)
                stopped++;
                Is(Err.CodeOf(e) == 109 && Err.WhereOf(e).Contains("method 5"),
                   name + ": damaged, " + i + ": E" + Err.CodeOf(e) + " " + e.GetType().Name);
            }
            Is(stopped > 20, name + ": damage that stops the decoder: " + stopped);
        }
        var some = new byte[5000];
        var bad = Reading(path, Rvz(some, Frame(some), t => t[4] = 0xFF), out _);
        Is(bad != null && Err.CodeOf(bad) == 109, "a damaged table");
        // what Windows says of the drive is not the file's damage
        foreach (int code in new[] { 23, 1117, 21, 32 })
        {
            var e = new IOException("x", unchecked((int)0x80070000) | code);
            Is(Err.Damaged(e, "") == e, "Windows' own error " + code);
        }
        var stop = new OperationCanceledException();
        Is(Err.Damaged(stop, "") == stop, "stopped by the player");
    }

    static int Main(string[] args)
    {
        DamagedDiscs(args[0]);
        var rnd = new Random(1998);
        foreach (var v in Vectors.All)
        {
            string what = v[0] + ", " + v[1];
            int length = int.Parse(v[2]);
            byte[] props = Convert.FromBase64String(v[4]), src = Convert.FromBase64String(v[5]);
            string got;
            try
            {
                got = Sha(Decode(v[1], src, props, length));
            }
            catch (Exception e)
            {
                got = e.GetType().Name + ": " + e.Message;
            }
            Is(got == v[3], what + ": " + got);
            if (v[1] == "zstd")
            {
                Is(Sha(Zstd.DecodeAll(src, length)) == v[3], what + ": all of it, the length not told");
                int want = Math.Min(length, 100);
                Is(Zstd.DecodeStart(src, want).Take(want).SequenceEqual(Zstd.Decode(src, length).Take(want)),
                   what + ": its start");
            }
            for (int i = 0; i < 24; i++)
            {
                var d = (byte[])src.Clone();
                if (i % 3 == 0)
                    Array.Resize(ref d, rnd.Next(d.Length));
                else
                    d[rnd.Next(d.Length)] ^= (byte)(1 << rnd.Next(8));
                var clock = Stopwatch.StartNew();
                int n;
                try
                {
                    n = Decode(v[1], d, props, length).Length;
                }
                catch (Exception e)
                {
                    n = e is OutOfMemoryException ? -1 : length;
                }
                Is(n == length && clock.ElapsedMilliseconds < 5000, what + ": damaged, " + i);
            }
        }
        Console.WriteLine(checks + " checks, " + bad + " fail");
        return bad == 0 ? 0 : 1;
    }
}
