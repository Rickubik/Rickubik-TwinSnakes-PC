// The decoders of the disc images' formats (DiscDecoders.cs): files compressed by the reference programs come out whole
// (Vectors.cs), and damaged or short ones end in an error or in bytes of the right number, never in a loop.
using System;
using System.Diagnostics;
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

    static int Main(string[] args)
    {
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
