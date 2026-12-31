// MGSTT 2.1 - updates from the project's GitHub: fast, verified, and never applied while the game runs.
//
// How a release is published (Rickubik/Rickubik-TwinSnakes-PC, Releases): a tag vX.Y.Z with an asset named
// mgstt-update.json:
//   { "version": "2.1.3", "notes": "release notes",
//     "files": [ { "path": "MGSTT.exe", "bytes": 123, "sha256": "...", "url": "https://github.com/.../MGSTT.exe" },
//                { "path": "bin/mgstt_GGSPA4.dll", "region": "PAL", ... } ] }
// "region" (USA / PAL / JAP / KO) limits a file to that edition's installations; no region = every installation.
// "filesNoAvx2", a list of its own beside "files", has the same for a processor without AVX2 only: the edition's module
// compiled for any x86-64 (bin/mgstt_<id>_base.dll, which bin/MGSTT.exe loads there). Launchers before it ignore it. On
// such a processor the module is offered at once when it is not there, even with the latest version installed.
// Paths are inside the installation (Core.Safe refuses anything outside). Only https URLs on GitHub's hosts are taken.
//
// What the launcher does: at most every 6 hours, in the background (never blocking the window), it reads the latest
// release; if its version is newer than update\installed.json's, the launcher offers it. Applying: the game must be
// closed; every file is downloaded to update\staging and checked (size + SHA-256) BEFORE anything is touched (a dropped
// connection is tried again and goes on from where it stopped, also in a later try of the same version); then each
// current file goes to update\backup and the new one takes its place (the running launcher is renamed, which Windows
// allows); the installation is checked again (Core.VerifyLayout); any failure puts every file back from the backup.
// Only then update\installed.json gets the new version and the launcher restarts itself. While files change places,
// update\recovery-required has their list: whatever ends it there, the next start finishes it or puts all back (Recover).
// The game's content (mods, voices, textures) is not in this list: ContentUpdater.cs brings it, from the descriptor and with
// the tools that come here as files like any other (Data\Config\content.json, bin\tools).
// MGSTT_UPDATE=0: no check; MGSTT_UPDATE_URL=<manifest url>: another manifest (tests).
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Net;
using System.Security.Cryptography;
using System.Text;
using System.Threading.Tasks;

class UpdateFile
{
    public string path { get; set; }
    public long bytes { get; set; }
    public string sha256 { get; set; }
    public string url { get; set; }
    public string region { get; set; }
}
class UpdateManifest
{
    public string version { get; set; }
    public string notes { get; set; }
    public List<UpdateFile> files { get; set; }
    public List<UpdateFile> filesNoAvx2 { get; set; }
}
class UpdateState
{
    public string version { get; set; }
    public string checkedAt { get; set; }
}

static class Updater
{
    const string Repo = "Rickubik/Rickubik-TwinSnakes-PC";
    const string Asset = "mgstt-update.json";
    public const string CurrentVersion = "2.1.17";  // (the version this launcher was built as; installed.json wins)
    // "2.1.17 (0123456789)": with the commit build.ps1 made it from; the version alone in the tests' own builds
    public static string Build =>
        ((System.Reflection.AssemblyInformationalVersionAttribute)Attribute.GetCustomAttribute(
             typeof(Updater).Assembly, typeof(System.Reflection.AssemblyInformationalVersionAttribute)))
            ?.InformationalVersion ??
        CurrentVersion;

    public static bool Enabled => Env.Get("MGSTT_UPDATE") != "0";

    [System.Runtime.InteropServices.DllImport("kernel32.dll")]
    static extern bool IsProcessorFeaturePresent(uint feature);
    // (40: PF_AVX2_INSTRUCTIONS_AVAILABLE; MGSTT_NO_AVX2=1: as on a processor without it, for tests)
    static readonly string[] PlayersOwn = { "Profile/", "Discs/", "update/" };

    public static bool NoAvx2 => Env.On("MGSTT_NO_AVX2") || !IsProcessorFeaturePresent(40);
    public static bool LacksCpuModule(string root)
    {
        if (!NoAvx2 || root == null) return false;
        string bin = Core.Placed(root, "bin");
        return Directory.Exists(bin) && Directory.GetFiles(bin, "mgstt_*_base.dll").Length == 0;
    }
    static List<UpdateFile> FilesFor(UpdateManifest m, Installed inst) =>
        (NoAvx2 && m.filesNoAvx2 != null ? m.files.Concat(m.filesNoAvx2) : m.files)
            .Where(f => string.IsNullOrEmpty(f.region) ||
                        string.Equals(f.region, inst.region, StringComparison.OrdinalIgnoreCase))
            .ToList();

    // a file of the version installed that is not there any more (an antivirus took it): offered again
    static bool Lost(string root, UpdateManifest m) =>
        FilesFor(m, Core.VerifyLayout(root)).Any(f => !File.Exists(Core.Placed(root, f.path)));

    static string Dir(string root) => Path.Combine(root, "update");
    static string StatePath(string root) => Path.Combine(Dir(root), "installed.json");

    public static string InstalledVersion(string root)
    {
        try
        {
            var s = Core.Read<UpdateState>(StatePath(root));
            if (!string.IsNullOrEmpty(s.version)) return s.version;
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
        return CurrentVersion;
    }

    static void SaveState(string root, string version, bool checkedNow)
    {
        Directory.CreateDirectory(Dir(root));
        UpdateState s;
        try
        {
            s = Core.Read<UpdateState>(StatePath(root));
        }
        catch
        {
            s = new UpdateState();
        }
        if (version != null) s.version = version;
        if (checkedNow) s.checkedAt = DateTime.UtcNow.ToString("o");
        string path = StatePath(root), temp = path + ".tmp-" + Guid.NewGuid().ToString("N");
        File.WriteAllText(temp, Core.Json.Serialize(s), new UTF8Encoding(false));
        try
        {
            if (File.Exists(path))
                File.Replace(temp, path, null);
            else
                File.Move(temp, path);
        }
        finally
        {
            if (File.Exists(temp)) File.Delete(temp);
        }
    }

    static bool DueForCheck(string root)
    {
        try
        {
            var s = Core.Read<UpdateState>(StatePath(root));
            if (DateTime.TryParse(s.checkedAt, null, System.Globalization.DateTimeStyles.RoundtripKind, out var t))
                return DateTime.UtcNow - t > TimeSpan.FromHours(6);
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
        return true;
    }

    public static int Compare(string a, string b)
    {
        int[] Parse(string v) =>
            (v ?? "0").TrimStart('v', 'V').Split('.', '-').Select(x => int.TryParse(x, out var n) ? n : 0).ToArray();
        var x = Parse(a);
        var y = Parse(b);
        for (int i = 0; i < Math.Max(x.Length, y.Length); i++)
        {
            int p = i < x.Length ? x[i] : 0, q = i < y.Length ? y[i] : 0;
            if (p != q) return p.CompareTo(q);
        }
        return 0;
    }

    static bool TrustedUrl(string url)
    {
        if (!Uri.TryCreate(url, UriKind.Absolute, out var u)) return false;
#if MGSTT_TESTS
        // (tests only: tests/run-launcher.ps1 compiles with MGSTT_TESTS; a release build has no such way around HTTPS)
        if ((u.Scheme == Uri.UriSchemeFile || u.Scheme == Uri.UriSchemeHttp && u.IsLoopback) &&
            Env.On("MGSTT_UPDATE_ALLOW_FILE"))
            return true;
#endif
        if (u.Scheme != Uri.UriSchemeHttps) return false;
        string h = u.Host.ToLowerInvariant();
        return h == "github.com" || h == "api.github.com" || h == "objects.githubusercontent.com" ||
               h == "raw.githubusercontent.com" || h == "release-assets.githubusercontent.com";
    }

    static WebRequest Request(string url, string accept, long from = 0)
    {
        ServicePointManager.SecurityProtocol |= SecurityProtocolType.Tls12;
#if MGSTT_TESTS
        if (url.StartsWith("file:", StringComparison.OrdinalIgnoreCase)) return WebRequest.Create(url);
#endif
        var r = (HttpWebRequest)WebRequest.Create(url);
        r.UserAgent = "MGSTT-Launcher";  // (a generic client name: nothing about the user)
        r.Accept = accept;
        r.Timeout = 8000;
        r.ReadWriteTimeout = 15000;
        if (from > 0)
            r.AddRange(from);
        else
            r.AutomaticDecompression = DecompressionMethods.GZip | DecompressionMethods.Deflate;
        return r;
    }

    const int Tries = 6;  // in a row without a byte more
    public static int RetryWait = 1000;  // ms, longer each time

    // One file into staging, whole and checked. What an earlier try left there is used; false: it arrived different.
    static bool Fetch(UpdateFile f, string staged, Action<long> got)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(staged));
        string want = f.sha256.ToLowerInvariant();
        bool again = false;
        for (int idle = 0;;)
        {
            long have = File.Exists(staged) ? new FileInfo(staged).Length : 0;
            if (have >= f.bytes)
            {
                if (have == f.bytes && Sha256(staged) == want) return true;
                File.Delete(staged);
                if (again) return false;
                again = true;  // (once more from the start: what was left there may have been another file's)
                continue;
            }
            long at = have;
            try
            {
                using (var resp = Request(f.url, "application/octet-stream", have).GetResponse())
                {
                    if (have > 0 && (resp as HttpWebResponse)?.StatusCode != HttpStatusCode.PartialContent)
                        at = have = 0;  // (no resume: from the start)
                    using (var input = resp.GetResponseStream()) using (
                        var output =
                            new FileStream(staged, have > 0 ? FileMode.Append : FileMode.Create, FileAccess.Write))
                    {
                        var buf = new byte[1 << 18];
                        int n;
                        while (at <= f.bytes && (n = input.Read(buf, 0, buf.Length)) > 0)
                        {
                            output.Write(buf, 0, n);
                            at += n;
                            got(at);
                        }
                    }
                }
                if (at < f.bytes) throw new WebException("", WebExceptionStatus.ConnectionClosed);
            }
            catch (Exception e) when (e is WebException || e is IOException && !(e is MgsError))
            {
                if (File.Exists(staged) && e is IOException && Err.CodeOf(e) >= 900 && DiskProblem(e)) throw;
                idle = at > have ? 0 : idle + 1;
                if (idle >= Tries)
                    throw e as WebException ?? new WebException(e.Message, WebExceptionStatus.ConnectionClosed);
                System.Threading.Thread.Sleep(RetryWait * (idle + 1));
            }
        }
    }
    // a full disk or a file in use is not the network: told as it is, at once
    static bool DiskProblem(Exception e)
    {
        int code = e.HResult & 0xFFFF;
        return (e.HResult >> 16 & 0x1FFF) == 7 && (code == 112 || code == 39 || code == 32 || code == 33 || code == 5);
    }

    static string GetText(string url, string accept)
    {
        if (!TrustedUrl(url)) throw Err.E(401, "endereço não confiável");
        using (var resp = Request(url, accept).GetResponse()) using (
            var sr = new StreamReader(resp.GetResponseStream(), Encoding.UTF8)) return sr.ReadToEnd();
    }

    // The newer release's manifest, or null (no release, no network, the repository private, not newer...): never throws.
    public static Task<UpdateManifest> CheckAsync(string root, bool force = false) => Task.Run(
        () =>
        {
            try
            {
                if (!Enabled || root == null || (!force && !DueForCheck(root) && !LacksCpuModule(root))) return null;
                string manifestUrl = Env.Get("MGSTT_UPDATE_URL");
                if (string.IsNullOrEmpty(manifestUrl))
                {
                    var rel = Core.Json.Deserialize<Dictionary<string, object>>(GetText(
                        "https://api.github.com/repos/" + Repo + "/releases/latest", "application/vnd.github+json"));
                    if (rel.TryGetValue("assets", out var a) && a is System.Collections.ArrayList list)
                        foreach (Dictionary<string, object> asset in list)
                            if ((asset["name"] as string) == Asset)
                                manifestUrl = asset["browser_download_url"] as string;
                }
                SaveState(root, null, true);
                if (string.IsNullOrEmpty(manifestUrl)) return null;
                var m = Core.Json.Deserialize<UpdateManifest>(GetText(manifestUrl, "application/octet-stream"));
                if (m?.files == null) return null;
                int newer = Compare(m.version, InstalledVersion(root));
                return newer > 0 || newer == 0 && (m.filesNoAvx2?.Count > 0 && LacksCpuModule(root) || Lost(root, m))
                           ? m
                           : null;
            }
            catch
            {
                return null;
            }
        });

    static string Sha256(string path)
    {
        using (var s = File.OpenRead(path)) using (var sha = SHA256.Create()) return BitConverter
            .ToString(sha.ComputeHash(s))
            .Replace("-", "")
            .ToLowerInvariant();
    }

    static string Marker(string root) => Path.Combine(Dir(root), "recovery-required");

    // Every file of the list as it was: the new one back to staging, for the next try, and the old one in its place.
    // false: one is in use, or cannot be written
    static bool PutBack(string root, IEnumerable<string> paths)
    {
        bool all = true;
        foreach (string p in paths.Reverse())
        {
            try
            {
                string target = Core.Placed(root, p), saved = Core.Safe(Path.Combine(Dir(root), "backup"), p),
                       staged = Core.Safe(Path.Combine(Dir(root), "staging"), p);
                if (File.Exists(target) && !File.Exists(staged))
                {
                    Directory.CreateDirectory(Path.GetDirectoryName(staged));
                    File.Move(target, staged);
                }
                if (File.Exists(saved) && !File.Exists(target)) File.Move(saved, target);
            }
            catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
            {
                Err.Ignore(e);
                all = false;
            }
        }
        return all;
    }

    // An update that was ended while its files changed places (the power, the launcher closed by force): all of them had
    // arrived and been checked, so either every one is in its place, and only the version is missing, or all go back.
    // false: it could not (a file in use, or another launcher is at it), and the marker stays for the next start.
    public static bool Recover(string root)
    {
        if (!File.Exists(Marker(root))) return true;
        try
        {
            string text;
            using (var held = new FileStream(Marker(root), FileMode.Open, FileAccess.ReadWrite, FileShare.None)) using (
                var reader = new StreamReader(held, Encoding.UTF8)) text = reader.ReadToEnd();
            string staging = Path.Combine(Dir(root), "staging"), backup = Path.Combine(Dir(root), "backup"),
                   of = Path.Combine(Dir(root), "staging-version");
            string[] In(string d) => Directory.Exists(d) ? Directory.GetFiles(d, "*", SearchOption.AllDirectories)
                                                               .Select(f => f.Substring(d.Length + 1))
                                                               .ToArray()
                                                         : new string[0];
            // (a launcher up to 2.1.14 left no list: what it had moved is what the backup has)
            string[] paths = text.StartsWith("[") ? Core.Json.Deserialize<string[]>(text) : In(backup);
            bool whole =
                File.Exists(of) && In(staging).Length == 0 && paths.All(p => File.Exists(Core.Placed(root, p)));
            if (whole)
            {
                try
                {
                    Core.VerifyLayout(root);
                    SaveState(root, File.ReadAllText(of), false);
                }
                catch (Exception e)
                {
                    Err.Ignore(e);
                    whole = false;
                }
            }
            if (!whole && !PutBack(root, paths)) return false;
            File.Delete(Marker(root));
            return true;
        }
        catch (Exception e)
        {
            Err.Ignore(e);
            return false;
        }
    }

    // Downloads, checks and puts in place every file of the manifest for this installation; rolls everything back on
    // any failure. progress: (0..1, text). Returns null when done, or the reason it was undone.
    public static string Apply(string root, Installed inst, UpdateManifest m, Action<double, string> progress)
    {
        string dir = Dir(root), staging = Path.Combine(dir, "staging"), backup = Path.Combine(dir, "backup");
        string stuck = Lang.S(
            "A atualização anterior parou no meio e um arquivo está em uso ou protegido. Feche o jogo e abra o launcher de novo.");
        if (!Recover(root)) return stuck;
        var files = FilesFor(m, inst);
        if (files.Count == 0)
        {
            SaveState(root, m.version, false);
            return null;
        }
        try
        {
            // what an earlier try of this same version downloaded stays
            string of = Path.Combine(dir, "staging-version");
            if (Directory.Exists(staging) && !(File.Exists(of) && File.ReadAllText(of) == m.version))
                Directory.Delete(staging, true);
            Directory.CreateDirectory(staging);
            File.WriteAllText(of, m.version);
            long total = Math.Max(1, files.Sum(f => f.bytes)), done = 0;
            // the player's own folders are not the update's to write in, whatever a list says
            string own =
                files.Select(f => f.path.Replace('\\', '/'))
                    .FirstOrDefault(p => PlayersOwn.Any(d => p.StartsWith(d, StringComparison.OrdinalIgnoreCase)));
            if (own != null) return Lang.F("atualização recusada: a lista pede para mudar um arquivo seu ({0})", own);
            // 1) everything downloaded and checked first: nothing installed is touched yet
            foreach (var f in files)
            {
                string target = Core.Placed(root, f.path), staged = Core.Safe(staging, f.path);
                if (!TrustedUrl(f.url) || string.IsNullOrEmpty(f.sha256))
                    return Lang.F("atualização recusada: arquivo sem endereço do GitHub ou sem SHA-256 ({0})", f.path);
                if (File.Exists(target) && new FileInfo(target).Length == f.bytes &&
                    Sha256(target) == f.sha256.ToLowerInvariant())
                {
                    done += f.bytes;
                    continue;
                }
                long before = done;
                if (!Fetch(f, staged, at => progress?.Invoke(0.9 * (before + at) / total, "Baixando " + f.path)))
                    return Lang.F("atualização desfeita: {0} chegou diferente do esperado (tamanho ou SHA-256)",
                                  f.path);
                done += f.bytes;
            }
            // 2) swap: the current file to the backup, the new one in its place (a running exe can be renamed)
            if (Directory.Exists(backup)) Directory.Delete(backup, true);
            // (the others are the new ones already)
            string[] paths = files.Select(f => f.path).Where(p => File.Exists(Core.Safe(staging, p))).ToArray();
            Exception failed = null;
            // (held open to the end, so that another launcher does not take this one for one that stopped)
            using (var marker = new FileStream(Marker(root), FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                var bytes = new UTF8Encoding(false).GetBytes(Core.Json.Serialize(paths));
                marker.Write(bytes, 0, bytes.Length);
                marker.Flush(true);
                try
                {
                    foreach (string p in paths)
                    {
                        string target = Core.Placed(root, p), saved = Core.Safe(backup, p);
                        Directory.CreateDirectory(Path.GetDirectoryName(saved));
                        Directory.CreateDirectory(Path.GetDirectoryName(target));
                        if (File.Exists(target)) File.Move(target, saved);
                        File.Move(Core.Safe(staging, p), target);
                        progress?.Invoke(0.95, "Instalando " + p);
                    }
                    Core.VerifyLayout(root);
                    SaveState(root, m.version, false);
                }
                catch (Exception ex)
                {
                    failed = ex;
                }
                if (failed != null && !PutBack(root, paths)) return stuck;
            }
            File.Delete(Marker(root));
            if (failed != null) return Lang.S("atualização desfeita, nada mudou: ") + Core.Friendly(failed);
            progress?.Invoke(1, "Atualizado para " + m.version);
            try
            {
                Directory.Delete(staging, true);
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
            return null;
        }
        catch (Exception ex)
        {
            return Lang.S("atualização não aplicada: ") + Core.Friendly(ex);
        }
    }
}
