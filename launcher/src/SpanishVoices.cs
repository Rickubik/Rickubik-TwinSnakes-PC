// MGSTT 2.1 - the ten lines of the scene after the Ninja (Otacon and his cartoons) that the Spanish dub mod (voice-es)
// leaves in English, taken from the player's own disc: the Spanish edition of the PlayStation Metal Gear Solid, disc 1
// (SLES-01734). Nothing of that sound comes with the launcher: this file only has the times where each line goes.
//
//   source: MGS/ZMOVIE.STR, first movie, 647 XA sectors (stereo, 37,800 Hz)
//   target: voice-es\disc1\demo.dat (Europe's), the scene at sector 0x1F2FA: one Ogg Vorbis stream in pieces of 8 KB.
//           Only the packets of those ten lines are encoded again (VorbisScene.cs); every record keeps its place.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;

static class SpanishVoices
{
    public enum State
    {
        NoMod,         // no voice-es here (or not its known demo.dat)
        OtherEdition,  // America, Japan, Korea: the game leaves this mod's cutscenes out
        Ready,
        Done
    }
    const string Target = "Data/mods/voice-es/disc1/demo.dat";
    const long DemoSize = 426387456;
    const int Sector = 2048, SceneSector = 0x1F2FA;
    // the scene's sound as the mod has it, and its first million bytes (never changed here)
    const string SoundSha = "110b72784a1cf690825c5c31d3c9c187a6bbbc19cf4090af9acb28f2255131a2",
                 HeadSha = "8309149e8cab625ab910a08ac09c15312d79928e9c8186e413f0951baf194bce";
    const int HeadBytes = 1000000;
    const string MovieSha = "2e7acb14f15e429a7b20e4e12885da608a4247c583191a6146d1dd89b33200d8";
    const int MovieSectors = 647;

    // the keys of Lang.cs
    public const string NotRaw = "Esse arquivo não é a imagem completa (.bin) de um disco de PlayStation.";
    public const string WrongDisc = "Esse não é o disco 1 da edição espanhola do Metal Gear Solid (SLES-01734).";
    public const string Disc2 = "Esse é o disco 2: as falas estão no disco 1 (SLES-01734).";
    public const string Damaged = "A imagem do disco está danificada: o áudio das falas não confere.";
    public const string NoMod = "A dublagem espanhola (voice-es) não está nesta instalação.";
    public const string Failed = "As falas não puderam ser montadas; nada foi mudado.";
    public const string Edition = "Só a edição europeia usa a dublagem espanhola nas cenas.";

    // ---------- the lines ----------
    // seconds: where the piece starts and ends in the scene, and where it starts in the movie
    static readonly double[][] Pieces = { new[] { 86.073, 90.437, 0.192 },    new[] { 90.437, 93.365, 6.380 },
                                          new[] { 93.643, 96.947, 9.233 },    new[] { 96.947, 98.470, 12.417 },
                                          new[] { 98.470, 102.138, 15.157 },  new[] { 102.722, 105.330, 18.800 },
                                          new[] { 109.710, 116.717, 21.342 }, new[] { 116.717, 119.543, 29.607 } };
    // the end of an English word next to a Spanish line: lowered to a tenth
    static readonly double[][] Lowered = { new[] { 102.527, 102.762 }, new[] { 105.290, 105.380 } };
    const double Gain = 0.9624, Fade = 0.040, LowerFade = 0.020;
    const int SceneRate = 44100;
    static int At(double s) => (int)Math.Round(s * SceneRate);
    static double Ramp(int i, int n) => 0.5 - 0.5 * Math.Cos(Math.PI * i / (n - 1));

    // sound: the scene from sample `origin`; voice: the movie at the scene's rate
    static void Mix(float[][] sound, long origin, float[][] voice)
    {
        int f = (int)(Fade * SceneRate), g = (int)(LowerFade * SceneRate);
        for (int c = 0; c < 2; c++)
        {
            float[] o = sound[c], v = voice[c];
            Func<int, double> es = i => i >= 0 && i < v.Length ? v[i] * Gain : 0;
            for (int p = 0; p < Pieces.Length; p++)
            {
                int a = At(Pieces[p][0]), n = At(Pieces[p][1]) - a, src = At(Pieces[p][2]);
                bool joined = p > 0 && Pieces[p - 1][1] == Pieces[p][0];
                bool joins = p + 1 < Pieces.Length && Pieces[p + 1][0] == Pieces[p][1];
                int before = p > 0 ? At(Pieces[p][0] - Pieces[p - 1][0] + Pieces[p - 1][2]) : 0;
                for (int i = 0; i < n; i++)
                {
                    long t = a + i - origin;
                    double x = es(src + i), w = 1;
                    if (i < f && joined)
                        x = x * Ramp(i, f) + es(before + i) * (1 - Ramp(i, f));
                    else if (i < f)
                        w = Ramp(i, f);
                    if (n - 1 - i < f && !joins) w = Ramp(n - 1 - i, f);
                    o[t] = (float)(o[t] * (1 - w) + x * w);
                }
            }
            for (int p = 0; p < Lowered.Length; p++)
            {
                int a = At(Lowered[p][0]), n = At(Lowered[p][1]) - a;
                for (int i = 0; i < n; i++)
                {
                    int edge = p == 0 ? i : n - 1 - i;  // (the other end is under the Spanish line's own fade)
                    o[a + i - origin] *= (float)(edge < g ? 1 - 0.9 * Ramp(edge, g) : 0.1);
                }
            }
        }
    }

    // ---------- the PlayStation disc ----------
    const int Raw = 2352;
    static byte[] ReadSector(Stream f, long lba)
    {
        var b = new byte[Raw];
        if (lba < 0 || (lba + 1) * Raw > f.Length) throw Err.E(503, Lang.S(Damaged));
        f.Position = lba * Raw;
        for (int n = 0; n < Raw;)
        {
            int k = f.Read(b, n, Raw - n);
            if (k <= 0) throw Err.E(503, Lang.S(Damaged));
            n += k;
        }
        return b;
    }
    // a .cue: the .bin it names (its first one)
    static string Image(string path)
    {
        if (!path.EndsWith(".cue", StringComparison.OrdinalIgnoreCase)) return path;
        foreach (string line in File.ReadAllLines(path))
        {
            string l = line.Trim();
            if (!l.StartsWith("FILE", StringComparison.OrdinalIgnoreCase)) continue;
            int a = l.IndexOf('"'), b = l.LastIndexOf('"');
            string name = b > a ? l.Substring(a + 1, b - a - 1) : l.Split(' ').Skip(1).FirstOrDefault() ?? "";
            // (only a file next to the .cue)
            return Path.Combine(Path.GetDirectoryName(Path.GetFullPath(path)), Path.GetFileName(name));
        }
        throw Err.E(501, Lang.S(NotRaw));
    }
    static bool Find(Stream f, long lba, long size, string name, out long at, out long len)
    {
        at = len = 0;
        for (long s = 0; s < Math.Min(size, 1 << 20); s += Sector)
        {
            var d = ReadSector(f, lba + s / Sector);
            for (int p = 24; p < 24 + Sector && d[p] > 33;)
            {
                int n = d[p + 32];
                if (p + 33 + n > 24 + Sector) break;
                if (Encoding.ASCII.GetString(d, p + 33, n).Split(';')[0] == name)
                {
                    at = BitConverter.ToUInt32(d, p + 2);
                    len = BitConverter.ToUInt32(d, p + 10);
                    return true;
                }
                p += d[p];
            }
        }
        return false;
    }
    // the movie's sound: 2 channels at 37,800 Hz
    static float[][] ReadMovie(string path)
    {
        using (var f = new FileStream(Image(path), FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 16))
        {
            if (f.Length < 20 * Raw) throw Err.E(501, Lang.S(NotRaw));
            var pvd = ReadSector(f, 16);
            if (pvd[0] != 0 || pvd[1] != 0xFF || pvd[10] != 0xFF || pvd[11] != 0 || pvd[15] != 2 ||
                Encoding.ASCII.GetString(pvd, 25, 5) != "CD001")
                throw Err.E(501, Lang.S(NotRaw));
            long root = BitConverter.ToUInt32(pvd, 24 + 158), rootLen = BitConverter.ToUInt32(pvd, 24 + 166);
            long at, len;
            if (!Find(f, root, rootLen, "SLES_017.34", out at, out len))
                throw Err.E(502, Lang.S(Find(f, root, rootLen, "SLES_117.34", out at, out len) ? Disc2 : WrongDisc));
            if (!Find(f, root, rootLen, "MGS", out at, out len) || !Find(f, at, len, "ZMOVIE.STR", out at, out len))
                throw Err.E(503, Lang.S(Damaged));
            var sound = new List<byte[]>();
            using (var sha = SHA256.Create())
            {
                for (long i = 0; i < len / Sector && sound.Count < MovieSectors; i++)
                {
                    var s = ReadSector(f, at + i);
                    if ((s[18] & 4) == 0) continue;
                    var b = new byte[2304];
                    Buffer.BlockCopy(s, 24, b, 0, b.Length);
                    sound.Add(b);
                    sha.TransformBlock(b, 0, b.Length, null, 0);
                }
                sha.TransformFinalBlock(new byte[0], 0, 0);
                if (Hex(sha.Hash) != MovieSha) throw Err.E(503, Lang.S(Damaged));
            }
            return Adpcm(sound);
        }
    }
    static readonly int[] K0 = { 0, 60, 115, 98 }, K1 = { 0, 0, -52, -55 };
    static float[][] Adpcm(List<byte[]> sectors)
    {
        const int PerSector = 18 * 4 * 28;
        var o = new[] { new float[sectors.Count * PerSector], new float[sectors.Count * PerSector] };
        int[] s1 = new int[2], s2 = new int[2], n = new int[2];
        foreach (var d in sectors)
            for (int g = 0; g < 18; g++)
                for (int u = 0; u < 8; u++)
                {
                    int at = g * 128, prm = d[at + 4 + u], shift = prm & 15, k = prm >> 4 & 3, c = u & 1;
                    for (int w = 0; w < 28; w++)
                    {
                        int b = d[at + 16 + w * 4 + (u >> 1)], t = c == 1 ? b >> 4 : b & 15;
                        if (t >= 8) t -= 16;
                        int s = ((t << 12) >> shift) + ((s1[c] * K0[k] + s2[c] * K1[k] + 32) >> 6);
                        s = Math.Max(-32768, Math.Min(32767, s));
                        s2[c] = s1[c];
                        s1[c] = s;
                        o[c][n[c]++] = s / 32768f;
                    }
                }
        return o;
    }
    // 37,800 -> 44,100 Hz (6 samples in for 7 out)
    static float[] Resample(float[] x)
    {
        const int Half = 48;
        const double Cut = 0.96;
        var taps = new double [7][];
        for (int p = 0; p < 7; p++)
        {
            taps[p] = new double[Half * 2];
            double sum = 0;
            for (int i = 0; i < Half * 2; i++)
            {
                double t = i - Half + 1 - p / 7.0, a = Math.PI * t * Cut;
                double win = 0.42 + 0.5 * Math.Cos(Math.PI * t / Half) + 0.08 * Math.Cos(2 * Math.PI * t / Half);
                sum += taps[p][i] = (Math.Abs(a) < 1e-9 ? 1 : Math.Sin(a) / a) * win;
            }
            for (int i = 0; i < Half * 2; i++) taps[p][i] /= sum;
        }
        var o = new float[(long)x.Length * 7 / 6];
        for (int i = 0; i < o.Length; i++)
        {
            long num = (long)i * 6;
            int at = (int)(num / 7) - Half + 1;
            var t = taps[num % 7];
            double s = 0;
            for (int k = Math.Max(0, -at); k < t.Length && at + k < x.Length; k++) s += x[at + k] * t[k];
            o[i] = (float)s;
        }
        return o;
    }

    static string Hex(byte[] b) => string.Concat(b.Select(x => x.ToString("x2")));
    static string Sha(byte[] b, int n) { using (var s = SHA256.Create()) return Hex(s.ComputeHash(b, 0, n)); }

    // the sound as it was, kept while demo.dat is being written: one still there means the writing was cut short
    static string Pending(string root) => Core.Safe(root, "Data\\Config\\voice-es-otacon.pending");

    public static State Check(string root, string region)
    {
        if (region != "PAL") return State.OtherEdition;
        string demo = Core.Placed(root, Target);
        if (!File.Exists(demo) || new FileInfo(demo).Length != DemoSize) return State.NoMod;
        if (File.Exists(Pending(root))) Recover(root, demo);
        using (var f = new FileStream(demo, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
        {
            byte[] now;
            try
            {
                now = DemoScene.Read(f, DemoScene.Pieces(f, SceneSector));
            }
            catch (InvalidDataException)
            {
                return State.NoMod;
            }
            if (now.Length < HeadBytes || Sha(now, HeadBytes) != HeadSha) return State.NoMod;
            return Sha(now, now.Length) == SoundSha ? State.Ready : State.Done;
        }
    }
    static void Recover(string root, string demo)
    {
        var was = File.ReadAllBytes(Pending(root));
        if (Sha(was, was.Length) == SoundSha)
            using (var f = new FileStream(demo, FileMode.Open, FileAccess.ReadWrite, FileShare.None))
            {
                var scene = DemoScene.Pieces(f, SceneSector);
                if (scene.Sum(x => x.Room) == was.Length) DemoScene.Write(f, scene, was);
                f.Flush(true);
            }
        File.Delete(Pending(root));
    }

    // a new version over an older one: the scene as the player already had it there, with the lines in Spanish
    public static void Keep(string oldRoot, string newRoot, string region)
    {
        try
        {
            if (region != "PAL" || Check(oldRoot, region) != State.Done || Check(newRoot, region) != State.Ready)
                return;
            using (var from = new FileStream(
                       Core.Placed(oldRoot, Target), FileMode.Open, FileAccess.Read,
                       FileShare.ReadWrite)) using (var to = new FileStream(Core.Placed(newRoot, Target), FileMode.Open,
                                                                            FileAccess.ReadWrite, FileShare.None))
            {
                var a = DemoScene.Pieces(from, SceneSector);
                var b = DemoScene.Pieces(to, SceneSector);
                if (!a.Select(x => (x.At, x.Room, x.Time)).SequenceEqual(b.Select(x => (x.At, x.Room, x.Time)))) return;
                DemoScene.Write(to, b, DemoScene.Read(from, a));
                to.Flush(true);
            }
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);  // (the player can take them from the disc again)
        }
    }

    // the lines of the player's disc into the mod; progress 0..1
    public static void Import(string root, string region, string image, Action<double> progress)
    {
        var state = Check(root, region);
        if (state == State.OtherEdition) throw Err.E(505, Lang.S(Edition));
        if (state == State.NoMod) throw Err.E(504, Lang.S(NoMod));
        if (state == State.Done) return;
        var movie = ReadMovie(image);
        progress?.Invoke(0.05);
        string demo = Core.Placed(root, Target);
        using (var f = new FileStream(demo, FileMode.Open, FileAccess.ReadWrite, FileShare.None))
        {
            var scene = DemoScene.Pieces(f, SceneSector);
            var was = DemoScene.Read(f, scene);
            byte[] made;
            try
            {
                made = Build(was, scene, movie, x => progress?.Invoke(0.05 + 0.9 * x));
            }
            catch (InvalidDataException e)
            {
                Err.Ignore(e);
                throw Err.E(506, Lang.S(Failed));
            }
            File.WriteAllBytes(Pending(root), was);
            DemoScene.Write(f, scene, made);
            f.Flush(true);
            if (!DemoScene.Read(f, scene).SequenceEqual(made)) throw new IOException("demo.dat");
        }
        File.Delete(Pending(root));
        progress?.Invoke(1);
    }
    static byte[] Build(byte[] was, List<DemoScene.Piece> scene, float[][] movie, Action<double> progress)
    {
        var v = new VorbisScene(was);
        if (v.Channels != 2 || v.Rate != SceneRate) throw Err.E(504, Lang.S(NoMod));
        var voice = movie.Select(Resample).ToArray();
        long from = At(Pieces[0][0]), to = At(Pieces[Pieces.Length - 1][1]);
        long origin = from - 8192, end = Math.Min(v.Samples, to + 8192);
        var sound = v.Decode(origin, end);
        Mix(sound, origin, voice);
        var ogg =
            v.Replace(sound, origin, Pieces.Concat(Lowered).Select(x => new long[] { At(x[0]), At(x[1]) }).ToArray(),
                      was.Length, progress);
        DemoScene.CheckTimes(ogg, scene, SceneRate);
        var o = new byte[was.Length];
        ogg.CopyTo(o, 0);
        return o;
    }
}
