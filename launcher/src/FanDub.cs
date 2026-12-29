// MGSTT 2.1 - fan dubs: a package the player has on this computer (.zst), put into the game's cutscenes.
// The format is in docs/FANDUB.md. Nothing is downloaded and no package comes with the launcher.
//
// The package's lines go into a copy of demo.dat (the disc's, or the Spanish dub's: "base"); that copy is kept in
// Data\fandub and, while the fan dub is on, moved to where the game looks first for the fan dub's language:
//   base "disc"      <mods>\fandub-<id>\discN\lang-<language>\demo.dat   (with the voices on ORIGINAL)
//   base "voice-es"  <mods>\voice-es\discN\lang-<language>\demo.dat      (with the voices on SPANISH (PSX))
// The mod's own files are never changed: off or removed, the game plays what it played before.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;

sealed class FanDubLine
{
    public string file { get; set; }
    public int disc { get; set; } = 1;
    public string scene { get; set; }  // the scene's first sector in demo.dat, in hexadecimal
    public double start { get; set; }
    public double original { get; set; }  // how much of the scene's own sound stays under the line (0..1)
}
sealed class FanDubInfo
{
    public int format { get; set; }
    public string id { get; set; }
    public string name { get; set; }
    public string author { get; set; }
    public string voices { get; set; }
    public string permission { get; set; }
    public string language { get; set; }
    public string region { get; set; }
    public string @base { get; set; } = "disc";
    public List<FanDubLine> lines { get; set; }
}
sealed class FanDubPackage
{
    public FanDubInfo Info;
    public Dictionary<string, float[][]> Sounds = new Dictionary<string, float[][]>();
}

static class FanDub
{
    const int Rate = 44100, Sector = 2048, MaxLines = 2000;
    const int MaxPacked = 128 << 20, MaxUnpacked = 256 << 20;
    const double Fade = 0.010;
    // the keys of Lang.cs
    public const string BadPackage = "Esse arquivo não é um pacote de fandub válido: ";
    public const string OtherEdition = "Esse fandub é para outra edição do jogo: ";
    public const string NoFit = "Uma fala do fandub não cabe na cena: ";
    public const string Already = "Já há um fandub instalado. Remova-o antes de instalar outro.";
    public const string NoBase = "Esse fandub precisa da dublagem espanhola (voice-es), que não está nesta instalação.";
    static MgsError Bad(string detail) => Err.E(507, Lang.S(BadPackage) + detail);

    // ---------- the package ----------
    public static FanDubPackage Open(string path)
    {
        if (new FileInfo(path).Length > MaxPacked) throw Bad("> 128 MB");
        byte[] tar;
        try
        {
            tar = Zstd.DecodeAll(File.ReadAllBytes(path), MaxUnpacked);
        }
        catch (Exception e) when (e is IndexOutOfRangeException || e is ArgumentException || e is OverflowException ||
                                  e is IOException && !(e is FileNotFoundException))
        {
            throw Bad("zstd");
        }
        var files = Untar(tar);
        FanDubInfo info;
        if (!files.TryGetValue("fandub.json", out var json))
        {
            if (!files.TryGetValue("tempos.txt", out var times)) throw Bad("tempos.txt");
            info = FromTimes(path, times);
        }
        else
            try
            {
                info = new JavaScriptSerializer().Deserialize<FanDubInfo>(
                    new UTF8Encoding(false, true).GetString(json).TrimStart('\uFEFF'));
            }
            catch (Exception e) when (e is ArgumentException || e is InvalidOperationException || e is FormatException)
            {
                throw Bad("fandub.json");
            }
        Validate(info);
        var p = new FanDubPackage { Info = info };
        foreach (var l in info.lines)
        {
            if (p.Sounds.ContainsKey(l.file)) continue;
            if (!files.TryGetValue(l.file, out var wav)) throw Bad(l.file);
            p.Sounds[l.file] = Wav(wav, l.file);
        }
        return p;
    }
    // The plain package: fala_01.wav, fala_02.wav... and tempos.txt, whose first line names the scene ("setor 1F2FA")
    // and whose others are "number;start;end" in seconds. A line's sound starts up to 0.08 s before its time (a little
    // air, less where the line before still speaks). It is the Spanish dub's, in Europe's edition.
    static FanDubInfo FromTimes(string path, byte[] times)
    {
        var rows = Encoding.UTF8.GetString(times)
                       .TrimStart('\uFEFF')
                       .Split('\n')
                       .Select(r => r.Trim())
                       .Where(r => r.Length > 0)
                       .ToArray();
        var scene = rows.Length > 1 ? Regex.Match(rows[0], "\\b(?:setor|sector) ([0-9A-Fa-f]{1,6})\\b") : Match.Empty;
        if (!scene.Success) throw Bad("tempos.txt: setor");
        var lines = new List<FanDubLine>();
        double said = 0;
        foreach (string r in rows.Skip(1))
        {
            var c = r.Split(';');
            double a = 0, b = 0;
            var inv = System.Globalization.CultureInfo.InvariantCulture;
            const System.Globalization.NumberStyles num = System.Globalization.NumberStyles.AllowDecimalPoint;
            if (c.Length != 3 || !Regex.IsMatch(c[0], "\\A[0-9]{1,4}\\z") || !double.TryParse(c[1], num, inv, out a) ||
                !double.TryParse(c[2], num, inv, out b) || b <= a || a < said - 0.001)
                throw Bad("tempos.txt: " + (r.Length > 40 ? r.Substring(0, 40) : r));
            lines.Add(new FanDubLine { file = "fala_" + c[0] + ".wav", scene = scene.Groups[1].Value,
                                       start = Math.Max(a - 0.08, said) });
            said = b;
        }
        string name = Path.GetFileName(path);
        foreach (string e in new[] { ".zst", ".tar" })
            if (name.EndsWith(e, StringComparison.OrdinalIgnoreCase)) name = name.Substring(0, name.Length - 4);
        string id = Regex.Replace(name.ToLowerInvariant(), "[^a-z0-9]+", "-").Trim('-');
        id = id.Length > 32 ? id.Substring(0, 32) : id;
        return new FanDubInfo { format = 1,         id = id == "" ? "fandub" : id,
                                name = name,        author = "-",
                                voices = "-",       permission = "-",
                                language = "es",    region = "PAL",
                                @base = "voice-es", lines = lines };
    }
    static void Validate(FanDubInfo i)
    {
        if (i == null || i.format != 1) throw Bad("format");
        if (i.id == null || !Regex.IsMatch(i.id, "\\A[a-z0-9][a-z0-9-]{0,31}\\z")) throw Bad("id");
        foreach (var f in new[] { ("name", i.name), ("author", i.author), ("voices", i.voices),
                                  ("permission", i.permission) })
            if (string.IsNullOrWhiteSpace(f.Item2) || f.Item2.Length > 400 || f.Item2.Any(char.IsControl))
                throw Bad(f.Item1);
        // (Brazilian Portuguese has cutscenes of its own, at other places)
        if (i.language == "pt-br" || Array.IndexOf(Lang.Codes, i.language) < 0) throw Bad("language");
        if (i.region != "PAL" && i.region != "USA" && i.region != "JAP") throw Bad("region");
        if (i.@base != "disc" && i.@base != "voice-es") throw Bad("base");
        if (i.lines == null || i.lines.Count == 0 || i.lines.Count > MaxLines) throw Bad("lines");
        foreach (var l in i.lines)
        {
            if (l == null || l.file == null || !SafeName(l.file)) throw Bad("lines: file");
            if (l.disc != 1 && l.disc != 2) throw Bad(l.file + ": disc");
            if (l.scene == null || !Regex.IsMatch(l.scene, "\\A[0-9A-Fa-f]{1,6}\\z")) throw Bad(l.file + ": scene");
            if (!(l.start >= 0 && l.start < 3600)) throw Bad(l.file + ": start");
            if (!(l.original >= 0 && l.original <= 1)) throw Bad(l.file + ": original");
        }
    }
    static bool SafeName(string n) => Regex.IsMatch(n, "\\A[A-Za-z0-9_-][A-Za-z0-9_.-]{0,99}\\z");
    // a tar's files by name, in memory only (one folder around them all is allowed; links and the like are not)
    static Dictionary<string, byte[]> Untar(byte[] t)
    {
        var o = new Dictionary<string, byte[]>(StringComparer.Ordinal);
        for (int p = 0; p + 512 <= t.Length && t[p] != 0;)
        {
            string name = Text(t, p, 100), size = Text(t, p + 124, 12).Trim();
            char type = (char)t[p + 156];
            long n = 0;
            if (size.Length == 0 || size.Any(c => c < '0' || c > '7')) throw Bad("tar");
            foreach (char c in size) n = n * 8 + (c - '0');
            p += 512;
            if (n > t.Length - p) throw Bad("tar");
            if (type == '0' || type == '\0')
            {
                if (name.StartsWith("./", StringComparison.Ordinal)) name = name.Substring(2);
                int cut = name.IndexOf('/');
                if (cut >= 0 && SafeName(name.Substring(0, cut))) name = name.Substring(cut + 1);
                if (!SafeName(name) || o.ContainsKey(name)) throw Bad("tar: " + name);
                var b = new byte[n];
                Buffer.BlockCopy(t, p, b, 0, (int)n);
                o[name] = b;
            }
            else if (type != '5' && type != 'x' && type != 'g')
                throw Bad("tar: " + name);
            p += (int)((n + 511) / 512 * 512);
        }
        return o;
    }
    static string Text(byte[] b, int at, int n)
    {
        int len = 0;
        while (len < n && b[at + len] != 0) len++;
        return Encoding.ASCII.GetString(b, at, len);
    }
    // 16-bit PCM at 44,100 Hz, one or two channels
    static float[][] Wav(byte[] b, string name)
    {
        if (b.Length < 44 || Text(b, 0, 4) != "RIFF" || Text(b, 8, 4) != "WAVE") throw Bad(name + ": WAV");
        int channels = 0;
        for (long p = 12; p + 8 <= b.Length;)
        {
            string id = Text(b, (int)p, 4);
            long n = BitConverter.ToUInt32(b, (int)p + 4);
            p += 8;
            if (id == "fmt " && n >= 16 && p + 16 <= b.Length)
            {
                channels = BitConverter.ToUInt16(b, (int)p + 2);
                int kind = BitConverter.ToUInt16(b, (int)p);
                if (kind != 1 && kind != 0xFFFE || channels < 1 || channels > 2 ||
                    BitConverter.ToInt32(b, (int)p + 4) != Rate || BitConverter.ToUInt16(b, (int)p + 14) != 16)
                    throw Bad(name + ": 44100 Hz, 16 bit, 1-2 ch");
            }
            else if (id == "data" && channels > 0)
            {
                int frames = (int)(Math.Min(n, b.Length - p) / (2 * channels));
                if (frames < Rate / 20) throw Bad(name + ": < 0.05 s");
                var o = new[] { new float[frames], new float[frames] };
                for (int i = 0; i < frames; i++)
                    for (int c = 0; c < 2; c++)
                        o[c][i] =
                            BitConverter.ToInt16(b, (int)p + (i * channels + (channels == 2 ? c : 0)) * 2) / 32768f;
                return o;
            }
            p += n + (n & 1);
        }
        throw Bad(name + ": WAV");
    }

    // ---------- installed ----------
    static string Store(string root) => Core.Safe(root, "Data\\fandub");
    static string InfoFile(string root) => Core.Safe(root, "Data\\fandub\\fandub.json");
    static string Kept(string root, int disc) => Core.Safe(root, "Data\\fandub\\disc" + disc + ".demo.dat");
    static string Folder(FanDubInfo i) => i.@base == "disc" ? "fandub-" + i.id : i.@base;
    static string Placed(string root, FanDubInfo i, int disc) => Core.Placed(root, "Data/mods/" + Folder(i) + "/disc" +
                                                                                       disc + "/lang-" + i.language +
                                                                                       "/demo.dat");
    static IEnumerable<int> Discs(FanDubInfo i) => i.lines.Select(l => l.disc).Distinct().OrderBy(d => d);

    // the fan dub installed here, or null
    public static FanDubInfo Installed(string root)
    {
        if (!File.Exists(InfoFile(root))) return null;
        var i = new JavaScriptSerializer().Deserialize<FanDubInfo>(File.ReadAllText(InfoFile(root), Encoding.UTF8));
        Validate(i);
        return i;
    }
    public static bool IsOn(string root, FanDubInfo i) => Discs(i).All(d => File.Exists(Placed(root, i, d)));

    public static void Install(string root, Installed game, FanDubPackage p, Action<double> progress)
    {
        var i = p.Info;
        if (i.region != game.region) throw Err.E(508, Lang.S(OtherEdition) + i.region);
        if (File.Exists(InfoFile(root))) throw Err.E(510, Lang.S(Already));
        string made = Store(root) + ".new";
        if (Directory.Exists(made)) Directory.Delete(made, true);  // (an installation cut short)
        if (Directory.Exists(Store(root))) Directory.Delete(Store(root), true);
        Directory.CreateDirectory(made);
        try
        {
            var discs = Discs(i).ToArray();
            for (int d = 0; d < discs.Length; d++)
            {
                int at = d;
                Make(root, game, p, discs[d], Path.Combine(made, "disc" + discs[d] + ".demo.dat"),
                     x => progress?.Invoke((at + x) / discs.Length));
            }
            File.WriteAllText(Path.Combine(made, "fandub.json"), new JavaScriptSerializer().Serialize(i),
                              new UTF8Encoding(false));
            Directory.Move(made, Store(root));
        }
        catch
        {
            if (Directory.Exists(made)) Directory.Delete(made, true);
            throw;
        }
        Turn(root, game, true);
    }
    static void Make(string root, Installed game, FanDubPackage p, int disc, string to, Action<double> progress)
    {
        DataPacks.ExtractFromDisc(Core.Safe(root, disc == 1 ? game.disc1 : game.disc2), "demo.dat", to);
        if (p.Info.@base != "disc")
        {
            // (the scenes' places are the edition's own: a dub made from another edition's demo.dat is no base here)
            string dub = Core.Placed(root, "Data/mods/" + p.Info.@base + "/disc" + disc + "/demo.dat");
            if (!File.Exists(dub) || new FileInfo(dub).Length != new FileInfo(to).Length)
                throw Err.E(504, Lang.S(NoBase));
            File.Copy(dub, to, true);
        }
        progress?.Invoke(0.1);
        var scenes = p.Info.lines.Where(l => l.disc == disc).GroupBy(l => Convert.ToInt32(l.scene, 16)).ToArray();
        using (var f = new FileStream(to, FileMode.Open, FileAccess.ReadWrite,
                                      FileShare.None)) for (int s = 0; s < scenes.Length; s++)
        {
            int at = s;
            Put(f, scenes[s].Key, scenes[s].OrderBy(l => l.start).ToArray(), p,
                x => progress?.Invoke(0.1 + 0.9 * (at + x) / scenes.Length));
        }
    }
    static void Put(Stream f, int sector, FanDubLine[] lines, FanDubPackage p, Action<double> progress)
    {
        string
            where = sector.ToString("X");
        try
        {
            var scene = DemoScene.Pieces(f, sector);
            var was = DemoScene.Read(f, scene);
            var v = new VorbisScene(was);
            if (v.Channels != 2 || v.Rate != Rate) throw Bad("scene " + where);
            var ranges = new List<long[]>();
            var length = new int[lines.Length];
            for (int n = 0; n < lines.Length; n++)
            {
                var l = lines[n];
                long a = (long)Math.Round(l.start * Rate), b = a + p.Sounds[l.file][0].Length;
                // (a line's last breath of air gives way to the next line)
                long next = n + 1 < lines.Length ? (long)Math.Round(lines[n + 1].start * Rate) : v.Samples;
                if (b > next && b - next <= Rate / 4 && next > a) b = next;
                if (b > v.Samples || ranges.Count > 0 && a < ranges[ranges.Count - 1][1])
                    throw Err.E(509, Lang.S(NoFit) + l.file);
                ranges.Add(new[] { a, b });
                length[n] = (int)(b - a);
            }
            long origin = Math.Max(0, ranges[0][0] - 8192), end = Math.Min(v.Samples, ranges.Last()[1] + 8192);
            var sound = v.Decode(origin, end);
            int fade = (int)(Fade * Rate);
            for (int n = 0; n < lines.Length; n++)
                for (int c = 0; c < 2; c++)
                {
                    var x = p.Sounds[lines[n].file][c];
                    for (int i = 0; i < length[n]; i++)
                    {
                        double w = Math.Min(1, (Math.Min(i, length[n] - 1 - i) + 1.0) / fade);
                        long t = ranges[n][0] + i - origin;
                        double o = sound[c][t] * (1 - w + w * lines[n].original) + x[i] * w;
                        sound[c][t] = (float)Math.Max(-1, Math.Min(1, o));
                    }
                }
            var ogg = v.Replace(sound, origin, ranges.ToArray(), was.Length, progress);
            DemoScene.CheckTimes(ogg, scene, Rate);
            Array.Clear(was, 0, was.Length);
            ogg.CopyTo(was, 0);
            DemoScene.Write(f, scene, was);
        }
        catch (InvalidDataException e)  // (no such scene, no room, or late for the game's clock)
        {
            Err.Ignore(e);
            throw Err.E(509, Lang.S(NoFit) + "scene " + where);
        }
    }

    // on: the copies where the game looks, and its voices on the base's; off: all back as it was
    public static void Turn(string root, Installed game, bool on)
    {
        var i = Installed(root);
        if (i == null) return;
        foreach (int d in Discs(i))
        {
            string kept = Kept(root, d), placed = Placed(root, i, d);
            if (on && !File.Exists(placed))
            {
                Directory.CreateDirectory(Path.GetDirectoryName(placed));
                File.Move(kept, placed);
            }
            else if (!on && File.Exists(placed))
            {
                File.Move(placed, kept);
                Tidy(Path.GetDirectoryName(placed), Folder(i));
            }
        }
        string ini = Core.Safe(root, game.profile + "\\settings.ini"),
               before = Core.Safe(root, "Data\\fandub\\voices.txt");
        string now;
        Core.ReadIni(ini).TryGetValue("voice_language", out now);
        string want = i.@base == "disc" ? "" : i.@base.Substring("voice-".Length);
        if (on)
        {
            if (!File.Exists(before)) File.WriteAllText(before, now ?? "");
            Core.WriteIni(ini, new Dictionary<string, string> { ["voice_language"] = want });
        }
        else if (File.Exists(before))
        {
            // (a choice the player made since then stays)
            if ((now ?? "") == want)
                Core.WriteIni(ini, new Dictionary<string, string> { ["voice_language"] = File.ReadAllText(before) });
            File.Delete(before);
        }
    }
    // the folders made for the copy, while empty, up to the mod's own
    static void Tidy(string dir, string mod)
    {
        for (int n = 0; n < 3 && !Directory.EnumerateFileSystemEntries(dir).Any(); n++)
        {
            bool last = string.Equals(Path.GetFileName(dir), mod, StringComparison.OrdinalIgnoreCase);
            Directory.Delete(dir);
            if (last) return;
            dir = Path.GetDirectoryName(dir);
        }
    }
    public static void Remove(string root, Installed game)
    {
        if (Installed(root) == null) return;
        Turn(root, game, false);
        Directory.Delete(Store(root), true);
    }
}
