// MGSTT 2.1 - the game's data packs: downloaded (required) while installing, checked, unpacked and patched.
// dados.json (written by the packing tool): packs of parts ("<name>.<NNN>.rkz", zstd of an "RKPK1" stream: per file a JSON
// line {"p": path, "n": bytes} and its bytes), each part and file with its SHA-256; patches (xdelta3) that turn a file of
// the player's own disc into a mod's file. Where they come from: a "pacotes" folder next to the installer (offline), or
// the URL in payload\dados-url.txt (downloads resume where they stopped). Tools next to the installer: tools\zstd.exe,
// tools\libzstd.dll, tools\xzdec.exe + tools\liblzma-5.dll, tools\xdelta.exe (their licenses in LICENCAS).
// a pack says its codec ("xz" or "zstd", none = zstd); "joins" rebuild a file from one already placed (its
// first prefix_bytes) plus a tail shipped in a pack: the CG60 demo.dat = the PT-BR demo.dat + the 60-pose scenes.
// Each release names its own manifest (payload\dados-manifesto.txt: the file's name and its SHA-256), so the server can
// keep the ones older installers read, and nothing but what this release was tested with is ever installed. A pack marked
// "local" is never on a server: it is installed only when the player has it in the "pacotes" folder.
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Net;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Threading.Tasks;

class PackPart
{
    public string file { get; set; }
    public long bytes { get; set; }
    public string sha256 { get; set; }
}
class PackFile
{
    public string path { get; set; }
    public long bytes { get; set; }
    public string sha256 { get; set; }
}
class Pack
{
    public string name { get; set; }
    public string region { get; set; }
    public string codec { get; set; }
    public List<PackPart> parts { get; set; }
    public List<PackFile> files { get; set; }
    public long unpacked { get; set; }
    public bool optional { get; set; }  // the player chooses it (the art: issue #7)
    public bool local { get; set; }  // not ours to give away: only from the player's own "pacotes" folder
    public string label { get; set; }
}
class PatchFrom
{
    public string region { get; set; }
    public int disc { get; set; }
    public string @base { get; set; }
    public string base_sha256 { get; set; }
    public string patch { get; set; }
    public string pack { get; set; }  // the pack the patch comes in, when that one may be left out
    public long bytes { get; set; }
}
class PatchEntry
{
    public string path { get; set; }
    public long bytes { get; set; }
    public string sha256 { get; set; }
    public List<PatchFrom> from { get; set; }
}
class JoinEntry
{
    public string path { get; set; }
    public long bytes { get; set; }
    public string sha256 { get; set; }
    public string prefix { get; set; }
    public long prefix_bytes { get; set; }
    public string tail { get; set; }
}
class DataManifest
{
    public string version { get; set; }
    public string note { get; set; }
    public List<Pack> packs { get; set; }
    public List<PatchEntry> patches { get; set; }
    public List<JoinEntry> joins { get; set; }
}

// Where one run's packs come from, and what they are held to. Left out, it is the installer's own: the folders next to it.
// An installation that brings its content up to date has another (ContentUpdater.cs): its tools, its discs, and the
// manifest its version names.
sealed class PackSource
{
    public string Local;  // where the player may have parts already ("pacotes")
    public string Tools;  // zstd, xzdec, xdelta
    public string Url;  // https
    public string Name, Sha256;  // the manifest
    public Func<int, string> Disc;  // disc 1 and 2 (null: the ones in the stage folder)
}

static class DataPacks
{
    static readonly PackSource Own =
        new PackSource { Local = Path.Combine(Core.Root, "pacotes"), Tools = Path.Combine(Core.Root, "tools") };
    static string LocalDir => Own.Local;
    static string UrlFile => Path.Combine(Core.Root, "payload", "dados-url.txt");

    // The manifest this installer was made for: its file's name and SHA-256. Without that file (older bundles, a test's):
    // dados.json, whatever it holds.
    static string PinFile => Path.Combine(Core.Root, "payload", "dados-manifesto.txt");
    internal static void Expected(out string name, out string sha)
    {
        name = "dados.json";
        sha = null;
        if (!File.Exists(PinFile)) return;
        var l = File.ReadAllLines(PinFile).Select(x => x.Trim()).Where(x => x.Length > 0).ToArray();
        if (l.Length != 2 || l[1].Length != 64 || l[1].Any(c => !Uri.IsHexDigit(c)))
            throw Err.E(
                204,
                Lang.F(
                    "Arquivo do instalador corrompido ou faltando: {0}. Extraia o zip de novo (download incompleto, ou o antivírus apagou algo).",
                    "payload\\dados-manifesto.txt"));
        SafePart(LocalDir, l[0]);
        name = l[0];
        sha = l[1].ToLowerInvariant();
    }

    // where the packs come from, or null when this installer carries the data itself (older bundles). The address can be
    // another one (dados-url.txt next to the installer, for a private test): what comes from it is held to the same SHA-256
    public static string Source()
    {
        Expected(out string name, out string sha);
        if (File.Exists(Path.Combine(LocalDir, name))) return LocalDir;
        foreach (string f in sha == null ? new[] { UrlFile }
                                         : new[] { Path.Combine(Core.Root, "dados-url.txt"), UrlFile })
            if (File.Exists(f))
            {
                string u = File.ReadAllText(f).Trim();
                if (u.Length > 0)
                {
                    RequireHttps(u);
                    return u.TrimEnd('/');
                }
            }
        // (never an install without the game's data, in silence)
        if (sha != null) throw Err.E(208, Lang.F(NoPart, "pacotes\\" + name));
        return null;
    }
    // the same for a manifest named by an installation: next to its launcher, or at its https address
    public static string Source(PackSource at)
    {
        if (File.Exists(SafePart(at.Local, at.Name))) return at.Local;
        RequireHttps(at.Url);
        return at.Url.TrimEnd('/');
    }
    // the keys of Lang.cs
    public const string NoPart =
        "Falta uma parte dos dados do jogo: {0}. Copie-a de novo para a pasta \"pacotes\" ao lado do instalador.";
    public const string NotThere =
        "O servidor não tem esta parte dos dados do jogo: {0} (HTTP {1}). Avise no GitHub; o que já foi baixado fica guardado.";
    public const string OtherData =
        "Os dados encontrados não são os desta versão do instalador. Nada foi instalado. Baixe o instalador mais novo no GitHub.";
    static bool IsUrl(string s) => s.StartsWith("https://", StringComparison.OrdinalIgnoreCase) ||
                                   s.StartsWith("http://", StringComparison.OrdinalIgnoreCase);

    internal static void RequireHttps(string url)
    {
#if MGSTT_TESTS
        // (tests only, as in Updater.cs: a server on this computer; a release build has no such way around HTTPS)
        if (Uri.TryCreate(url, UriKind.Absolute, out var local) && local.Scheme == Uri.UriSchemeHttp &&
            local.IsLoopback && Env.On("MGSTT_UPDATE_ALLOW_FILE"))
            return;
#endif
        if (!Uri.TryCreate(url, UriKind.Absolute, out var uri) || uri.Scheme != Uri.UriSchemeHttps ||
            !string.IsNullOrEmpty(uri.UserInfo))
            throw Err.E(205, "HTTPS required for remote data packs.");
    }
    internal static string SafePart(string root, string name)
    {
        if (string.IsNullOrWhiteSpace(name) || name == "." || name == ".." ||
            name.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0 || name != Path.GetFileName(name) ||
            name.EndsWith(".") || name.EndsWith(" "))
            throw Err.E(205, "Invalid pack part name.");
        return Core.Safe(root, name);
    }
    static HttpWebResponse OpenHttps(string url, long offset = 0)
    {
        for (int redirects = 0; redirects <= 5; redirects++)
        {
            RequireHttps(url);
            ServicePointManager.SecurityProtocol |= SecurityProtocolType.Tls12;
            var rq = (HttpWebRequest)WebRequest.Create(url);
            rq.AllowAutoRedirect = false;
            rq.UserAgent = "MGSTT-Installer";
            rq.Timeout = 20000;
            rq.ReadWriteTimeout = 30000;
            if (offset > 0) rq.AddRange(offset);
            var rs = (HttpWebResponse)rq.GetResponse();
            int status = (int)rs.StatusCode;
            if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308)
            {
                string location = rs.Headers["Location"];
                rs.Dispose();
                if (string.IsNullOrEmpty(location)) throw Err.E(205, "Invalid download redirect.");
                url = new Uri(new Uri(url), location).AbsoluteUri;
                continue;
            }
            return rs;
        }
        throw Err.E(205, "Too many download redirects.");
    }

    // what a server says when it does not have a file, as opposed to a line that drops
    static bool Absent(Exception e) => (e as WebException)?.Response is HttpWebResponse r &&
                                       new[] { 401, 403, 404, 410 }.Contains((int)r.StatusCode);
    static MgsError Said(Exception e, string file) =>
        Err.E(208, Lang.F(NotThere, file, (int)((HttpWebResponse)((WebException)e).Response).StatusCode));

    static readonly string[] Known = { "version", "note", "packs", "patches", "joins" };
    public static DataManifest Load(string src)
    {
        Expected(out string name, out string sha);
        return Parse(Raw(src, name), sha);
    }
    // the manifest's bytes, as they are there
    public static byte[] Raw(string src, string name)
    {
        if (IsUrl(src)) try
            {
                using var response = OpenHttps(src + "/" + Uri.EscapeDataString(name));
                using var body = response.GetResponseStream();
                using var all = new MemoryStream();
                body.CopyTo(all);
                return all.ToArray();
            }
            catch (WebException e) when (Absent(e))
            {
                throw Said(e, name);
            }
        return File.ReadAllBytes(Path.Combine(src, name));
    }
    public static DataManifest Parse(byte[] raw, string sha)
    {
        if (sha != null)
            using (var s = Core.Sha()) if (Hex(s.ComputeHash(raw)) != sha) throw Err.E(209, Lang.S(OtherData));
        string text = Encoding.UTF8.GetString(raw).TrimStart('\uFEFF');
        // an entry this installer does not know is data it would leave out in silence: refused
        if (Core.Json.DeserializeObject(text) is Dictionary<string, object> d && d.Keys.Any(k => !Known.Contains(k)))
            throw Err.E(209, Lang.S(OtherData));
        var m = Core.Json.Deserialize<DataManifest>(text);
        if (m?.packs == null || m.patches == null) throw Err.E(205, "Manifesto de dados inválido");
        return m;
    }

    // (issue #7) the box covers, the 3D box and the side art are no longer in the installer: optional packs,
    // downloaded only when the player keeps them ticked (on by default). "caixa3d" and "arte" count as optional even
    // in a manifest written before the flag.
    public static bool WithOptional = true;
    public static bool IsOptional(Pack p) => p.optional || p.name == "caixa3d" || p.name == "arte";
    // a local pack that is not here is left out; one that is here in part is not: its missing part is told
    static bool LeftOut(Pack p, PackSource at) => p.local &&
                                                  !p.parts.Any((PackPart x) => File.Exists(SafePart(at.Local, x.file)));
    static IEnumerable<Pack> Of(DataManifest m, string region) => m.packs.Where(
        (Pack p) => (string.IsNullOrEmpty(p.region) || p.region == region) && (WithOptional || !IsOptional(p)));
    public static IEnumerable<Pack> For(DataManifest m, string region,
                                        PackSource at = null) => Of(m, region).Where((Pack p) => !LeftOut(p,
                                                                                                          at ?? Own));
    public static List<string> Without(DataManifest m, string region, PackSource at = null) =>
        m == null ? new List<string>()
                  : Of(m, region).Where((Pack p) => LeftOut(p, at ?? Own)).Select(p => p.label ?? p.name).ToList();
    // (a patch whose pack is one of those left out is left out with it)
    static bool Gone(DataManifest m, PatchFrom f,
                     PackSource at) => f.pack != null
                                       && m.packs.Any((Pack p) => p.name == f.pack &&
                                                                  (LeftOut(p, at) || !WithOptional && IsOptional(p)));
    public static long DownloadBytes(DataManifest m, string region,
                                     PackSource at = null) => For(m, region, at).Sum(p => p.parts.Sum(x => x.bytes));
    public static long UnpackedBytes(DataManifest m, string region, PackSource at = null) =>
        For(m, region, at).Sum(p => p.unpacked) +
        m.patches.Where(e => e.from.Any(f => f.region == region && !Gone(m, f, at ?? Own))).Sum(e => e.bytes) +
        (m.joins ?? new List<JoinEntry>()).Sum(j => j.prefix_bytes);

    // where the packs of an install are downloaded, next to its destination; what one that did not finish left there
    static string DownloadDir(string dest) => dest + ".baixando";
    // what was downloaded goes once the install has its name: until then a failure must not cost the download again
    internal static void DropDownloads(string dest)
    {
        string dl = DownloadDir(dest);
        try
        {
            if (Directory.Exists(dl)) Directory.Delete(dl, true);
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
    }
    public static long Downloaded(string src, DataManifest m, string region, string dest, PackSource at = null)
    {
        string dl = DownloadDir(dest);
        if (m == null || !IsUrl(src) || !Directory.Exists(dl)) return 0;
        long Has(string file, long most)
        {
            var f = new FileInfo(SafePart(dl, file));
            return f.Exists ? Math.Min(f.Length, most) : 0;
        }
        long n = 0;
        foreach (var p in For(m, region, at).Where((Pack x) => !x.local).SelectMany(x => x.parts))
            n += Math.Max(Has(p.file, p.bytes), Has(p.file + ".baixando", p.bytes));
        return n;
    }

    internal static string Hex(byte[] h) => BitConverter.ToString(h).Replace("-", "").ToLowerInvariant();
    internal static string ShaFile(string p)
    {
        using var s = Core.Sha();
        using var f =
            new FileStream(p, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 20, FileOptions.SequentialScan);
        var b = new byte[1 << 20];
        for (int n; (n = f.Read(b, 0, b.Length)) > 0;) s.TransformBlock(b, 0, n, null, 0);
        s.TransformFinalBlock(b, 0, 0);
        return Hex(s.Hash);
    }

    internal static int RetryWait = 2000;  // ms, longer each time
    // a part on disk, checked: the local copy as it is, or downloaded (resuming a partial file) into dl
    internal static string Fetch(string src, PackPart part, string dl, Progress pr, CancellationToken ct,
                                 PackSource at = null)
    {
        if (!IsUrl(src))
        {
            string p = SafePart(src, part.file);
            if (!File.Exists(p)) throw Err.E(208, Lang.F(NoPart, part.file));
            if (new FileInfo(p).Length != part.bytes || ShaFile(p) != part.sha256)
                throw Err.E(204, "Pacote local corrompido: " + part.file);
            Interlocked.Add(ref pr.Done, part.bytes);
            return p;
        }
        // (a part the player already has next to the program is not downloaded)
        string near = SafePart((at ?? Own).Local, part.file);
        if (File.Exists(near) && new FileInfo(near).Length == part.bytes && ShaFile(near) == part.sha256)
        {
            Interlocked.Add(ref pr.Done, part.bytes);
            return near;
        }
        Directory.CreateDirectory(dl);
        string dst = SafePart(dl, part.file), tmp = dst + ".baixando";
        if (File.Exists(dst) && new FileInfo(dst).Length == part.bytes && ShaFile(dst) == part.sha256)
        {
            Interlocked.Add(ref pr.Done, part.bytes);
            return dst;
        }
        File.Delete(dst);  // (kept from an install that ended badly, and not whole: a power cut)
        for (int attempt = 0;; attempt++)
        {
            ct.ThrowIfCancellationRequested();
            long have = File.Exists(tmp) ? new FileInfo(tmp).Length : 0;
            if (have > part.bytes)
            {
                File.Delete(tmp);
                have = 0;
            }
            long had = have, counted = 0;
            void Count(long bytes)
            {
                counted += bytes;
                Interlocked.Add(ref pr.Done, bytes);
            }
            try
            {
                if (have < part.bytes)
                {
                    using var rs = OpenHttps(src + "/" + Uri.EscapeDataString(part.file), have);
                    if (have > 0 && rs.StatusCode != HttpStatusCode.PartialContent)
                        have = 0;  // (no resume: from the start)
                    using var body = rs.GetResponseStream();
                    using var o = new FileStream(tmp, have > 0 ? FileMode.Append : FileMode.Create, FileAccess.Write,
                                                 FileShare.None, 1 << 20);
                    Count(have);
                    var buf = new byte[1 << 20];
                    int Read()
                    {
                        try
                        {
                            return body.Read(buf, 0, buf.Length);
                        }
                        catch (IOException e)  // (the network, not the disk: the player is told so)
                        {
                            throw new WebException(e.Message, e, WebExceptionStatus.ReceiveFailure, null);
                        }
                    }
                    for (int n; (n = Read()) > 0;)
                    {
                        ct.ThrowIfCancellationRequested();
                        o.Write(buf, 0, n);
                        Count(n);
                    }
                }
                else
                    Count(have);
                // a connection that drops ends the stream like a whole file does: what came stays, and is gone on from
                if (new FileInfo(tmp).Length < part.bytes)
                    throw new WebException("The download stopped early: " + part.file,
                                           WebExceptionStatus.ConnectionClosed);
                if (new FileInfo(tmp).Length != part.bytes || ShaFile(tmp) != part.sha256)
                {
                    File.Delete(tmp);
                    throw Err.E(205, "Download corrompido: " + part.file);
                }
                File.Move(tmp, dst);
                return dst;
            }
            catch (Exception e) when (Absent(e) && attempt > 0)  // (asked twice: the server does not have it)
            {
                Count(-counted);
                throw Said(e, part.file);
            }
            catch (Exception e) when (!(e is OperationCanceledException) && (attempt < 6 || Grew()))
            {
                Count(-counted);
                if (Grew()) attempt = 0;  // (a poor connection that still brings something is no reason to give up)
                Thread.Sleep(RetryWait * (attempt + 1));  // (the network dropped: try again from where it stopped)
            }
            bool Grew() => File.Exists(tmp) && new FileInfo(tmp).Length > had + (1 << 20);
        }
    }

    // The tools end when the installer does, however it ends. Left alone, xdelta went on filling the folder of an install
    // that was gone, and the next install found it in use.
    [StructLayout(LayoutKind.Sequential)]
    struct JobLimits
    {
        public long ProcessTime, JobTime;
        public uint Flags;
        public UIntPtr MinSet, MaxSet;
        public uint Processes;
        public UIntPtr Affinity;
        public uint Priority, Scheduling;
        public ulong ReadOps, WriteOps, OtherOps, ReadBytes, WriteBytes, OtherBytes;
        public UIntPtr ProcessMemory, JobMemory, PeakProcess, PeakJob;
    }
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
    static extern IntPtr CreateJobObjectW(IntPtr security, string name);
    [DllImport("kernel32.dll")]
    static extern bool SetInformationJobObject(IntPtr job, int kind, ref JobLimits limits, int size);
    [DllImport("kernel32.dll")]
    static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);
    static readonly IntPtr s_tools = ToolJob();
    static IntPtr ToolJob()
    {
        IntPtr job = CreateJobObjectW(IntPtr.Zero, null);
        var limits = new JobLimits { Flags = 0x2000 };  // JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE (its only handle is ours)
        if (job != IntPtr.Zero) SetInformationJobObject(job, 9, ref limits, Marshal.SizeOf(limits));
        return job;
    }

    static Process Tool(PackSource at, string exe, string args)
    {
        string path = Path.Combine(at.Tools, exe);
        if (!File.Exists(path))
            throw Err.E(
                204,
                Lang.F(
                    "Arquivo do instalador corrompido ou faltando: {0}. Extraia o zip de novo (download incompleto, ou o antivírus apagou algo).",
                    "tools\\" + exe));
        var psi = new ProcessStartInfo(path, args) { UseShellExecute = false, CreateNoWindow = true,
                                                     RedirectStandardInput = true, RedirectStandardOutput = true,
                                                     RedirectStandardError = true };
        var p = Process.Start(psi);
        if (s_tools != IntPtr.Zero) AssignProcessToJobObject(s_tools, p.Handle);
        return p;
    }

    static byte[] ReadExact(Stream s, int n)
    {
        var b = new byte[n];
        for (int o = 0; o < n;)
        {
            int k = s.Read(b, o, n - o);
            if (k <= 0) throw Err.E(205, "Pacote cortado");
            o += k;
        }
        return b;
    }
    static string ReadLine(Stream s)
    {
        var sb = new List<byte>();
        for (;;)
        {
            int c = s.ReadByte();
            if (c < 0) return sb.Count == 0 ? null : Encoding.UTF8.GetString(sb.ToArray());
            if (c == '\n') return Encoding.UTF8.GetString(sb.ToArray());
            sb.Add((byte)c);
        }
    }

    // (dados.json keeps paths relative to Data ("mods/...", "textures/...", "Config/..."), but the install
    // and its store map work on install paths ("Data\mods\..." -> "rt\s0\..."): without the prefix every file landed at
    // the install's root (mods\, textures\, Config\...) and --verify-layout missed Data\Config\gamecontrollerdb.saved.txt
    // MGSTT_PACKS_OUTSIDE_DATA=1: packs placed outside Data
    static readonly bool OldPlacement = Env.On("MGSTT_PACKS_OUTSIDE_DATA");
    internal static string DataPath(string rel) => (OldPlacement ? "" : "Data\\") + rel.Replace('/', '\\');

#if MGSTT_TESTS
    // (tests only: what is named here, a pack or "mods", comes out with one bit wrong, once)
    static readonly HashSet<string> s_flipped = new HashSet<string>();
    static bool Flip(string what)
    {
        if (!(Env.Get("MGSTT_TEST_FLIP") ?? "").Split(',').Contains(what)) return false;
        lock (s_flipped) return s_flipped.Add(what);
    }
#endif

    // What was right when it was checked can still come out wrong, once: one bit that flips on its way through the
    // computer's memory is enough, and an install moves twenty gigabytes. So it is made once more before the player is told
    // (what happened goes into the record of the times and the list of ignored errors).
    static void Twice(string what, Progress pr, CancellationToken ct, Action<bool> make)
    {
        try
        {
            make(false);
        }
        catch (MgsError e) when (e.Code == 205 && !ct.IsCancellationRequested)
        {
            Err.Ignore(e);
            pr.Note(what + ": came out wrong, made again (" + e.Message + ")", 0, 0);
            make(true);
        }
    }

    // every file the data may put in the installation
    public static IEnumerable<string> Paths(DataManifest m) =>
        m == null ? new string[0]
                  : m.packs.Where(k => k.files != null)
                        .SelectMany(k => k.files.Select(f => f.path))
                        .Concat(m.patches.Select(p => p.path))
                        .Concat((m.joins ?? new List<JoinEntry>()).Select(j => j.path));

    // the parts in order through zstd: each file to its place (Data paths into the install's store), checked
    static void Unpack(Pack pack, List<string> parts, string stage, string patchDir, Progress pr, CancellationToken ct,
                       bool plain, PackSource at)
    {
        var want = pack.files.ToDictionary(f => f.path, f => f, StringComparer.Ordinal);
        // codec "none": the parts are the RKPK1 stream itself (the art pack: PNG, compressed already)
        if (pack.codec == "none")
        {
            using var whole = new PartsStream(parts);
            ReadEntries(pack, new BufferedStream(whole, 1 << 20), want, stage, patchDir, pr, ct);
            return;
        }
        if (pack.codec == "xz" && !plain)  // (its blocks side by side, one core each: XzStream.cs)
        {
            using var several = XzStream.Open(new PartsStream(parts), at.Tools);
            if (several != null)
            {
                try
                {
                    ReadEntries(pack, new BufferedStream(several, 1 << 20), want, stage, patchDir, pr, ct);
                }
                catch (InvalidDataException e)
                {
                    throw Err.E(205, "Falha ao descompactar " + pack.name + ": " + e.Message);
                }
                return;
            }
        }
        using var z = pack.codec == "xz" ? Tool(at, "xzdec.exe", "-q") : Tool(at, "zstd.exe", "-d -q -c --long=31");
        var feeder = new Thread(() =>
                                {
                                    try
                                    {
                                        var buf = new byte[1 << 20];
                                        foreach (string p in parts) using (var f = File.OpenRead(p))
                                            {
                                                int n;
                                                while ((n = f.Read(buf, 0, buf.Length)) > 0)
                                                    z.StandardInput.BaseStream.Write(buf, 0, n);
                                            }
                                    }
                                    catch (Exception ignored)
                                    {
                                        Err.Ignore(ignored);
                                    }
                                    finally
                                    {
                                        try
                                        {
                                            z.StandardInput.Close();
                                        }
                                        catch (Exception ignored)
                                        {
                                            Err.Ignore(ignored);
                                        }
                                    }
                                }) { IsBackground = true };
        feeder.Start();
        ReadEntries(pack, new BufferedStream(z.StandardOutput.BaseStream, 1 << 20), want, stage, patchDir, pr, ct);
        z.WaitForExit();
        if (z.ExitCode != 0)
            throw Err.E(205, "Falha ao descompactar " + pack.name + ": " + z.StandardError.ReadToEnd().Trim());
    }

    // the parts read one after another as one stream
    sealed class PartsStream : ForwardStream
    {
        readonly List<string> paths;
        int next;
        FileStream cur;
        public PartsStream(List<string> parts) { paths = parts; }
        public override int Read(byte[] buffer, int offset, int count)
        {
            for (;;)
            {
                if (cur == null)
                {
                    if (next >= paths.Count) return 0;
                    cur = File.OpenRead(paths[next++]);
                }
                int n = cur.Read(buffer, offset, count);
                if (n > 0) return n;
                cur.Dispose();
                cur = null;
            }
        }
        protected override void Dispose(bool disposing)
        {
            if (disposing) cur?.Dispose();
            base.Dispose(disposing);
        }
    }

    static void ReadEntries(Pack pack, Stream outp, Dictionary<string, PackFile> want, string stage, string patchDir,
                            Progress pr, CancellationToken ct)
    {
        long counted = 0;
        try
        {
            Entries(pack, outp, want, stage, patchDir, pr, ct, ref counted);
        }
        catch
        {
            Interlocked.Add(ref pr.Done, -counted);  // (it may be opened again: the bar counts it once)
            throw;
        }
    }

    // an RKPK1 stream: each entry to its place (Data paths into the install's store), checked
    static void Entries(Pack pack, Stream outp, Dictionary<string, PackFile> want, string stage, string patchDir,
                        Progress pr, CancellationToken ct, ref long counted)
    {
        if (ReadLine(outp) != "RKPK1") throw Err.E(205, "Pacote inválido: " + pack.name);
        int seen = 0;
        var received = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var json = new System.Web.Script.Serialization.JavaScriptSerializer();  // (its own: packs open side by side)
        var copy = new byte[1 << 20];
        for (string line; (line = ReadLine(outp)) != null;)
        {
            ct.ThrowIfCancellationRequested();
            var h = json.Deserialize<Dictionary<string, object>>(line);
            string rel = (string)h["p"];
            long n = Convert.ToInt64(h["n"]);
            bool isPatch = rel.StartsWith("patch/", StringComparison.Ordinal);
            if (n < 0 || (!isPatch && (!want.TryGetValue(rel, out var expected) || n != expected.bytes)))
                throw Err.E(205, "Invalid package entry size: " + rel);
            if (!received.Add(rel)) throw Err.E(205, "Duplicate package entry: " + rel);
            string dst = isPatch ? Core.Safe(patchDir, rel.Substring(6).Replace('/', '\\'))
                                 : Core.Safe(stage, Core.StorePath(DataPath(rel)));
            Directory.CreateDirectory(Path.GetDirectoryName(dst));
            using (var sha = Core.Sha()) using (
                var o = new FileStream(dst, FileMode.Create, FileAccess.Write, FileShare.None, 1 << 20))
            {
                for (long left = n; left > 0;)
                {
                    int k = outp.Read(copy, 0, (int)Math.Min(copy.Length, left));
                    if (k <= 0) throw Err.E(205, "Pacote cortado: " + pack.name);
#if MGSTT_TESTS
                    if (!isPatch && Flip(pack.name)) copy[k / 2] ^= 4;
#endif
                    sha.TransformBlock(copy, 0, k, null, 0);
                    o.Write(copy, 0, k);
                    left -= k;
                    counted += k;
                    Interlocked.Add(ref pr.Done, k);
                }
                sha.TransformFinalBlock(copy, 0, 0);
                if (!isPatch)
                {
                    if (!want.TryGetValue(rel, out var f) || f.sha256 != Hex(sha.Hash))
                        throw Err.E(205, "Arquivo corrompido no pacote " + pack.name + ": " + rel);
                    seen++;
                }
            }
        }
        if (seen != want.Count) throw Err.E(205, "Pacote incompleto: " + pack.name);
    }

    // a file of a GameCube disc image, by its path in the disc's file table
    internal static void ExtractFromDisc(string iso, string rel, string dst)
    {
        using var f = new FileStream(iso, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 20);
        uint U32(long at)
        {
            f.Position = at;
            var b = ReadExact(f, 4);
            return (uint)(b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3]);
        }
        if (rel == "main.dol")  // (the game's own program: its place is in the disc's header, not in the file table)
        {
            long at = U32(0x420), len = 0x100;
            for (int i = 0; i < 18; i++) len = Math.Max(len, (long)U32(at + i * 4) + U32(at + 0x90 + i * 4));
            if (at == 0 || len > 16 << 20 || at + len > f.Length)
                throw Err.E(108, "Arquivo do disco não encontrado: " + rel);
            f.Position = at;
            File.WriteAllBytes(dst, ReadExact(f, (int)len));
            return;
        }
        long fo = U32(0x424), fsz = U32(0x428);
        f.Position = fo;
        var fst = ReadExact(f, (int)fsz);
        uint R(int at) => (uint)(fst[at] << 24 | fst[at + 1] << 16 | fst[at + 2] << 8 | fst[at + 3]);
        int count = (int)R(8), names = count * 12;
        string Name(int i)
        {
            int o = names + (int)(R(i * 12) & 0xFFFFFF), e = Array.IndexOf(fst, (byte)0, o);
            return Encoding.ASCII.GetString(fst, o, e - o);
        }
        string target = rel.ToLowerInvariant();
        long off = -1, size = 0;
        void Walk(int start, int end, string prefix)
        {
            for (int i = start; i < end && off < 0;)
            {
                string nm = prefix + Name(i);
                if (fst[i * 12] != 0)
                {
                    int next = (int)R(i * 12 + 8);
                    Walk(i + 1, next, nm + "/");
                    i = next;
                }
                else
                {
                    if (nm.ToLowerInvariant() == target)
                    {
                        off = R(i * 12 + 4);
                        size = R(i * 12 + 8);
                    }
                    i++;
                }
            }
        }
        Walk(1, count, "");
        if (off < 0) throw Err.E(108, "Arquivo do disco não encontrado: " + rel);
        f.Position = off;
        using var o = new FileStream(dst, FileMode.Create, FileAccess.Write);
        var buf = new byte[1 << 20];
        for (long left = size; left > 0;)
        {
            int k = f.Read(buf, 0, (int)Math.Min(buf.Length, left));
            if (k <= 0) throw Err.E(107, "Disco cortado");
            o.Write(buf, 0, k);
            left -= k;
        }
    }

    // the mods made from the player's own disc files
    // (several at once on an SSD: each is one process on one core; the disc file they start from is taken out once)
    static List<FileEntry> ApplyPatches(DataManifest m, string region, string stage, string patchDir, Progress pr,
                                        int lanes, CancellationTokenSource stop, PackSource at)
    {
        var ct = stop.Token;
        var made = new ConcurrentBag<FileEntry>();
        string work = Path.Combine(patchDir, "_base");
        Directory.CreateDirectory(work);
        var bases = new ConcurrentDictionary<string, Lazy<string>>();
        var todo =
            m.patches.Select(e => new { e, f = e.from.FirstOrDefault(x => x.region == region) })
                .Where(x => x.f != null && !Gone(m, x.f, at))
                .OrderByDescending(x => lanes > 1 ? x.e.bytes : 0)  // (the longest first; one at a time, as listed)
                .ToList();
        int next = 0;
        void One(PatchEntry e, PatchFrom f)
        {
            ct.ThrowIfCancellationRequested();
            string basePath =
                bases
                    .GetOrAdd(f.disc + ":" + f.@base,
                              _ => new Lazy<string>(
                                  () =>
                                  {
                                      string p = Path.Combine(work, "b" + Interlocked.Increment(ref next));
                                      ExtractFromDisc(at.Disc?.Invoke(f.disc) ??
                                                          Core.Safe(stage, "Discs\\Disc " + f.disc + ".iso"),
                                                      f.@base, p);
                                      if (ShaFile(p) != f.base_sha256)
                                          throw Err.E(114,
                                                      Lang.F("O arquivo {0} do seu disco não é o esperado", f.@base));
                                      return p;
                                  }))
                    .Value;
            string dst = Core.Safe(stage, Core.StorePath(DataPath(e.path)));
            Directory.CreateDirectory(Path.GetDirectoryName(dst));
            string patch = Core.Safe(patchDir, f.patch.Substring(6).Replace('/', '\\'));
            var clock = Stopwatch.StartNew();
            Twice("    " + e.path, pr, ct,
                  again =>
                  {
                      using (var x = Tool(at, "xdelta.exe", $"-d -f -s \"{basePath}\" \"{patch}\" \"{dst}\""))
                      {
                          x.StandardInput.Close();
                          string err = x.StandardError.ReadToEnd();
                          x.WaitForExit();
                          if (x.ExitCode != 0) throw Err.E(205, "Falha ao montar " + e.path + ": " + err.Trim());
                      }
#if MGSTT_TESTS
                      if (Flip("mods")) File.WriteAllText(dst, "");
#endif
                      if (new FileInfo(dst).Length != e.bytes || ShaFile(dst) != e.sha256)
                          throw Err.E(205, "Montagem conferida falhou: " + e.path);
                  });
            pr.Note("    " + e.path, e.bytes, clock.Elapsed.TotalSeconds);
            Interlocked.Add(ref pr.Done, e.bytes);
            made.Add(new FileEntry { path = DataPath(e.path), sha256 = e.sha256, region = region, bytes = e.bytes });
        }
        Lanes(lanes, todo.Select(x => (Action)(() => One(x.e, x.f))), stop);
        return made.ToList();
    }

    // Jobs in their order, so many at once. One that fails stops the others (they look at the same stop as they go; all
    // have ended, their files closed, before anybody deletes them), and its reason is the one that goes up.
    internal static void Lanes(int count, IEnumerable<Action> jobs, CancellationTokenSource stop)
    {
        var queue = new ConcurrentQueue<Action>(jobs);
        void Run()
        {
            while (!stop.IsCancellationRequested && queue.TryDequeue(out var job)) try
                {
                    job();
                }
                catch
                {
                    stop.Cancel();
                    throw;
                }
        }
        var lanes = Enumerable.Range(0, Math.Max(1, Math.Min(count, queue.Count)))
                        .Select(
                            _ => Task.Factory.StartNew(Run, CancellationToken.None, TaskCreationOptions.LongRunning,
                                                       TaskScheduler.Default))
                        .ToArray();
        try
        {
            Task.WaitAll(lanes);
        }
        catch (AggregateException e)
        {
            var all = e.Flatten().InnerExceptions;
            System.Runtime.ExceptionServices.ExceptionDispatchInfo
                .Capture(all.FirstOrDefault(x => !(x is OperationCanceledException)) ?? all[0])
                .Throw();
        }
        stop.Token.ThrowIfCancellationRequested();
    }

    // files rebuilt from one already placed (its start) + a tail from a pack, checked; the tail goes away
    static void ApplyJoins(DataManifest m, string stage, List<FileEntry> placed, Progress pr, CancellationToken ct)
    {
        foreach (var j in m.joins ?? new List<JoinEntry>())
        {
            ct.ThrowIfCancellationRequested();
            string tail = Core.Safe(stage, Core.StorePath(DataPath(j.tail)));
            if (!File.Exists(tail)) continue;  // (not in this edition's packs)
            string pre = Core.Safe(stage, Core.StorePath(DataPath(j.prefix)));
            string dst = Core.Safe(stage, Core.StorePath(DataPath(j.path)));
            if (!File.Exists(pre) || new FileInfo(pre).Length < j.prefix_bytes)
                throw Err.E(114, "Falta o arquivo base para montar " + j.path);
            Directory.CreateDirectory(Path.GetDirectoryName(dst));
            using (var sha = Core.Sha()) using (
                var o = new FileStream(dst, FileMode.Create, FileAccess.Write, FileShare.None, 1 << 20))
            {
                var buf = new byte[1 << 20];
                void Copy(string src, long count)
                {
                    using var i = new FileStream(src, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 20);
                    for (long left = count; left > 0;)
                    {
                        int k = i.Read(buf, 0, (int)Math.Min(buf.Length, left));
                        if (k <= 0) throw Err.E(107, "Arquivo cortado ao montar " + j.path);
                        sha.TransformBlock(buf, 0, k, null, 0);
                        o.Write(buf, 0, k);
                        left -= k;
                        Interlocked.Add(ref pr.Done, k);
                    }
                }
                Copy(pre, j.prefix_bytes);
                Copy(tail, new FileInfo(tail).Length);
                sha.TransformFinalBlock(buf, 0, 0);
                if (o.Length != j.bytes || Hex(sha.Hash) != j.sha256)
                    throw Err.E(205, "Montagem conferida falhou: " + j.path);
            }
            File.Delete(tail);
            string tailRel = DataPath(j.tail);
            placed.RemoveAll(f => string.Equals(f.path, tailRel, StringComparison.OrdinalIgnoreCase));
            placed.Add(new FileEntry { path = DataPath(j.path), sha256 = j.sha256, region = "", bytes = j.bytes });
        }
    }

    // everything for one edition into the stage folder (its discs already there); the files it placed, for the record
    public static List<FileEntry> Install(string src, DataManifest m, string region, string stage, Progress pr,
                                          CancellationToken cancel, PackSource from = null)
    {
        from = from ?? Own;
        using var stop = CancellationTokenSource.CreateLinkedTokenSource(cancel);
        var ct = stop.Token;
        // (downloads outside the stage folder, and all of them until the end: an install that is cancelled, fails or is ended
        // from outside keeps them, and the next one downloads only the rest. The room for them was asked for at the start)
        int cut = stage.LastIndexOf(".stage-", StringComparison.Ordinal);
        string dl = DownloadDir(cut > 0 ? stage.Substring(0, cut) : stage), patchDir = Path.Combine(stage, "_patches");
        var placed = new List<FileEntry>();
        // What can go on at the same time, and only on a disk that does not seek: the packs (each is one process that
        // unpacks and this one that checks and writes), and the mods made from the discs as soon as their own pack is
        // open. On a hard disk one thing after another, as always; a download may go on there while the pack before opens.
        bool seeks = Core.Seeks(stage);
        int lanes = seeks ? (IsUrl(src) ? 2 : 1) : Math.Max(1, Math.Min(3, Environment.ProcessorCount / 2));
        bool early = !seeks && lanes > 1;  // (the mods from the discs while the other packs open)
        bool Patches(Pack p) => p.name.StartsWith("patch-");
        var packs = For(m, region, from).ToList();
        // (the patch pack last when one at a time; else first, then the packs that take longest)
        packs = !early ? packs.OrderBy(p => Patches(p) ? 1 : 0).ToList()
                       : packs.OrderByDescending(p => Patches(p))
                             .ThenByDescending(p => p.codec == "xz")
                             .ThenByDescending(p => p.unpacked)
                             .ToList();
        int toOpen = packs.Count(Patches);  // (the mods are made when the last of the patch packs is open)
        void Mods()
        {
            pr.Phase = "Montando os mods a partir dos seus discos";
            var clock = Stopwatch.StartNew();
            // (each is one process on one core: more of them than of the packs, which use several each)
            var made = ApplyPatches(
                m, region, stage, patchDir, pr,
                seeks || lanes == 1 ? 1 : Math.Max(lanes, Math.Min(6, Environment.ProcessorCount / 2)), stop, from);
            lock (placed) placed.AddRange(made);
            pr.Note("  mods made from the discs", made.Sum(f => f.bytes), clock.Elapsed.TotalSeconds);
        }
        void One(Pack pack)
        {
            string at = pack.local ? from.Local : src;
            pr.Phase = (IsUrl(at) ? "Baixando " : "Lendo ") + "o pacote " + pack.name;
            var clock = Stopwatch.StartNew();
            var parts = pack.parts.Select(p => Fetch(at, p, dl, pr, ct, from)).ToList();
            pr.Note("  pack " + pack.name + (IsUrl(at) ? ": downloaded" : ": checked"), pack.parts.Sum(p => p.bytes),
                    clock.Elapsed.TotalSeconds);
            pr.Phase = "Descompactando " + pack.name;
            clock.Restart();
            Twice("  pack " + pack.name, pr, ct,
                  again =>
                  {
                      // (the second time its parts are checked again, and it is opened one block at a time)
                      if (again) parts = pack.parts.Select(p => Fetch(at, p, dl, new Progress(), ct, from)).ToList();
                      Unpack(pack, parts, stage, patchDir, pr, ct, again, from);
                  });
            pr.Note("  pack " + pack.name + ": unpacked", pack.unpacked, clock.Elapsed.TotalSeconds);
            lock (placed) foreach (var f in pack.files)
                placed.Add(new FileEntry { path = DataPath(f.path), sha256 = f.sha256, region = pack.region ?? "",
                                           bytes = f.bytes });
            if (early && Patches(pack) && Interlocked.Decrement(ref toOpen) == 0) Mods();
        }
        try
        {
            Lanes(lanes, packs.Select(p => (Action)(() => One(p))), stop);
            if (!early || !packs.Any(Patches)) Mods();
            pr.Phase = "Montando as cenas a 60 quadros";
            ApplyJoins(m, stage, placed, pr, ct);
        }
        finally
        {
            try
            {
                if (Directory.Exists(patchDir)) Directory.Delete(patchDir, true);
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
        }
        placed.Sort((a, b) => string.CompareOrdinal(a.path, b.path));  // (the same record whatever finished first)
        return placed;
    }
}
