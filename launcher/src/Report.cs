// MGSTT 2.1 - the installer's report: one click gathers exactly what we need to fix a disc problem, and nothing more.
// For each disc file: format, size, the disc ID, the CRC32 and SHA-1 of the
// whole disc image (the same numbers Redump lists) and the content check the installer itself uses; then the error
// code and the launcher and Windows versions. The report is copied to the clipboard and the GitHub form opens with it
// already filled in: the player reads it before sending. No game data, file names, raw error text, or user paths.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Threading;

static class Report
{
    public const string Repo = "https://github.com/Rickubik/Rickubik-TwinSnakes-PC";

    public static string Build(IEnumerable<string> files, string error, int code, Progress pr, CancellationToken ct)
    {
        var list = files.Where(f => !string.IsNullOrEmpty(f) && File.Exists(f))
                       .Distinct(StringComparer.OrdinalIgnoreCase)
                       .ToList();
        if (pr != null)
        {
            long total = 0;
            foreach (var f in list) try
                {
                    total += DiscImage.Length(f) * 2;
                }
                catch (Exception ignored)
                {
                    Err.Ignore(ignored);
                }
            pr.Total = Math.Max(1, total);
            pr.Done = 0;
        }
        var sb = new StringBuilder();
        sb.AppendLine("MGSTT install report");
        sb.AppendLine("launcher: " + Updater.Build + " | " + WindowsName() + " | language " + Lang.Code);
        if (code > 0 || !string.IsNullOrEmpty(error))
            sb.AppendLine("error: " + (code > 0 ? "E" + code + " (" + Err.Title(code) + ")" : "-") +
                          (string.IsNullOrEmpty(error) ? "" : " | Local error details omitted for privacy"));
        int n = 0;
        foreach (var f in list)
        {
            ct.ThrowIfCancellationRequested();
            sb.AppendLine();
            sb.AppendLine("file " + (++n) + ": " + FormatOf(f));
            Describe(sb, f, pr, ct);
        }
        if (list.Count == 0)
        {
            sb.AppendLine();
            sb.AppendLine("(no disc file chosen)");
        }
        return sb.ToString();
    }

    static string OneLine(string s) => s.Replace("\r", " ").Replace("\n", " ").Trim();

    static void Describe(StringBuilder sb, string f, Progress pr, CancellationToken ct)
    {
        try
        {
            sb.AppendLine("format: " + FormatOf(f) + " | file size " + new FileInfo(f).Length + " bytes");
        }
        catch (Exception e)
        {
            sb.AppendLine("format: unreadable | " + Err.Title(Err.CodeOf(e)));
            return;
        }
        try
        {
            var h = new byte[8];
            long len;
            using (var s = DiscImage.Open(f))
            {
                len = s.Length;
                s.Read(h, 0, 8);
            }
            string id = Encoding.ASCII.GetString(h, 0, 6).Replace('\0', ' ').Trim();
            sb.AppendLine("disc: " + (id.Length == 0 ? "?" : id) + " | disc " + (h[6] + 1) + " | revision " + h[7] +
                          " | image size " + len + " bytes" +
                          (len == DiscImage.GcSize  ? " (full)"
                           : len < DiscImage.GcSize ? " (smaller than a full disc)"
                                                    : " (larger than a full disc)"));
        }
        catch (Exception e)
        {
            sb.AppendLine("disc: unreadable | " + Err.Title(Err.CodeOf(e)));
        }
        try
        {
            DiscCheck.Inspect(f);
            sb.AppendLine("quick check: ok");
        }
        catch (Exception e)
        {
            sb.AppendLine("quick check: " + OneLine(Err.Title(Err.CodeOf(e)) + Err.WhereOf(e)));
        }
        try
        {
            var (crc, sha1) = Hashes(f, pr, ct);
            sb.AppendLine("crc32: " + crc + " | sha1: " + sha1 + " | " +
                          (Redump.TryGetValue(sha1, out var rd)
                               ? "Redump " + rd
                               : "not a Redump full ISO (fine for NKit, trimmed or converted dumps)"));
        }
        catch (OperationCanceledException)
        {
            throw;
        }
        catch (Exception e)
        {
            sb.AppendLine("hash: failed | " + OneLine(Err.Title(Err.CodeOf(e)) + Err.WhereOf(e)));
        }
        try
        {
            string c = DiscCheck.Content(f, pr, ct);
            string known = DiscCheck.KnownName(c);
            sb.AppendLine("content: " + c.Substring(0, 16) + "... | " +
                          (known != null ? "original " + known : "not an original disc this installer knows"));
        }
        catch (OperationCanceledException)
        {
            throw;
        }
        catch (Exception e)
        {
            sb.AppendLine("content: failed | " + OneLine(Err.Title(Err.CodeOf(e)) + Err.WhereOf(e)));
        }
    }

    // the file's format, as the player would name it
    // the full ISOs Redump lists (docs/DUMPS.md), by SHA-1
    static readonly Dictionary<string, string> Redump = new Dictionary<string, string> {
        ["e7ef51fd4e1d6030213b03cb315259c88e8474f8"] = "USA disc 1",
        ["53feecef9a16509d82946dee6a88d353c054f1ae"] = "USA disc 2",
        ["8335976eda2ffe46986e9251574c62befc8e8c0a"] = "Europe disc 1",
        ["28f3e671242b291ffbe825d0725258f7dbf09362"] = "Europe disc 2",
        ["7ddfe2365b1ac00e80a5d6c69305766965b2538c"] = "Japan disc 1",
        ["6669fbed0207282890a9a1c0d897c8c79de8c475"] = "Japan disc 2",
    };

    // "Windows 11 Pro 24H2 (build 26100) x64" (Environment.OSVersion stops at 6.2 without a manifest)
    public static string WindowsName()
    {
        try
        {
            using var k =
                Microsoft.Win32.Registry.LocalMachine.OpenSubKey(@"SOFTWARE\Microsoft\Windows NT\CurrentVersion");
            string build = k?.GetValue("CurrentBuild") as string ?? "";
            string name = k?.GetValue("ProductName") as string ?? "Windows";
            int.TryParse(build, out int b);
            if (b >= 22000) name = name.Replace("Windows 10", "Windows 11");
            string dv = k?.GetValue("DisplayVersion") as string ?? "";
            return name + (dv.Length > 0 ? " " + dv : "") + " (build " + build + ")" +
                   (Environment.Is64BitOperatingSystem ? " x64" : " x86");
        }
        catch
        {
            return "Windows " + Environment.OSVersion.Version;
        }
    }

    public static string FormatOf(string f)
    {
        var h = new byte[0x210];
        int got;
        using (var s = new FileStream(f, FileMode.Open, FileAccess.Read, FileShare.ReadWrite)) got =
            s.Read(h, 0, h.Length);
        if (got >= 4)
        {
            string a4 = Encoding.ASCII.GetString(h, 0, 4);
            if (BitConverter.ToUInt32(h, 0) == 0xB10BC001) return "GCZ";
            if (a4 == "CISO") return "CISO";
            if (a4 == "WIA\x01") return "WIA";
            if (a4 == "RVZ\x01") return "RVZ";
            if (h[0] == 'P' && h[1] == 'K') return "ZIP archive";
            if (a4.StartsWith("7z")) return "7z archive";
            if (a4 == "Rar!") return "RAR archive";
            if (a4 == "WBFS") return "WBFS (Wii)";
        }
        if (got >= 0x204 && Encoding.ASCII.GetString(h, 0x200, 4) == "NKIT") return "NKit ISO";
        long len = new FileInfo(f).Length;
        return len == DiscImage.GcSize  ? "ISO"
               : len < DiscImage.GcSize ? "ISO (trimmed or cut)"
                                        : "ISO (larger than a disc)";
    }

    // CRC32 and SHA-1 of the whole disc image, read as a plain ISO
    static (string crc, string sha1) Hashes(string f, Progress pr, CancellationToken ct)
    {
        var table = new uint[256];
        for (uint i = 0; i < 256; i++)
        {
            uint c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) != 0 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        uint crc = 0xFFFFFFFFu;
        using var sha = SHA1.Create();
        using var s = DiscImage.Open(f);
        var buf = new byte[1 << 20];
        for (int k; (k = s.Read(buf, 0, buf.Length)) > 0;)
        {
            ct.ThrowIfCancellationRequested();
            for (int i = 0; i < k; i++) crc = table[(crc ^ buf[i]) & 0xFF] ^ (crc >> 8);
            sha.TransformBlock(buf, 0, k, null, 0);
            if (pr != null) Interlocked.Add(ref pr.Done, k);
        }
        sha.TransformFinalBlock(buf, 0, 0);
        return ((crc ^ 0xFFFFFFFFu).ToString("x8"),
                BitConverter.ToString(sha.Hash).Replace("-", "").ToLowerInvariant());
    }

    // the GitHub form, filled in with the report (the player still reads it and clicks Submit)
    public static string IssueUrl(string report, int code)
    {
        string title = "[Install] " + (code > 0 ? "E" + code + " " + Err.Title(code) : "disc problem");
        string body = report.Length > 6000 ? report.Substring(0, 6000) : report;
        return Repo + "/issues/new?template=0-install-report.yml&title=" + Uri.EscapeDataString(title) +
               "&report=" + Uri.EscapeDataString(body);
    }
}
