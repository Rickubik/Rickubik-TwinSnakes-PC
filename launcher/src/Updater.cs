// MGSTT 2.1 - updates from the project's GitHub: fast, verified, and never applied while the game runs.
//
// How a release is published (Rickubik/Rickubik-TwinSnakes-PC, Releases): a tag vX.Y.Z with an asset named
// mgstt-update.json:
//   { "version": "2.1.3", "notes": "release notes",
//     "files": [ { "path": "MGSTT.exe", "bytes": 123, "sha256": "...", "url": "https://github.com/.../MGSTT.exe" },
//                { "path": "bin/mgstt_GGSPA4.dll", "region": "PAL", ... } ] }
// "region" (USA / PAL / JAP / KO) limits a file to that edition's installations; no region = every installation.
// Paths are inside the installation (Core.Safe refuses anything outside). Only https URLs on GitHub's hosts are taken.
//
// What the launcher does: at most every 6 hours, in the background (never blocking the window), it reads the latest
// release; if its version is newer than update\installed.json's, the launcher offers it. Applying: the game must be
// closed; every file is downloaded to update\staging and checked (size + SHA-256) BEFORE anything is touched; then each
// current file goes to update\backup and the new one takes its place (the running launcher is renamed, which Windows
// allows); the installation is checked again (Core.VerifyLayout); any failure puts every file back from the backup.
// Only then update\installed.json gets the new version and the launcher restarts itself.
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
    public const string CurrentVersion = "2.1.6";  // (the version this launcher was built as; installed.json wins)

    public static bool Enabled => Environment.GetEnvironmentVariable("MGSTT_UPDATE") != "0";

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
        if (u.Scheme == Uri.UriSchemeFile && Environment.GetEnvironmentVariable("MGSTT_UPDATE_ALLOW_FILE") == "1")
            return true;  // (tests)
        if (u.Scheme != Uri.UriSchemeHttps) return false;
        string h = u.Host.ToLowerInvariant();
        return h == "github.com" || h == "api.github.com" || h == "objects.githubusercontent.com" ||
               h == "raw.githubusercontent.com" || h == "release-assets.githubusercontent.com";
    }

    static WebRequest Request(string url, string accept)
    {
        ServicePointManager.SecurityProtocol |= SecurityProtocolType.Tls12;
        if (url.StartsWith("file:", StringComparison.OrdinalIgnoreCase)) return WebRequest.Create(url);  // (tests)
        var r = (HttpWebRequest)WebRequest.Create(url);
        r.UserAgent = "MGSTT-Launcher";  // (a generic client name: nothing about the user)
        r.Accept = accept;
        r.Timeout = 8000;
        r.ReadWriteTimeout = 15000;
        r.AutomaticDecompression = DecompressionMethods.GZip | DecompressionMethods.Deflate;
        return r;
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
                if (!Enabled || root == null || (!force && !DueForCheck(root))) return null;
                string manifestUrl = Environment.GetEnvironmentVariable("MGSTT_UPDATE_URL");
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
                if (m?.files == null || Compare(m.version, InstalledVersion(root)) <= 0) return null;
                return m;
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

    // Downloads, checks and puts in place every file of the manifest for this installation; rolls everything back on
    // any failure. progress: (0..1, text). Returns null when done, or the reason it was undone.
    public static string Apply(string root, Installed inst, UpdateManifest m, Action<double, string> progress)
    {
        string dir = Dir(root), staging = Path.Combine(dir, "staging"), backup = Path.Combine(dir, "backup");
        string recovery = Path.Combine(dir, "recovery-required");
        if (File.Exists(recovery)) return "Previous update requires recovery; the backup has been preserved.";
        var files = m.files
                        .Where(f => string.IsNullOrEmpty(f.region) ||
                                    string.Equals(f.region, inst.region, StringComparison.OrdinalIgnoreCase))
                        .ToList();
        if (files.Count == 0)
        {
            SaveState(root, m.version, false);
            return null;
        }
        try
        {
            if (Directory.Exists(staging)) Directory.Delete(staging, true);
            Directory.CreateDirectory(staging);
            long total = Math.Max(1, files.Sum(f => f.bytes)), done = 0;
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
                Directory.CreateDirectory(Path.GetDirectoryName(staged));
                using (var resp = Request(f.url, "application/octet-stream").GetResponse()) using (
                    var input = resp.GetResponseStream()) using (var output = File.Create(staged))
                {
                    var buf = new byte[1 << 20];
                    int n;
                    while ((n = input.Read(buf, 0, buf.Length)) > 0)
                    {
                        output.Write(buf, 0, n);
                        done += n;
                        progress?.Invoke(0.9 * done / total, "Baixando " + f.path);
                    }
                }
                if (new FileInfo(staged).Length != f.bytes || Sha256(staged) != f.sha256.ToLowerInvariant())
                    return Lang.F("atualização desfeita: {0} chegou diferente do esperado (tamanho ou SHA-256)",
                                  f.path);
            }
            // 2) swap: the current file to the backup, the new one in its place (a running exe can be renamed)
            // Persist a recovery marker before replacing any installed file.
            using (var marker = new FileStream(recovery, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                var bytes = Encoding.UTF8.GetBytes("Update in progress. Preserve backup.");
                marker.Write(bytes, 0, bytes.Length);
                marker.Flush(true);
            }
            if (Directory.Exists(backup)) Directory.Delete(backup, true);
            var moved = new List<(string target, string saved)>();
            try
            {
                foreach (var f in files)
                {
                    string staged = Core.Safe(staging, f.path), target = Core.Placed(root, f.path),
                           saved = Core.Safe(backup, f.path);
                    if (!File.Exists(staged)) continue;  // (already the new one)
                    Directory.CreateDirectory(Path.GetDirectoryName(saved));
                    Directory.CreateDirectory(Path.GetDirectoryName(target));
                    if (File.Exists(target))
                        File.Move(target, saved);
                    else
                        saved = null;
                    moved.Add((target, saved));
                    File.Move(staged, target);
                    progress?.Invoke(0.95, "Instalando " + f.path);
                }
                Core.VerifyLayout(root);
                SaveState(root, m.version, false);
            }
            catch (Exception ex)
            {
                bool restored = true;
                for (int i = moved.Count - 1; i >= 0; i--)
                {
                    try
                    {
                        if (File.Exists(moved[i].target)) File.Delete(moved[i].target);
                        if (moved[i].saved != null) File.Move(moved[i].saved, moved[i].target);
                    }
                    catch (Exception)
                    {
                        restored = false;
                    }
                }
                if (!restored) { return "Update recovery incomplete. Backup preserved. Do not retry until repaired."; }
                File.Delete(recovery);
                return "Update rolled back: " + Core.Friendly(ex);
            }
            File.Delete(recovery);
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
