// MGSTT 2.1 - the launcher's art and sounds: built into the program (build.ps1), or read from an MGSTT.res beside it.
// The art went out to MGSTT.res to look less like a dropper to the antivirus models; VirusTotal went
// from 3/69 to 5/69 instead, so it is built in again. MGSTT.res stays readable when present:
//   "MGSTTRES" | u32 count | count x (u16 name length, name UTF-8, u32 size) | the files, in the same order
// When MGSTT.res is missing the resources built into the program are used (older builds), and with neither the
// launcher shows its plain backdrop.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Text;

static class LauncherArt
{
    public const string FileName = "MGSTT.res";
    static Dictionary<string, (int off, int len)> index;
    static byte[] data;
    static bool tried;

    static void Load()
    {
        if (tried) return;
        tried = true;
        try
        {
            string p = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, FileName);
            if (!File.Exists(p)) return;
            var b = File.ReadAllBytes(p);
            if (b.Length < 12 || Encoding.ASCII.GetString(b, 0, 8) != "MGSTTRES") return;
            int n = BitConverter.ToInt32(b, 8), at = 12;
            var list = new List<(string name, int len)>();
            for (int i = 0; i < n; i++)
            {
                int nl = BitConverter.ToUInt16(b, at);
                at += 2;
                string name = Encoding.UTF8.GetString(b, at, nl);
                at += nl;
                int len = BitConverter.ToInt32(b, at);
                at += 4;
                list.Add((name, len));
            }
            var ix = new Dictionary<string, (int, int)>(StringComparer.Ordinal);
            foreach (var (name, len) in list)
            {
                if (at + len > b.Length) return;
                ix[name] = (at, len);
                at += len;
            }
            index = ix;
            data = b;
        }
        catch
        {
            index = null;
            data = null;
        }
    }

    public static string[] Names()
    {
        Load();
        if (index != null) return index.Keys.ToArray();
        return Assembly.GetExecutingAssembly().GetManifestResourceNames();
    }

    public static Stream Open(string name)
    {
        Load();
        if (index != null)
            return index.TryGetValue(name, out var e) ? new MemoryStream(data, e.off, e.len, false) : null;
        return Assembly.GetExecutingAssembly().GetManifestResourceStream(name);
    }

    // (build) writes MGSTT.res from a folder: MGSTT.exe --pack-art <folder> <out>
    public static void Pack(string dir, string outPath)
    {
        var files = Directory.GetFiles(dir).OrderBy(f => Path.GetFileName(f), StringComparer.Ordinal).ToArray();
        using var o = new FileStream(outPath, FileMode.Create, FileAccess.Write);
        using var w = new BinaryWriter(o);
        w.Write(Encoding.ASCII.GetBytes("MGSTTRES"));
        w.Write(files.Length);
        foreach (var f in files)
        {
            var nb = Encoding.UTF8.GetBytes(Path.GetFileName(f));
            w.Write((ushort)nb.Length);
            w.Write(nb);
            w.Write((int)new FileInfo(f).Length);
        }
        foreach (var f in files) w.Write(File.ReadAllBytes(f));
    }
}
