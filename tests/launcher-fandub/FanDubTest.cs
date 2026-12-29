// Fan dub packages without any disc: what is read, what is refused, and that a refusal leaves nothing behind.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;

static class FanDubTest
{
    static int s_failed, s_checks;
    static string s_dir;
    static void Is(string what, object got, object want)
    {
        s_checks++;
        if (Equals(got, want)) return;
        s_failed++;
        Console.WriteLine("FAIL " + what + ": " + got + ", expected " + want);
    }
    static byte[] Tone(int rate, int bits)
    {
        int n = rate / 10, bytes = bits / 8;
        var ms = new MemoryStream();
        var w = new BinaryWriter(ms);
        w.Write(Encoding.ASCII.GetBytes("RIFF"));
        w.Write(36 + n * bytes);
        w.Write(Encoding.ASCII.GetBytes("WAVEfmt "));
        w.Write(16);
        w.Write((short)1);
        w.Write((short)1);
        w.Write(rate);
        w.Write(rate * bytes);
        w.Write((short)bytes);
        w.Write((short)bits);
        w.Write(Encoding.ASCII.GetBytes("data"));
        w.Write(n * bytes);
        for (int i = 0; i < n; i++)
            if (bits == 16)
                w.Write((short)(8000 * Math.Sin(2 * Math.PI * 440 * i / rate)));
            else
                w.Write((byte)128);
        return ms.ToArray();
    }
    static byte[] Tar(params(string name, byte[] data, char type)[] files)
    {
        var o = new MemoryStream();
        foreach (var f in files)
        {
            var h = new byte[512];
            Encoding.ASCII.GetBytes(f.name).CopyTo(h, 0);
            Encoding.ASCII.GetBytes(Convert.ToString(f.data.Length, 8).PadLeft(11, '0')).CopyTo(h, 124);
            h[156] = (byte)f.type;
            o.Write(h, 0, 512);
            o.Write(f.data, 0, f.data.Length);
            o.Write(new byte[512], 0, (512 - f.data.Length % 512) % 512);
        }
        o.Write(new byte[1024], 0, 1024);
        return o.ToArray();
    }
    // a zstd frame of raw blocks
    static byte[] Zst(byte[] d)
    {
        var o = new MemoryStream();
        var w = new BinaryWriter(o);
        w.Write(0xFD2FB528u);
        w.Write((byte)0xA0);  // one segment, its size in 4 bytes
        w.Write(d.Length);
        for (int p = 0; p < d.Length;)
        {
            int n = Math.Min(d.Length - p, 100000), last = p + n == d.Length ? 1 : 0, head = n << 3 | last;
            w.Write((byte)head);
            w.Write((byte)(head >> 8));
            w.Write((byte)(head >> 16));
            w.Write(d, p, n);
            p += n;
        }
        return o.ToArray();
    }
    static string Save(string name, byte[] d)
    {
        string p = Path.Combine(s_dir, name);
        File.WriteAllBytes(p, d);
        return p;
    }
    static int CodeOf(Action a)
    {
        try
        {
            a();
            return 0;
        }
        catch (Exception e)
        {
            return Err.CodeOf(e);
        }
    }
    static int Open(params(string name, byte[] data,
                           char type)[] files) => CodeOf(() => FanDub.Open(Save("p.tar.zst", Zst(Tar(files)))));

    static int Main(string[] args)
    {
        s_dir = Path.Combine(args[0], "packages");
        Directory.CreateDirectory(s_dir);
        byte[] wav = Tone(44100, 16);
        Func<string, byte[]> text = s => Encoding.UTF8.GetBytes(s);
        byte[] times = text("fala;inicio_s;fim_s (demo.dat setor 1F2FA)\r\n01;10.5;12\r\n02;12;13.25\r\n");
        var one = ("d/fala_01.wav", wav, '0');
        var two = ("d/fala_02.wav", wav, '0');

        var p = FanDub.Open(
            Save("My Dub.tar.zst", Zst(Tar(("d/", new byte[0], '5'), one, two, ("d/tempos.txt", times, '0')))));
        Is("id", p.Info.id, "my-dub");
        Is("edition", p.Info.region + " " + p.Info.@base + " " + p.Info.language, "PAL voice-es es");
        Is("lines",
           string.Join(" ", p.Info.lines.Select(
                                l => l.file + "@" + l.scene + "@" +
                                     l.start.ToString("0.000", System.Globalization.CultureInfo.InvariantCulture))),
           "fala_01.wav@1F2FA@10.420 fala_02.wav@1F2FA@12.000");
        Is("sounds", p.Sounds.Count + " " + p.Sounds["fala_01.wav"][0].Length, "2 4410");

        Is("no tempos.txt", Open(one, two), 507);
        Is("no scene", Open(one, ("d/tempos.txt", text("fala;a;b\n01;1;2\n"), '0')), 507);
        Is("a sound missing", Open(one, ("d/tempos.txt", times, '0')), 507);
        Is("ends before it starts", Open(one, ("d/tempos.txt", text("setor 1F2FA\n01;2;1\n"), '0')), 507);
        Is("another rate", Open(("d/fala_01.wav", Tone(48000, 16), '0'), two, ("d/tempos.txt", times, '0')), 507);
        Is("8 bits", Open(("d/fala_01.wav", Tone(44100, 8), '0'), two, ("d/tempos.txt", times, '0')), 507);
        Is("out of the folder", Open(("../../x.wav", wav, '0'), ("tempos.txt", times, '0')), 507);
        Is("a link", Open(("d/fala_01.wav", new byte[0], '2'), two, ("d/tempos.txt", times, '0')), 507);
        Is("not JSON", Open(("fandub.json", text("{"), '0')), 507);
        Is("not zstd", CodeOf(() => FanDub.Open(Save("x.zst", new byte[100]))), 507);
        byte[] whole = Zst(Tar(one, two, ("d/tempos.txt", times, '0')));
        Is("cut", CodeOf(() => FanDub.Open(Save("c.zst", whole.Take(whole.Length - 3000).ToArray()))), 507);

        // another edition, and the Spanish dub missing: nothing is written
        string root = Path.Combine(args[0], "game");
        Directory.CreateDirectory(Path.Combine(root, "rt", "mods"));
        Directory.CreateDirectory(Path.Combine(root, "Data"));
        Directory.CreateDirectory(Path.Combine(root, "Profile"));
        var game = new Installed { region = "USA", disc1 = "Discs\\Disc 1.iso", disc2 = "Discs\\Disc 2.iso",
                                   profile = "Profile" };
        Is("another edition", CodeOf(() => FanDub.Install(root, game, p, null)), 508);
        game.region = "PAL";
        Is("no Spanish dub", CodeOf(() => FanDub.Install(root, game, p, null)) != 0, true);
        Is("nothing installed", FanDub.Installed(root), null);
        Is("nothing left", Directory.GetFiles(root, "*", SearchOption.AllDirectories).Length, 0);
        foreach (string code in Lang.Codes)
        {
            Lang.Code = code;
            foreach (string s in new[] { FanDub.BadPackage, FanDub.OtherEdition, FanDub.NoFit, FanDub.Already,
                                         FanDub.NoBase })
                if (code != "pt-br" && Lang.S(s) == s) Is(code + " text", s, "translated");
        }
        Console.WriteLine(s_checks + " checks, " + s_failed + " fail");
        return s_failed == 0 ? 0 : 1;
    }
}
