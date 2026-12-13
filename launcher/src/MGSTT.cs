// MGSTT 2.1 - instalador e launcher (um só fonte; o nome do .exe escolhe o modo: Instalar-*.exe = instalador).
// Desenho todo próprio (GDI+), fundo animado em meia resolução, sem arte do jogo embutida: a capa e o resto vêm da
// instalação do próprio jogador. Linha de comando: --selftest | --verify-layout <pasta> | --install-local <destino> <d1> <d2>
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows.Forms;

[assembly: AssemblyTitle("MGSTT 2.1")]
[assembly: AssemblyProduct("MGSTT 2.1 - RICKUBIK")]
[assembly: AssemblyCompany("RICKUBIK")]
[assembly: AssemblyCopyright("RICKUBIK")]
[assembly: AssemblyVersion("2.1.2.0")]
[assembly: AssemblyFileVersion("2.1.2.0")]

// ---------------------------------------------------------------------------------------------------------------------
// dados
// ---------------------------------------------------------------------------------------------------------------------
class FileEntry { public string path { get; set; } public string sha256 { get; set; } public string region { get; set; } public long bytes { get; set; } }
class DiscEntry { public string region { get; set; } public string id { get; set; } public string exe { get; set; } public string d1 { get; set; } public string d2 { get; set; } }
class Bundle { public string version { get; set; } public string status { get; set; } public List<FileEntry> files { get; set; } public List<DiscEntry> discs { get; set; } }
class Installed { public string version { get; set; } public string region { get; set; } public string exe { get; set; } public string disc1 { get; set; } public string disc2 { get; set; } public string profile { get; set; } }

sealed class Progress
{
    public long Done, Total;
    public string Phase = "";
    public double Fraction => Total <= 0 ? 0 : Math.Min(1.0, (double)Interlocked.Read(ref Done) / Total);
}

static class Core
{
    public static readonly string Root = AppDomain.CurrentDomain.BaseDirectory;
    public static readonly JavaScriptSerializer Json = new JavaScriptSerializer { MaxJsonLength = int.MaxValue };
    public static readonly string[] Regions = { "PAL", "USA", "JAP", "KO" };

    public static string Safe(string root, string p)
    {
        if (string.IsNullOrWhiteSpace(p) || Path.IsPathRooted(p) || p.IndexOf(':') >= 0) throw new IOException("Caminho relativo inválido");
        string r = Path.GetFullPath(root).TrimEnd('\\') + "\\", f = Path.GetFullPath(Path.Combine(r, p));
        if (!f.StartsWith(r, StringComparison.OrdinalIgnoreCase)) throw new IOException("Caminho fora da instalação");
        return f;
    }

    // The texture and mod stores (~15k small files) live in the install's runtime store, hidden and marked as system:
    // Windows Search and real-time scanners skip such folders, and their per-file indexing stalled texture streaming on
    // first play. The game reads them through the launcher's environment, so their place is free.
    // (13/12, 2.1.3) readable names; installs from 2.1.0 to 2.1.2 used rt\s0..s3 and are renamed by Tidy
    static readonly string[][] StoreMap = {
        new[] { "Data\\mods\\", "rt\\mods\\", "rt\\s0\\" }, new[] { "Data\\texmods\\", "rt\\texmods\\", "rt\\s1\\" },
        new[] { "Data\\textures\\", "rt\\textures\\", "rt\\s2\\" }, new[] { "Data\\caixa3d\\", "rt\\case3d\\", "rt\\s3\\" } };
    public static string StorePath(string p)
    {
        p = p.Replace('/', '\\');
        foreach (var m in StoreMap)
            if (p.StartsWith(m[0], StringComparison.OrdinalIgnoreCase)) return m[1] + p.Substring(m[0].Length);
        return p;
    }
    // a file of the bundle where this install keeps it (installs before the store: as listed; a store not yet
    // renamed, because a file in it was in use: under the old name)
    public static string Placed(string root, string p)
    {
        if (!Directory.Exists(Path.Combine(root, "rt"))) return Safe(root, p);
        p = p.Replace('/', '\\');
        foreach (var m in StoreMap)
            if (p.StartsWith(m[0], StringComparison.OrdinalIgnoreCase))
                return Safe(root, StoreDir(root, m) + "\\" + p.Substring(m[0].Length));
        return Safe(root, p);
    }
    static string StoreDir(string root, string[] m)
    {
        string now = m[1].TrimEnd('\\'), old = m[2].TrimEnd('\\');
        return !Directory.Exists(Path.Combine(root, now)) && Directory.Exists(Path.Combine(root, old)) ? old : now;
    }
    // (13/12, 2.1.3) installs from 2.1.0 to 2.1.2 marked rt, bin, Data and Discs hidden + system and the two json
    // hidden (the Explorer showed 58 MB of a 15 GB install, GitHub issue 3). The launcher shows them again,
    // gives the store readable names and leaves a README saying what each folder is. Nothing is hidden any more.
    public static void Tidy(string root)
    {
        const FileAttributes hide = FileAttributes.Hidden | FileAttributes.System;
        void Show(string p, bool dir)
        {
            try
            {
                if (dir ? !Directory.Exists(p) : !File.Exists(p)) return;
                var a = File.GetAttributes(p);
                if ((a & hide) != 0) File.SetAttributes(p, a & ~hide);
            }
            catch { }
        }
        foreach (string d in new[] { "rt", "bin", "Data", "Discs" }) Show(Path.Combine(root, d), true);
        foreach (var m in StoreMap) { Show(Path.Combine(root, m[1].TrimEnd('\\')), true); Show(Path.Combine(root, m[2].TrimEnd('\\')), true); }
        foreach (string f in new[] { "installed-resources.json", "installation.json" }) Show(Path.Combine(root, f), false);
        foreach (var m in StoreMap)
        {
            string old = Path.Combine(root, m[2].TrimEnd('\\')), now = Path.Combine(root, m[1].TrimEnd('\\'));
            try { if (Directory.Exists(old) && !Directory.Exists(now)) Directory.Move(old, now); } catch { }  // (in use: next time)
        }
        try { string r = Path.Combine(root, "README.txt"); if (!File.Exists(r)) File.WriteAllText(r, Readme, new UTF8Encoding(true)); } catch { }
    }
    const string Readme =
"MGSTT 2.1 - what is in this folder\r\n" +
"==================================\r\n\r\n" +
"MGSTT.exe     the launcher (PLAY, settings, saves, updates)\r\n" +
"bin\\           the game and its libraries\r\n" +
"Data\\          game data and controller mappings\r\n" +
"Discs\\         Disc 1 and Disc 2, made from your own dump\r\n" +
"rt\\mods\\      mods made from your discs (translations, audio, models)\r\n" +
"rt\\texmods\\   texture mods\r\n" +
"rt\\textures\\  HD textures\r\n" +
"rt\\case3d\\    the 3D game case on the title screen\r\n" +
"Profile\\       your settings, memory card saves and logs\r\n" +
"update\\        updates being downloaded, and the backup of the files they replace\r\n" +
"LICENCAS\\      licenses of the project and of third-party software\r\n\r\n" +
"Everything stays in this folder. Outside it there are only the desktop shortcut (if you chose it)\r\n" +
"and error logs in your temp folder. The launcher connects only to GitHub: to check for updates and,\r\n" +
"if you press SEND REPORT, to open a report. To uninstall, delete this folder.\r\n\r\n" +
"Source code of the launcher and installer: https://github.com/Rickubik/Rickubik-TwinSnakes-PC\r\n\r\n\r\n" +
"MGSTT 2.1 - o que tem nesta pasta\r\n" +
"=================================\r\n\r\n" +
"MGSTT.exe     o launcher (JOGAR, opções, saves, atualizações)\r\n" +
"bin\\           o jogo e suas bibliotecas\r\n" +
"Data\\          dados do jogo e mapeamento de controles\r\n" +
"Discs\\         Disco 1 e Disco 2, feitos a partir do seu próprio dump\r\n" +
"rt\\mods\\      mods feitos dos seus discos (traduções, áudio, modelos)\r\n" +
"rt\\texmods\\   mods de textura\r\n" +
"rt\\textures\\  texturas HD\r\n" +
"rt\\case3d\\    a caixa 3D do jogo na tela de título\r\n" +
"Profile\\       suas opções, saves do cartão de memória e logs\r\n" +
"update\\        atualizações sendo baixadas e o backup dos arquivos que elas trocam\r\n" +
"LICENCAS\\      licenças do projeto e dos programas de terceiros\r\n\r\n" +
"Tudo fica nesta pasta. Fora dela só ficam o atalho na Área de Trabalho (se você escolheu) e logs de erro\r\n" +
"na pasta temporária. O launcher só se conecta ao GitHub: para ver se há atualização e, se você apertar\r\n" +
"ENVIAR RELATÓRIO, para abrir um relatório. Para desinstalar, apague esta pasta.\r\n\r\n" +
"Código do launcher e do instalador: https://github.com/Rickubik/Rickubik-TwinSnakes-PC\r\n";
    static string Store(string root, string dataSub, string[] m)
    {
        string s = Path.Combine(root, StoreDir(root, m));
        return Directory.Exists(s) ? s : Safe(root, dataSub);
    }

    public static T Read<T>(string p) => Json.Deserialize<T>(File.ReadAllText(p));

    // disc header: 6-byte game ID and the disc number (byte 6)
    public static (string id, int disc) Header(string p)
    {
        using var f = DiscImage.Open(p);
        var h = new byte[8];
        if (f.Read(h, 0, 8) != 8) throw Err.E(103, Lang.S("Este arquivo não é uma imagem de disco."));
        return (Encoding.ASCII.GetString(h, 0, 6), h[6]);
    }

    // what the player reads when something fails: Windows' own errors said in plain words, in the chosen language
    // the code (Err.cs) and what happened and what to do, in the player's language
    public static string Friendly(Exception e)
    {
        if (e is AggregateException a && a.InnerExceptions.Count > 0) e = a.InnerExceptions[0];
        return Err.Prefix(Err.CodeOf(e)) + FriendlyText(e);
    }
    static string FriendlyText(Exception e)
    {
        if (e is UnauthorizedAccessException)
            return Lang.S("Sem permissão para gravar nessa pasta. Escolha uma pasta sua, por exemplo C:\\Jogos (Arquivos de Programas e a raiz do C: pedem administrador).")
                 // (13/12) Windows Defender's Controlled folder access blocks Documents, Pictures and the Desktop
                 + " " + Lang.S("Em Documentos ou na Área de Trabalho, o Acesso controlado a pastas do Windows Defender também bloqueia programas novos.");
        if (e is PathTooLongException)
            return Lang.S("O caminho é longo demais para o Windows. Escolha uma pasta mais curta, por exemplo C:\\Jogos.");
        if (e is System.Net.WebException w)
            return Lang.F("Sem conexão para baixar os dados do jogo ({0}). Confira a internet, o firewall ou o antivírus e tente de novo: o download continua de onde parou.", w.Status);
        if (e is FileNotFoundException || e is DirectoryNotFoundException)
            return Lang.S("Um arquivo não foi encontrado (pendrive ou HD removido, ou o arquivo foi movido). Confira e tente de novo.");
        if (e is IOException)
        {
            int code = e.HResult & 0xFFFF;
            if ((e.HResult >> 16 & 0x1FFF) == 7)
            {
                if (code == 32 || code == 33) return Lang.S("Um arquivo está em uso por outro programa (o Dolphin com o disco aberto?). Feche-o e tente de novo.");
                if (code == 23 || code == 1117 || code == 483) return Lang.S("Erro de leitura no disco onde está o arquivo (setor danificado ou pendrive/HD com defeito). Copie a ISO para outro disco e tente de novo.");
                if (code == 112 || code == 39) return Lang.S("O disco de destino encheu durante a instalação. Libere espaço e tente de novo.");
                if (code == 21 || code == 1006) return Lang.S("A unidade não está pronta (pendrive ou HD externo desconectado?).");
                if (code >= 362 && code <= 400) return Lang.S("A ISO está na nuvem (OneDrive) e não foi baixada. Clique nela com o botão direito › Sempre manter neste dispositivo, ou copie-a para uma pasta local.");
            }
        }
        return Lang.S(e.Message);
    }

    public static Bundle LoadBundle()
    {
        var b = Read<Bundle>(Safe(Root, "payload\\manifest.json"));
        if (b.version != "2.1" || b.files == null || b.discs == null) throw Err.E(205, "Manifesto inválido");
        return b;
    }

    // the other disc of a pair: same folder, same ID, the other number
    public static string FindPartner(string disc)
    {
        try
        {
            var (id, n) = Header(disc);
            foreach (var f in Directory.EnumerateFiles(Path.GetDirectoryName(disc)))
            {
                if (string.Equals(f, disc, StringComparison.OrdinalIgnoreCase)) continue;
                string ext = Path.GetExtension(f).ToLowerInvariant();
                if (Array.IndexOf(DiscImage.Extensions, ext) < 0 || DiscImage.IsLaterPart(f)) continue;
                try { var (id2, n2) = Header(f); if (id2 == id && n2 == 1 - n) return f; } catch { }
            }
        }
        catch { }
        return null;
    }

    // which editions a pair can be (ID and size), before the hash
    public static List<DiscEntry> Candidates(Bundle b, string d1, string d2)
    {
        var (id1, n1) = Header(d1);
        var (id2, n2) = Header(d2);
        if (n1 != 0 || n2 != 1) throw Err.E(110, Lang.S("Ordem dos discos trocada: escolha o Disco 1 e depois o Disco 2"));
        if (id1 != id2) throw Err.E(111, Lang.F("O Disco 1 é {0} e o Disco 2 é {1}: os dois precisam ser da mesma edição.", DiscCheck.Edition(id1), DiscCheck.Edition(id2)));
        var c = b.discs.Where(x => x.id == id1).ToList();
        if (c.Count == 0) throw Err.E(112, Lang.F("Edição não suportada ({0})", id1));
        return c;
    }

    // one pass: read, hash and write together (the old way read every file three times)
    static string CopyHashing(string from, string to, Progress pr, CancellationToken ct)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(to));
        using var sha = SHA256.Create();
        var buf = new byte[1 << 20];
        using (var src = DiscImage.Open(from))
        using (var dst = new FileStream(to, FileMode.CreateNew, FileAccess.Write, FileShare.None, 1 << 20, FileOptions.SequentialScan))
        {
            int n;
            while ((n = src.Read(buf, 0, buf.Length)) > 0)
            {
                ct.ThrowIfCancellationRequested();
                sha.TransformBlock(buf, 0, n, null, 0);
                dst.Write(buf, 0, n);
                Interlocked.Add(ref pr.Done, n);
            }
            sha.TransformFinalBlock(buf, 0, 0);
        }
        File.SetLastWriteTimeUtc(to, File.GetLastWriteTimeUtc(from));
        return BitConverter.ToString(sha.Hash).Replace("-", "").ToLowerInvariant();
    }

    // the data packs this installer downloads (null: it carries the data itself)
    static DataManifest s_data; static string s_dataSrc; static bool s_dataTried;
    public static DataManifest Data(out string src)
    {
        if (!s_dataTried) { s_dataTried = true; s_dataSrc = DataPacks.Source(); if (s_dataSrc != null) s_data = DataPacks.Load(s_dataSrc); }
        src = s_dataSrc;
        return s_data;
    }

    public static long NeededBytes(Bundle b, DiscEntry r, string d1, string d2)
    {
        long n = b.files.Where(x => string.IsNullOrEmpty(x.region) || x.region == r.region).Sum(x => x.bytes) + Math.Max(DiscImage.GcSize, DiscImage.Length(d1)) + Math.Max(DiscImage.GcSize, DiscImage.Length(d2));
        var m = Data(out _);
        return m == null ? n : n + DataPacks.UnpackedBytes(m, r.region) + DataPacks.DownloadBytes(m, r.region);
    }

    public static Installed Install(string dest, string d1, string d2, Progress pr, CancellationToken ct)
    {
        var b = LoadBundle();
        if (b.status != "private-review" && b.status != "beta") throw Err.E(205, "Pacote não suportado");
        if (string.IsNullOrWhiteSpace(dest)) throw Err.E(201, Lang.S("Escolha a pasta de destino"));
        dest = Path.GetFullPath(dest);
        if (Directory.Exists(dest) || File.Exists(dest)) throw Err.E(202, Lang.S("Escolha uma pasta nova: nada existente é sobrescrito (os saves ficam seguros)"));
        var cands = Candidates(b, d1, d2);
        DiscCheck.Inspect(d1); DiscCheck.Inspect(d2);
        long need = cands.Max(c => NeededBytes(b, c, d1, d2));
        var drive = new DriveInfo(Path.GetPathRoot(dest));
        if (drive.AvailableFreeSpace < need + (256L << 20)) throw Err.E(203, Lang.F("Espaço insuficiente em {0}: precisa de {1:0.0} GB", drive.Name, need / 1073741824.0));
        string stage = dest + ".stage-" + Guid.NewGuid().ToString("N");
        Directory.CreateDirectory(stage);
        try
        {
            pr.Total = need; pr.Done = 0;
            // the discs first: the edition is known for sure only after their hash, and a wrong dump fails early
            // the reference dump is known by its bytes at once; any other (full ISO, NKit, trimmed) by its content, and
            // a disc that is not the game's stops here, before the other disc and the data
            for (int n = 1; n <= 2; n++)
            {
                string src = n == 1 ? d1 : d2, to = Safe(stage, "Discs\\Disc " + n + ".iso");
                pr.Phase = n == 1 ? "Copiando e conferindo o Disco 1" : "Copiando e conferindo o Disco 2";
                string h = CopyHashing(src, to, pr, ct);
                var same = cands.Where(x => (n == 1 ? x.d1 : x.d2) == h).ToList();
                if (same.Count == 0)
                {
                    pr.Phase = n == 1 ? "Conferindo o conteúdo do Disco 1" : "Conferindo o conteúdo do Disco 2";
                    long len = new FileInfo(to).Length;
                    Interlocked.Add(ref pr.Total, len);
                    string k = DiscCheck.Content(to, pr, ct);
                    same = cands.Where(x => DiscCheck.KnownContent(x.region, n) == k).ToList();
                    // (13/12) the Japanese and the Korean discs share an ID: a disc of the other one is not a "changed" dump
                    string other = DiscCheck.RegionOf(k);
                    if (same.Count == 0 && n == 2 && other != null)
                        throw Err.E(116, Lang.F("O Disco 1 é da edição {0} e o Disco 2 é da edição {1}: os dois precisam ser da mesma edição.", DiscCheck.RegionName(cands[0].region), DiscCheck.RegionName(other)));
                    if (same.Count == 0) throw Err.E(113, DiscCheck.Mismatch(n, to));
                }
                cands = same;
                // (13/12) a trimmed image (NKit, scrubbed, cut after the last file) is made whole again: the game's reads
                // are rounded up to the drive's blocks, and a read past the end of the file is the dvdfs "out of file" FATAL
                if (new FileInfo(to).Length < DiscImage.GcSize)
                    using (var pad = new FileStream(to, FileMode.Open, FileAccess.Write, FileShare.None)) pad.SetLength(DiscImage.GcSize);
            }
            var r = cands[0];
            var entries = b.files.Where(x => string.IsNullOrEmpty(x.region) || x.region == r.region).ToList();
            if (!entries.Any(x => x.path == r.exe) || !entries.Any(x => x.path == "MGSTT.exe")) throw Err.E(205, Lang.S("Pacote incompleto"));
            var data = Data(out string dataSrc);
            pr.Total = pr.Done + entries.Sum(x => x.bytes) + (data == null ? 0 : DataPacks.DownloadBytes(data, r.region) + DataPacks.UnpackedBytes(data, r.region));
            pr.Phase = "Instalando a edição " + r.region;
            string payload = Safe(Root, "payload");
            var bad = new ConcurrentBag<string>();
            Parallel.ForEach(entries.OrderByDescending(x => x.bytes), new ParallelOptions { MaxDegreeOfParallelism = 2, CancellationToken = ct }, x =>
            {
                string src = Safe(payload, x.path);
                if (new FileInfo(src).Length != x.bytes) { bad.Add(x.path); return; }
                if (CopyHashing(src, Safe(stage, StorePath(x.path)), pr, ct) != x.sha256) bad.Add(x.path);
            });
            if (!bad.IsEmpty) throw Err.E(204, Lang.F("Arquivo do instalador corrompido ou faltando: {0}. Extraia o zip de novo (download incompleto, ou o antivírus apagou algo).", bad.First()));
            // the game's data: the required packs (downloaded or next to the installer), checked, and the mods made
            // from the player's own discs
            if (data != null) entries.AddRange(DataPacks.Install(dataSrc, data, r.region, stage, pr, ct));
            pr.Phase = "Preparando o perfil";
            Directory.CreateDirectory(Safe(stage, "Profile"));
            // the language chosen on the installer's first screen: the game's and the launcher's (Lang.cs)
            File.WriteAllText(Safe(stage, "Profile\\settings.ini"), "language=" + Lang.Code + "\nbackend=1\ncheck_updates=0\ndiscord_presence=0\n", new UTF8Encoding(false));
            Lang.SetIni(Safe(stage, "Profile"), "ui_language", Lang.Code);
            var inst = new Installed { version = "2.1", region = r.region, exe = r.exe, disc1 = "Discs\\Disc 1.iso", disc2 = "Discs\\Disc 2.iso", profile = "Profile" };
            File.WriteAllText(Safe(stage, "installed-resources.json"), Json.Serialize(entries), new UTF8Encoding(false));
            File.WriteAllText(Safe(stage, "installation.json"), Json.Serialize(inst), new UTF8Encoding(false));
            Directory.CreateDirectory(Safe(stage, "rt"));
            Directory.Move(stage, dest);
            Tidy(dest);   // (2.1.3) the README; nothing hidden
            pr.Phase = "Instalação concluída";
            return inst;
        }
        catch
        {
            try { if (Directory.Exists(stage)) Directory.Delete(stage, true); } catch { }
            throw;
        }
    }

    public static Installed VerifyLayout(string root)
    {
        var a = Read<Installed>(Safe(root, "installation.json"));
        if (a.version != "2.1" || !Regions.Contains(a.region)) throw Err.E(206, Lang.S("Instalação inválida"));
        foreach (string p in new[] { a.exe, a.disc1, a.disc2, a.profile + "\\settings.ini", "Data\\Config\\gamecontrollerdb.saved.txt" })
            if (!File.Exists(Safe(root, p))) throw Err.E(206, Lang.S("Faltando: ") + p);
        return a;
    }

    // settings.ini: the chosen keys replaced, every other line kept as the game wrote it
    public static Dictionary<string, string> ReadIni(string path)
    {
        var d = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        if (File.Exists(path))
            foreach (var l in File.ReadAllLines(path))
            {
                int i = l.IndexOf('=');
                if (i > 0 && !l.TrimStart().StartsWith("#")) d[l.Substring(0, i).Trim()] = l.Substring(i + 1).Trim();
            }
        return d;
    }

    public static void WriteIni(string path, Dictionary<string, string> set)
    {
        var lines = File.Exists(path) ? File.ReadAllLines(path).ToList() : new List<string>();
        var left = new Dictionary<string, string>(set, StringComparer.OrdinalIgnoreCase);
        for (int i = 0; i < lines.Count; i++)
        {
            int e = lines[i].IndexOf('=');
            if (e <= 0) continue;
            string k = lines[i].Substring(0, e).Trim();
            if (left.TryGetValue(k, out var v)) { lines[i] = k + "=" + v; left.Remove(k); }
        }
        lines.AddRange(left.Select(kv => kv.Key + "=" + kv.Value));
        File.WriteAllText(path, string.Join("\n", lines) + "\n", new UTF8Encoding(false));
    }

    // The visual launcher (LauncherVisual.cs): its graphics choices ("k=v;k=v") are written to the
    // profile like the backend and language (the game reads them there next time too); window: "WxH" or "".
    public static Process Launch(Installed a, string backend, string graphics = "", string window = "", string language = "")
    {
        if (!string.IsNullOrEmpty(graphics))
        {
            var set = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            foreach (string kv in graphics.Split(';'))
            {
                int i = kv.IndexOf('=');
                if (i > 0) set[kv.Substring(0, i).Trim()] = kv.Substring(i + 1).Trim();
            }
            WriteIni(Safe(Root, a.profile + "\\settings.ini"), set);
        }
        return Launch(Root, a, backend, string.IsNullOrEmpty(language) ? "pt-br" : language, window);
    }

    // (tests) extra environment for --launch-test only: silent and off screen
    public static Dictionary<string, string> TestEnv;
    public static Process Launch(string root, Installed a, string backend, string language, string window = "")
    {
        string exe = Safe(root, a.exe);
        string name = Path.GetFileNameWithoutExtension(exe);
        // (the game is bin\MGSTT.exe, the launcher is MGSTT.exe too: only the one at the game's path counts)
        foreach (var q in Process.GetProcessesByName(name))
        {
            string at = null;
            try { at = q.MainModule.FileName; } catch { }
            if (at == null || string.Equals(Path.GetFullPath(at), Path.GetFullPath(exe), StringComparison.OrdinalIgnoreCase))
                if (q.Id != Process.GetCurrentProcess().Id) throw Err.E(207, Lang.S("O jogo já está aberto"));
        }
        string ini = Safe(root, a.profile + "\\settings.ini");
        WriteIni(ini, new Dictionary<string, string> { ["backend"] = backend, ["language"] = language, ["check_updates"] = "0", ["discord_presence"] = "0" });
        var p = new ProcessStartInfo(exe) { WorkingDirectory = Path.GetDirectoryName(exe), UseShellExecute = false };
        foreach (string k in p.EnvironmentVariables.Keys.Cast<string>().ToArray())
            if (k.StartsWith("R2_", StringComparison.OrdinalIgnoreCase) || k.StartsWith("R1", StringComparison.OrdinalIgnoreCase) ||
                k.StartsWith("SDL_", StringComparison.OrdinalIgnoreCase) || k.StartsWith("MGS_", StringComparison.OrdinalIgnoreCase) ||
                k.StartsWith("MGSTTLAUNCHER", StringComparison.OrdinalIgnoreCase))
                p.EnvironmentVariables.Remove(k);
        p.EnvironmentVariables["R2_MODS_DIR"] = Store(root, "Data\\mods", StoreMap[0]);
        p.EnvironmentVariables["R2_TEXMODS_DIR"] = Store(root, "Data\\texmods", StoreMap[1]);
        p.EnvironmentVariables["R2_TEXTURES_DIR"] = Store(root, "Data\\textures", StoreMap[2]);
        p.EnvironmentVariables["SDL_GAMECONTROLLERCONFIG_FILE"] = Safe(root, "Data\\Config\\gamecontrollerdb.saved.txt");
        string caixa = Store(root, "Data\\caixa3d", StoreMap[3]);
        if (Directory.Exists(caixa)) p.EnvironmentVariables["R2_CASE3D_DIR"] = caixa;
        // the Next Gen save menu over the title's snakes: ten saves a page, continuous scene, the diary over it too
        foreach (string k in new[] { "R2_CARD_REVIEW", "R2_CARD_GLASS_PROBE", "R2_CARD_GLASS_ALPHA_PROBE", "R2_CARD_GLASS_SECOND_COVER",
                                     "R2_CARD_GLASS_PANEL_PROBE", "R2_CARD_GLASS_SCENE_PROBE", "R2_CARD_GLASS_MODEL_PROBE",
                                     "R2_CARD_GLASS_CONTINUOUS", "R2_CARD_GLASS_COLOR_PROBE", "R2_CARD_PACKET_SPLIT", "R2_CARD_ROW_REVEAL",
                                     "R2_CARD_ENTRY_SLIDE" })
            p.EnvironmentVariables[k] = "1";
        if (!string.IsNullOrEmpty(window)) p.EnvironmentVariables["R2_WINDOW"] = window;
        if (TestEnv != null) foreach (var kv in TestEnv) p.EnvironmentVariables[kv.Key] = kv.Value;
        p.Arguments = "--play --data \"" + Safe(root, a.profile) + "\" --disc \"" + Safe(root, a.disc1) + "\" --disc2 \"" + Safe(root, a.disc2) + "\"";
        return Process.Start(p);
    }

    public static void DesktopShortcut(string root, Installed a)
    {
        var t = Type.GetTypeFromProgID("WScript.Shell");
        object sh = Activator.CreateInstance(t);
        // one game, one shortcut: the edition is the player's dump, read again by the game at every start
        string lnk = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), "MGSTT 2.1.lnk");
        object s = t.InvokeMember("CreateShortcut", BindingFlags.InvokeMethod, null, sh, new object[] { lnk });
        var st = s.GetType();
        st.InvokeMember("TargetPath", BindingFlags.SetProperty, null, s, new object[] { Path.Combine(root, "MGSTT.exe") });
        st.InvokeMember("WorkingDirectory", BindingFlags.SetProperty, null, s, new object[] { root });
        string ico = Path.Combine(root, "mgstt.ico");
        st.InvokeMember("IconLocation", BindingFlags.SetProperty, null, s, new object[] { (File.Exists(ico) ? ico : Path.Combine(root, "MGSTT.exe")) + ",0" });
        st.InvokeMember("Description", BindingFlags.SetProperty, null, s, new object[] { "MGSTT 2.1" });
        st.InvokeMember("Save", BindingFlags.InvokeMethod, null, s, null);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// fundo animado: dupla hélice (as cobras do título), neve de Shadow Moses, grade tática, varredura. Meia resolução.
// ---------------------------------------------------------------------------------------------------------------------
sealed class Scene : IDisposable
{
    Bitmap frame, vignette;
    // the frame lives in a GDI DIB section: the window stretches it with StretchBlt (GDI+'s DrawImage took 75-81
    // ms a frame to scale it at 1680x990 - the installer's "1 fps")
    IntPtr dib = IntPtr.Zero;
    public IntPtr Dib => dib;
    public int FrameW => frame?.Width ?? 0;
    public int FrameH => frame?.Height ?? 0;
    [StructLayout(LayoutKind.Sequential)]
    struct BitmapInfoHeader { public int biSize, biWidth, biHeight; public short biPlanes, biBitCount; public int biCompression, biSizeImage, biXPelsPerMeter, biYPelsPerMeter, biClrUsed, biClrImportant; }
    [DllImport("gdi32.dll")] static extern IntPtr CreateDIBSection(IntPtr hdc, ref BitmapInfoHeader bmi, uint usage, out IntPtr bits, IntPtr section, uint offset);
    [DllImport("gdi32.dll")] internal static extern bool DeleteObject(IntPtr h);
    TextureBrush scan;
    readonly float[] snowX = new float[90], snowY = new float[90], snowZ = new float[90];
    public static readonly Color Red = Color.FromArgb(196, 22, 34), Teal = Color.FromArgb(42, 214, 200), Ink = Color.FromArgb(226, 236, 232);

    public Scene()
    {
        var ph = HelixTable.Phase;
        for (int i = 0; i < snowX.Length; i++)
        {
            snowX[i] = (ph[i % ph.Length] - 0.5f) * 2f;
            snowY[i] = (ph[(i * 7 + 3) % ph.Length] - 0.5f) * 2f;
            snowZ[i] = ph[(i * 13 + 5) % ph.Length] * 2f - 1f;
        }
        var sb = new Bitmap(1, 3);
        sb.SetPixel(0, 0, Color.FromArgb(0, 0, 0, 0)); sb.SetPixel(0, 1, Color.FromArgb(0, 0, 0, 0)); sb.SetPixel(0, 2, Color.FromArgb(38, 0, 0, 0));
        scan = new TextureBrush(sb);
    }

    void Ensure(int w, int h)
    {
        if (frame != null && frame.Width == w && frame.Height == h) return;
        frame?.Dispose(); vignette?.Dispose();
        if (dib != IntPtr.Zero) DeleteObject(dib);
        var bi = new BitmapInfoHeader { biSize = 40, biWidth = w, biHeight = -h, biPlanes = 1, biBitCount = 32 };
        dib = CreateDIBSection(IntPtr.Zero, ref bi, 0, out IntPtr bits, IntPtr.Zero, 0);
        frame = dib != IntPtr.Zero ? new Bitmap(w, h, w * 4, System.Drawing.Imaging.PixelFormat.Format32bppPArgb, bits)
                                   : new Bitmap(w, h, System.Drawing.Imaging.PixelFormat.Format32bppPArgb);
        vignette = new Bitmap(w, h, System.Drawing.Imaging.PixelFormat.Format32bppPArgb);
        using var g = Graphics.FromImage(vignette);
        using var path = new GraphicsPath();
        path.AddEllipse(-w * 0.25f, -h * 0.35f, w * 1.5f, h * 1.7f);
        using var br = new PathGradientBrush(path) { CenterColor = Color.FromArgb(0, 0, 0, 0), SurroundColors = new[] { Color.FromArgb(148, 2, 5, 7) } };
        g.Clear(Color.FromArgb(148, 2, 5, 7));
        g.FillPath(br, path);
        g.FillRectangle(scan, 0, 0, w, h);  // (the scan lines baked in)
    }

    // t: seconds; focus: the window is active (full motion) or not (slower)
    public Bitmap Render(int w, int h, double t, float hueShift)
    {
        Ensure(Math.Max(64, w), Math.Max(48, h));
        w = frame.Width; h = frame.Height;
        using var g = Graphics.FromImage(frame);
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.CompositingQuality = CompositingQuality.HighSpeed;
        using (var bg = new LinearGradientBrush(new Rectangle(0, 0, w, h), Color.FromArgb(17, 34, 40), Color.FromArgb(6, 12, 16), 90f))
            g.FillRectangle(bg, 0, 0, w, h);
        // tactical grid with a slow drift
        using (var gp = new Pen(Color.FromArgb(14, 120, 200, 190), 1f))
        {
            float step = h / 9f, off = (float)(t * 4 % step);
            for (float x = -off; x < w; x += step) g.DrawLine(gp, x, 0, x, h);
            for (float y = off; y < h; y += step) g.DrawLine(gp, 0, y, w, y);
        }
        // the double helix: two strands around a horizontal axis, depth by the cosine
        float cy = h * 0.56f, amp = h * 0.27f, k = 2f * (float)Math.PI / (w * 0.62f);
        double spin = t * 0.55;
        var ph = HelixTable.Phase;
        for (int pass = 0; pass < 2; pass++)            // back halves first, then the front ones
            for (int s = 0; s < 2; s++)
            {
                Color c = s == 0 ? Shift(Red, hueShift) : Shift(Teal, -hueShift);
                float prevX = 0, prevY = 0, prevZ = 0;
                for (int i = 0; i <= 120; i++)
                {
                    float x = -w * 0.05f + i * (w * 1.1f / 120f);
                    double a = x * k + spin + s * Math.PI;
                    float y = cy + (float)Math.Sin(a) * amp * (0.86f + 0.14f * (float)Math.Sin(t * 0.3 + i * 0.05));
                    float z = (float)Math.Cos(a);
                    if (i > 0 && ((z + prevZ) * 0.5f < 0) == (pass == 0))
                    {
                        float depth = ((z + prevZ) * 0.5f + 1f) * 0.5f;
                        float width = 2.2f + depth * h * 0.032f;
                        int alpha = (int)(46 + depth * 174);
                        using var pen = new Pen(Color.FromArgb(alpha, c), width) { StartCap = LineCap.Round, EndCap = LineCap.Round };
                        g.DrawLine(pen, prevX, prevY, x, y);
                        // scales: offsets from the helix phase table
                        float sc = ph[(i + s * 64) % ph.Length];
                        if (sc > 0.82f)
                        {
                            using var dot = new SolidBrush(Color.FromArgb((int)(40 + depth * 170), Lighten(c, 0.45f)));
                            float r = 0.8f + depth * h * 0.008f;
                            g.FillEllipse(dot, x - r, y - r + (sc - 0.91f) * width, r * 2, r * 2);
                        }
                    }
                    prevX = x; prevY = y; prevZ = z;
                }
            }
        // snow (Shadow Moses): slow fall, parallax by depth
        using (var snow = new SolidBrush(Color.FromArgb(150, 220, 235, 240)))
            for (int i = 0; i < snowX.Length; i++)
            {
                float d = (snowZ[i] + 1f) * 0.5f;
                float yy = (float)(((snowY[i] + 1) * 0.5 + t * (0.02 + 0.05 * d)) % 1.0);
                float xx = (float)(((snowX[i] + 1) * 0.5 + Math.Sin(t * 0.4 + i) * 0.006 + t * 0.004) % 1.0);
                float r = 0.5f + d * 1.3f;
                snow.Color = Color.FromArgb((int)(40 + d * 120), 220, 235, 240);
                g.FillEllipse(snow, xx * w - r, yy * h - r, r * 2, r * 2);
            }
        // radar sweep (bottom-right)
        float rx = w * 0.9f, ry = h * 0.84f, rr = h * 0.12f;
        using (var rp = new Pen(Color.FromArgb(40, 90, 230, 150), 1f)) { g.DrawEllipse(rp, rx - rr, ry - rr, rr * 2, rr * 2); g.DrawEllipse(rp, rx - rr / 2, ry - rr / 2, rr, rr); }
        float sw = (float)(t * 70 % 360);
        using (var sweep = new GraphicsPath())
        {
            sweep.AddPie(rx - rr, ry - rr, rr * 2, rr * 2, sw - 40, 40);
            using var sb = new SolidBrush(Color.FromArgb(34, 90, 230, 150));
            g.FillPath(sb, sweep);
        }
        g.DrawImageUnscaled(vignette, 0, 0);
        return frame;
    }

    static Color Lighten(Color c, float f) => Color.FromArgb(c.A, (int)(c.R + (255 - c.R) * f), (int)(c.G + (255 - c.G) * f), (int)(c.B + (255 - c.B) * f));
    static Color Shift(Color c, float f) => f == 0 ? c : Color.FromArgb(c.A, Clamp(c.R + f * 40), Clamp(c.G + f * 10), Clamp(c.B - f * 30));
    static int Clamp(float v) => (int)Math.Max(0, Math.Min(255, v));

    public void Dispose() { frame?.Dispose(); vignette?.Dispose(); scan?.Dispose(); if (dib != IntPtr.Zero) DeleteObject(dib); dib = IntPtr.Zero; }
}

// ---------------------------------------------------------------------------------------------------------------------
// janela: tudo desenhado à mão (sem controles WinForms), botões com hover animado
// ---------------------------------------------------------------------------------------------------------------------
sealed class Hit
{
    public RectangleF R;
    public string Id;
    public bool Enabled = true;
}

sealed class MainForm : Form
{
    const int W = 1120, H = 660;
    readonly bool setup;
    readonly Scene scene = new Scene();
    readonly System.Windows.Forms.Timer tick = new System.Windows.Forms.Timer();
    Bitmap bgBmp;
    [DllImport("gdi32.dll")] static extern IntPtr CreateCompatibleDC(IntPtr hdc);
    [DllImport("gdi32.dll")] static extern bool DeleteDC(IntPtr hdc);
    [DllImport("gdi32.dll")] static extern IntPtr SelectObject(IntPtr hdc, IntPtr h);
    [DllImport("gdi32.dll")] static extern int SetStretchBltMode(IntPtr hdc, int mode);
    [DllImport("gdi32.dll")] static extern bool SetBrushOrgEx(IntPtr hdc, int x, int y, IntPtr old);
    [DllImport("gdi32.dll")] static extern bool StretchBlt(IntPtr d, int dx, int dy, int dw, int dh, IntPtr s, int sx, int sy, int sw, int sh, uint rop);
    readonly Stopwatch prof = Stopwatch.StartNew();
    static readonly bool profOn = Environment.GetEnvironmentVariable("MGSTT_PAINT_PROF") == "1";
    int profN; long profR, profBg, profC, profH, profI, profF;
    double bgT = -1;
    readonly Stopwatch clock = Stopwatch.StartNew();
    readonly List<Hit> hits = new List<Hit>();
    readonly Dictionary<string, float> hover = new Dictionary<string, float>();
    PointF mouse = new PointF(-1, -1);
    string pressed;
    float scale = 1f, baseScale = 1f, ox, oy;  // (the layout scaled and centred in the window: maximize)
    protected override CreateParams CreateParams
    {
        get
        {
            var p = base.CreateParams;
            p.Style |= 0x00020000 /* MINIMIZEBOX */ | 0x00010000 /* MAXIMIZEBOX */ | 0x00080000 /* SYSMENU */;  // (taskbar click, Win+arrows)
            return p;
        }
    }
    protected override void OnResize(EventArgs e)
    {
        base.OnResize(e);
        if (WindowState == FormWindowState.Minimized || ClientSize.Width <= 0) return;
        scale = Math.Min(ClientSize.Width / (float)W, ClientSize.Height / (float)H);
        ox = (ClientSize.Width - W * scale) / 2; oy = (ClientSize.Height - H * scale) / 2;
        bgBmp = null; Invalidate();
    }
    void ToggleMax()
    {
        if (WindowState == FormWindowState.Maximized) WindowState = FormWindowState.Normal;
        else { MaximizedBounds = Screen.FromHandle(Handle).WorkingArea; WindowState = FormWindowState.Maximized; }
    }
    double introT = 0, lastT = 0, stepAnim = 0;
    Point dragFrom; bool dragging;
    readonly Font fTitle, fHead, fBody, fSmall, fMono, fBig, fBtn;

    // installer state
    int step = 0;                       // 0 discs, 1 destination, 2 installing, 3 done
    string disc1, disc2, dest, regionGuess, message = "", error = "";
    // the report (Report.cs): the last file that failed counts too, beside the two discs
    string lastFailed; Task<string> reportJob; Progress reportPr; string reportNote = "";
    Progress progress; CancellationTokenSource cancel; Task<Installed> job; Installed done;
    bool shortcut = true;
    double speedMBs; long speedBytes; double speedT;
    Bundle bundle;
    double? fixedT;

    // launcher state
    Installed inst; string root = Core.Root; Process game;
    string backend = "1", language = "pt-br";
    static readonly string[] LangCodes = { "pt-br", "en", "fr", "de", "it", "es", "ja", "ko" };
    static readonly string[] LangNames = { "PORTUGUÊS (BR)", "ENGLISH", "FRANÇAIS", "DEUTSCH", "ITALIANO", "ESPAÑOL", "日本語", "한국어" };

    public MainForm(bool setupMode)
    {
        setup = setupMode;
        Text = setup ? "MGSTT 2.1 | Instalador" : "MGSTT 2.1";
        FormBorderStyle = FormBorderStyle.None;
        StartPosition = FormStartPosition.CenterScreen;
        DoubleBuffered = true;
        SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
        BackColor = Color.FromArgb(5, 10, 13);
        AllowDrop = true;
        KeyPreview = true;
        using (var g = CreateGraphics()) scale = baseScale = g.DpiX / 96f;
        ClientSize = new Size((int)(W * scale), (int)(H * scale));
        try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch { }
        string head = FontExists("Bahnschrift") ? "Bahnschrift" : "Segoe UI";
        fBig = new Font(head, 40f, FontStyle.Bold, GraphicsUnit.Pixel);
        fTitle = new Font(head, 26f, FontStyle.Bold, GraphicsUnit.Pixel);
        fHead = new Font(head, 15f, FontStyle.Bold, GraphicsUnit.Pixel);
        fBtn = new Font(head, 14f, FontStyle.Bold, GraphicsUnit.Pixel);
        fBody = new Font("Segoe UI", 13f, FontStyle.Regular, GraphicsUnit.Pixel);
        fSmall = new Font("Segoe UI", 11f, FontStyle.Regular, GraphicsUnit.Pixel);
        fMono = new Font("Consolas", 11f, FontStyle.Regular, GraphicsUnit.Pixel);
        tick.Interval = 33;  // (30 a second; the motion is time-based, so it stays as fast)
        tick.Tick += (s, e) => Frame();
        tick.Start();
        if (setup)
        {
            try { bundle = Core.LoadBundle(); } catch (Exception e) { error = e.Message; }
            dest = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "Games", "MGSTT-2.1");
            // first screen: the language (the launcher's and the game's); MGSTT_UI_LANG=<code> skips it (tests)
            string forced = Lang.Saved(null);
            if (forced != null) { Lang.Code = language = forced; } else step = -1;
        }
        else
        {
            try
            {
                inst = Core.VerifyLayout(root);
                Core.Tidy(root);   // (2.1.3) installs from 2.1.0-2.1.2: shown again, readable names, README
                var ini = Core.ReadIni(Core.Safe(root, inst.profile + "\\settings.ini"));
                if (ini.TryGetValue("backend", out var b) && (b == "1" || b == "2")) backend = b;
                if (ini.TryGetValue("language", out var l) && LangCodes.Contains(l)) Lang.Code = language = l;
            }
            catch (Exception e) { error = e.Message; }
        }
    }

    static bool FontExists(string n) { using var f = new Font(n, 10f); return f.Name == n; }

    // ---------------- loop ----------------
    void Frame()
    {
        if (WindowState == FormWindowState.Minimized) return;
        double t = clock.Elapsed.TotalSeconds, dt = Math.Min(0.1, t - lastT);
        bool active = ActiveForm == this;
        if (!active && t - lastT < 0.08) return;        // ~12 fps in the background: light
        lastT = t;
        introT = Math.Min(1, introT + dt * 1.6);
        stepAnim += (step - stepAnim) * Math.Min(1, dt * 7);
        foreach (var h in hits)
        {
            bool over = h.Enabled && h.R.Contains(mouse);
            hover.TryGetValue(h.Id, out var v);
            hover[h.Id] = v + ((over ? 1f : 0f) - v) * (float)Math.Min(1, dt * 12);
        }
        if (job != null && progress != null)
        {
            if (t - speedT > 0.5)
            {
                long d = Interlocked.Read(ref progress.Done);
                speedMBs = speedT > 0 ? (d - speedBytes) / (t - speedT) / (1 << 20) : 0;
                speedBytes = d; speedT = t;
            }
            if (job.IsCompleted) FinishJob();
        }
        if (game != null && game.HasExited) { game = null; message = "Jogo encerrado."; WindowState = FormWindowState.Normal; Activate(); }
        Invalidate();
    }

    // ---------------- paint ----------------
    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        double t = fixedT ?? clock.Elapsed.TotalSeconds;
        long pBg = prof.ElapsedTicks;
        // the soft background at a third of the window, rendered at most 30 times a second and copied over
        // without blending; everything sharp (text, buttons) is drawn at full size over it
        if (bgBmp == null || t - bgT >= 1.0 / 30 || fixedT != null)
        {
            bgBmp = scene.Render(Math.Max(1, ClientSize.Width / 3), Math.Max(1, ClientSize.Height / 3), t, 0f);
            bgT = t;
        }
        long pScale = prof.ElapsedTicks;
        if (scene.Dib != IntPtr.Zero)
        {
            IntPtr hdc = g.GetHdc(), mdc = CreateCompatibleDC(hdc), old = SelectObject(mdc, scene.Dib);
            SetStretchBltMode(hdc, 4 /* HALFTONE: smooth */);
            SetBrushOrgEx(hdc, 0, 0, IntPtr.Zero);
            StretchBlt(hdc, 0, 0, ClientSize.Width, ClientSize.Height, mdc, 0, 0, scene.FrameW, scene.FrameH, 0x00CC0020 /* SRCCOPY */);
            SelectObject(mdc, old);
            DeleteDC(mdc);
            g.ReleaseHdc(hdc);
        }
        else
        {
            g.CompositingMode = CompositingMode.SourceCopy;
            g.InterpolationMode = InterpolationMode.Low;
            g.DrawImage(bgBmp, new Rectangle(0, 0, ClientSize.Width, ClientSize.Height));
            g.CompositingMode = CompositingMode.SourceOver;
        }
        g.CompositingQuality = CompositingQuality.HighSpeed;
        g.TranslateTransform(ox, oy);
        g.ScaleTransform(scale, scale);
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
        hits.Clear();
        float ease = (float)(1 - Math.Pow(1 - introT, 3));
        long p0 = prof.ElapsedTicks;
        DrawChrome(g, t, ease);
        long p1 = prof.ElapsedTicks;
        DrawHero(g, ease);
        long p2 = prof.ElapsedTicks;
        if (setup) DrawInstaller(g, t, ease); else DrawLauncher(g, t, ease);
        long p3 = prof.ElapsedTicks;
        DrawFooter(g);
        long p4 = prof.ElapsedTicks;
        if (profOn) { profN++; profBg += p0 - pScale; profR += pScale - pBg; profC += p1 - p0; profH += p2 - p1; profI += p3 - p2; profF += p4 - p3;
            if (profN == 60) { double f = 1000.0 / Stopwatch.Frequency / profN; File.AppendAllText(Path.Combine(Path.GetTempPath(), "mgstt-paint.txt"), $"render {profR*f:0.0} scale {profBg*f:0.0} chrome {profC*f:0.0} hero {profH*f:0.0} panel {profI*f:0.0} footer {profF*f:0.0} ms {ClientSize.Width}x{ClientSize.Height}\r\n"); profN = 0; profR = 0; profBg = profC = profH = profI = profF = 0; } }
    }

    void DrawChrome(Graphics g, double t, float ease)
    {
        using (var top = new SolidBrush(Color.FromArgb(150, 4, 9, 12))) g.FillRectangle(top, 0, 0, W, 58);
        using (var line = new Pen(Color.FromArgb(60, Scene.Teal), 1f)) g.DrawLine(line, 0, 58, W, 58);
        using (var red = new SolidBrush(Scene.Red)) g.FillRectangle(red, 0, 0, 4, H);
        Cube(g, 26, 12, 1.05f, t);
        Txt(g, "RICKUBIK", fTitle, Color.White, 74, 9);
        Txt(g, "MGSTT 2.1  ·  THE TWIN SNAKES  ·  PC", fMono, Color.FromArgb(160, Scene.Teal), 76, 37);
        Button(g, "min", new RectangleF(W - 140, 12, 38, 32), "—", false, true);
        Button(g, "max", new RectangleF(W - 96, 12, 38, 32), WindowState == FormWindowState.Maximized ? "❐" : "☐", false, true);
        Button(g, "close", new RectangleF(W - 52, 12, 38, 32), "✕", false, true, Scene.Red);
    }

    void DrawHero(Graphics g, float ease)
    {
        float x = 54 - (1 - ease) * 40;
        int a = (int)(255 * ease);
        Txt(g, "TACTICAL ESPIONAGE ACTION", fMono, Color.FromArgb(a * 2 / 3, Scene.Teal), x + 2, 104);
        Txt(g, "METAL GEAR", fBig, Color.FromArgb(a, 240, 244, 242), x, 122);
        Txt(g, "SOLID", fBig, Color.FromArgb(a, 240, 244, 242), x, 168);
        Txt(g, "THE TWIN SNAKES", fTitle, Color.FromArgb(a, Scene.Teal), x + 2, 222);
        using (var p = new Pen(Color.FromArgb(a, Scene.Red), 3f)) g.DrawLine(p, x + 2, 262, x + 2 + 80 * ease, 262);
        Txt(g, Lang.S(setup ? "PREPARAR OPERAÇÃO" : "CENTRAL DE OPERAÇÕES"), fHead, Color.FromArgb(a * 3 / 4, Color.White), x + 2, 276);
    }

    void DrawFooter(Graphics g)
    {
        using (var b = new SolidBrush(Color.FromArgb(160, 3, 7, 9))) g.FillRectangle(b, 0, H - 34, W, 34);
        string left = !string.IsNullOrEmpty(error) ? "■ " + Lang.S(error) : (!string.IsNullOrEmpty(message) ? "■ " + Lang.S(message) : Lang.S("■ Pronto."));
        // one line here (cut with "…"); the installer's panel shows a long error whole
        using (var fb = new SolidBrush(string.IsNullOrEmpty(error) ? Color.FromArgb(190, Scene.Ink) : Color.FromArgb(255, 255, 110, 110)))
        using (var sf = new StringFormat(StringFormatFlags.NoWrap) { Trimming = StringTrimming.EllipsisCharacter })
            g.DrawString(left, fSmall, fb, new RectangleF(22, H - 25, W - 200, 20), sf);
        TextRight(g, "LOCAL · 2.1", fMono, Color.FromArgb(120, Scene.Teal), W - 22, H - 24);
    }

    // glass panel on the right
    RectangleF Panel(Graphics g, float ease)
    {
        var r = new RectangleF(W - 520 + (1 - ease) * 60, 86, 486, H - 150);
        using (var path = Round(r, 10))
        {
            using (var b = new SolidBrush(Color.FromArgb((int)(170 * ease), 8, 16, 20))) g.FillPath(b, path);
            using (var p = new Pen(Color.FromArgb((int)(70 * ease), Scene.Teal), 1f)) g.DrawPath(p, path);
        }
        using (var red = new Pen(Color.FromArgb((int)(220 * ease), Scene.Red), 2f)) g.DrawLine(red, r.X + 18, r.Y, r.X + 90, r.Y);
        return r;
    }

    void DrawInstaller(Graphics g, double t, float ease)
    {
        var r = Panel(g, ease);
        float x = r.X + 28, y = r.Y + 26, w = r.Width - 56;
        // steps with an animated line
        string[] names = { Lang.S("DISCOS"), Lang.S("DESTINO"), Lang.S("INSTALAÇÃO") };
        for (int i = 0; i < 3; i++)
        {
            float sx = x + i * (w / 3f);
            bool on = step >= i;
            Txt(g, (i + 1).ToString("00"), fHead, on ? Scene.Teal : Color.FromArgb(90, 150, 160), sx, y);
            Txt(g, names[i], fSmall, on ? Color.White : Color.FromArgb(110, 140, 150), sx + 28, y + 3);
        }
        using (var p = new Pen(Color.FromArgb(50, Scene.Teal), 2f)) g.DrawLine(p, x, y + 26, x + w, y + 26);
        using (var p = new Pen(Scene.Teal, 2f)) g.DrawLine(p, x, y + 26, x + (float)(w * Math.Min(1, (stepAnim + 1) / 3.0)), y + 26);
        y += 52;
        if (step < 0) { DrawLanguagePick(g, t, x, y, w); return; }
        if (bundle == null) { Txt(g, "Instalador incompleto: falta a pasta payload.", fBody, Color.FromArgb(255, 150, 150), x, y); return; }
        if (step <= 1)
        {
            DiscSlot(g, Lang.S("DISCO 1"), disc1, "pick1", x, y, w); y += 74;
            DiscSlot(g, Lang.S("DISCO 2"), disc2, "pick2", x, y, w); y += 74;
            TxtBox(g, regionGuess != null ? Lang.S("Edição detectada: ") + regionGuess + Lang.S(" (confirmada pelo hash na instalação)") : Lang.S("Arraste as ISOs para a janela ou use PROCURAR. O par é achado sozinho."), fSmall, Color.FromArgb(170, Scene.Ink), x, y, w);
            y += 34;
            Txt(g, Lang.S("DESTINO (pasta nova)"), fSmall, Scene.Teal, x, y);
            y += 18;
            Field(g, dest ?? "", x, y, w - 112);
            Button(g, "pickdest", new RectangleF(x + w - 104, y - 2, 104, 30), Lang.S("ALTERAR"), false, true);
            y += 38;
            if (disc1 != null && disc2 != null && bundle != null)
            {
                try
                {
                    long need = Core.Candidates(bundle, disc1, disc2).Max(c => Core.NeededBytes(bundle, c, disc1, disc2));
                    var drive = new DriveInfo(Path.GetPathRoot(Path.GetFullPath(dest)));
                    Txt(g, Lang.F("Espaço: precisa de {0:0.0} GB · livre {1:0.0} GB em {2}", need / (1024.0 * 1024 * 1024), drive.AvailableFreeSpace / (1024.0 * 1024 * 1024), drive.Name), fSmall,
                         drive.AvailableFreeSpace > need ? Color.FromArgb(170, Scene.Ink) : Color.FromArgb(255, 150, 150), x, y);
                }
                catch (Exception ex) { if (string.IsNullOrEmpty(error)) TxtBox(g, Core.Friendly(ex), fSmall, Color.FromArgb(255, 150, 150), x, y, w); }
            }
            // what went wrong and what to do, whole, where the player is looking
            if (!string.IsNullOrEmpty(error))
            {
                var box = new RectangleF(x, y + 24, w, Math.Max(52, r.Bottom - 96 - (y + 24)));
                using (var bb = new SolidBrush(Color.FromArgb(90, 110, 14, 14))) g.FillRectangle(bb, box);
                using (var bp = new Pen(Color.FromArgb(210, 255, 110, 110), 1f)) g.DrawRectangle(bp, box.X, box.Y, box.Width, box.Height);
                using (var tb = new SolidBrush(Color.FromArgb(255, 255, 200, 200)))
                    g.DrawString(Lang.S(error) + (reportNote.Length > 0 ? "\n\n" + reportNote : ""), fSmall, tb, new RectangleF(box.X + 10, box.Y + 7, box.Width - 210, box.Height - 10));
                // one click: the dump's hashes, the error code and the versions, ready to send (Report.cs)
                string rl = reportJob != null ? Lang.F("GERANDO… {0:0}%", (reportPr?.Fraction ?? 0) * 100) : Lang.S("ENVIAR RELATÓRIO");
                Button(g, "report", new RectangleF(box.Right - 190, box.Y + 8, 180, 34), rl, false, reportJob == null, Color.FromArgb(255, 110, 110));
            }
            Toggle(g, "shortcut", Lang.S("Criar atalho na Área de Trabalho"), shortcut, x, r.Bottom - 74);
            bool ready = disc1 != null && disc2 != null && !string.IsNullOrWhiteSpace(dest);
            Button(g, "install", new RectangleF(r.Right - 28 - 170, r.Bottom - 84, 170, 48), Lang.S("INSTALAR  ›"), true, ready);
        }
        else if (step == 2)
        {
            double f = progress?.Fraction ?? 0;
            Txt(g, Lang.Phase(progress?.Phase) ?? "", fHead, Color.White, x, y + 6);
            y += 44;
            var bar = new RectangleF(x, y, w, 14);
            using (var b = new SolidBrush(Color.FromArgb(40, Scene.Teal))) g.FillRectangle(b, bar);
            var fill = new RectangleF(x, y, (float)(w * f), 14);
            if (fill.Width > 1)
                using (var b = new LinearGradientBrush(new RectangleF(x - 1, y, w + 2, 14), Scene.Teal, Color.FromArgb(94, 225, 126), 0f)) g.FillRectangle(b, fill);
            float sh = (float)((t * 0.6 % 1.0) * (w + 120) - 60);
            using (var b = new LinearGradientBrush(new RectangleF(x + sh - 60, y, 120, 14), Color.FromArgb(0, 255, 255, 255), Color.FromArgb(90, 255, 255, 255), 0f) { WrapMode = WrapMode.TileFlipX })
                g.FillRectangle(b, new RectangleF(x + Math.Max(0, sh - 60), y, Math.Max(0, Math.Min(fill.Width, sh + 60) - Math.Max(0, sh - 60)), 14));
            y += 28;
            long done = progress == null ? 0 : Interlocked.Read(ref progress.Done), total = progress?.Total ?? 1;
            double eta = speedMBs > 1 ? (total - done) / (1024.0 * 1024) / speedMBs : 0;
            Txt(g, $"{f * 100:0}%   ·   {done / (1024.0 * 1024 * 1024):0.00} / {total / (1024.0 * 1024 * 1024):0.00} GB   ·   {speedMBs:0} MB/s" + (eta > 0 ? Lang.F("   ·   faltam {0}", TimeSpan.FromSeconds(eta).ToString("m\\:ss")) : ""), fMono, Color.FromArgb(200, Scene.Ink), x, y);
            y += 40;
            TxtBox(g, Lang.S("Cada arquivo é conferido por SHA-256 enquanto é copiado. Nada fora da pasta nova é alterado."), fSmall, Color.FromArgb(150, Scene.Ink), x, y, w);
            Button(g, "cancel", new RectangleF(r.Right - 28 - 150, r.Bottom - 84, 150, 48), Lang.S("CANCELAR"), false, true);
        }
        else
        {
            Txt(g, Lang.S("OPERAÇÃO PRONTA"), fTitle, Color.FromArgb(94, 225, 126), x, y + 6);
            y += 50;
            Txt(g, Lang.S("Edição ") + done?.region + Lang.S(" instalada em:"), fBody, Color.White, x, y); y += 22;
            Field(g, dest, x, y, w); y += 44;
            Txt(g, Lang.S("Os saves ficam em Profile\\saves dentro dessa pasta."), fSmall, Color.FromArgb(170, Scene.Ink), x, y);
            Button(g, "openlauncher", new RectangleF(r.Right - 28 - 220, r.Bottom - 84, 220, 48), Lang.S("ABRIR O LAUNCHER  ›"), true, true);
            Button(g, "close2", new RectangleF(x, r.Bottom - 84, 120, 48), Lang.S("FECHAR"), false, true);
        }
    }

    void DrawLauncher(Graphics g, double t, float ease)
    {
        var r = Panel(g, ease);
        float x = r.X + 28, y = r.Y + 28, w = r.Width - 56;
        if (inst == null)
        {
            Txt(g, Lang.S("INSTALAÇÃO NÃO ENCONTRADA"), fHead, Color.FromArgb(255, 150, 150), x, y);
            Txt(g, Lang.S("Abra o launcher pela pasta onde o jogo foi instalado."), fBody, Scene.Ink, x, y + 30);
            return;
        }
        Txt(g, Lang.S("EDIÇÃO"), fSmall, Scene.Teal, x, y); y += 18;
        Txt(g, inst.region, fBig, Color.White, x - 2, y - 6);
        TextRight(g, RegionName(inst.region), fBody, Color.FromArgb(170, Scene.Ink), x + w, y + 18);
        y += 60;
        Txt(g, Lang.S("RENDERIZADOR"), fSmall, Scene.Teal, x, y); y += 20;
        Segment(g, "dx12", "DIRECTX 12", backend == "1", x, y, w / 2 - 5);
        Segment(g, "vk", "VULKAN", backend == "2", x + w / 2 + 5, y, w / 2 - 5);
        y += 58;
        Txt(g, Lang.S("IDIOMA"), fSmall, Scene.Teal, x, y); y += 20;
        int li = Math.Max(0, Array.IndexOf(LangCodes, language));
        Button(g, "langprev", new RectangleF(x, y, 40, 40), "‹", false, true);
        using (var path = Round(new RectangleF(x + 46, y, w - 92, 40), 6))
        using (var b = new SolidBrush(Color.FromArgb(120, 10, 22, 26))) g.FillPath(b, path);
        TextCenter(g, LangNames[li], fBtn, Color.White, x + w / 2, y + 11);
        Button(g, "langnext", new RectangleF(x + w - 40, y, 40, 40), "›", false, true);
        y += 64;
        Button(g, "saves", new RectangleF(x, y, (w - 10) / 2, 38), Lang.S("PASTA DE SAVES"), false, true);
        Button(g, "licenses", new RectangleF(x + (w + 10) / 2, y, (w - 10) / 2, 38), Lang.S("LICENÇAS"), false, true);
        // play: big, with a slow pulse
        bool running = game != null;
        var pr = new RectangleF(x, r.Bottom - 96, w, 62);
        float pulse = running ? 0 : (float)(0.5 + 0.5 * Math.Sin(t * 2.4));
        using (var glow = new Pen(Color.FromArgb((int)(40 + 60 * pulse), Scene.Teal), 6f)) using (var gp = Round(pr, 8)) g.DrawPath(glow, gp);
        Button(g, "play", pr, Lang.S(running ? "EM OPERAÇÃO…" : "JOGAR  ›"), true, !running);
    }


    // the installer's first screen: one language for the installer, the launcher and the game
    void DrawLanguagePick(Graphics g, double t, float x, float y, float w)
    {
        // the title cycles through the eight languages (the player may read none of the others)
        int ti = (int)(t / 1.8) % Lang.PickTitle.Length; double ph = t / 1.8 - Math.Floor(t / 1.8);
        int a = (int)(255 * Math.Min(1, Math.Min(ph * 6, (1 - ph) * 6)));
        Txt(g, Lang.PickTitle[ti], fTitle, Color.FromArgb(a, Color.White), x, y - 4);
        Txt(g, "LANGUAGE  ·  IDIOMA  ·  LANGUE  ·  SPRACHE  ·  言語  ·  언어", fMono, Color.FromArgb(150, Scene.Teal), x, y + 30);
        y += 62;
        float bw = (w - 12) / 2, bh = 46;
        for (int i = 0; i < Lang.Codes.Length; i++)
        {
            var r = new RectangleF(x + (i % 2) * (bw + 12), y + (i / 2) * (bh + 10), bw, bh);
            Button(g, "lang" + i, r, Lang.Names[i], i == 0, true);
        }
        TxtBox(g, "Vale para o launcher e para o jogo. Dá para trocar depois em Configurações.\nApplies to the launcher and the game. You can change it later in Settings.", fSmall, Color.FromArgb(160, Scene.Ink), x, y + 4 * (bh + 10) + 8, w);
    }

    static string RegionName(string r) => Lang.S(r == "PAL" ? "Europa" : r == "USA" ? "América do Norte" : r == "JAP" ? "Japão" : r == "KO" ? "Coreia" : r);

    // ---------------- widgets ----------------
    // the size of a chosen disc file (a split dump: all its parts), read once and not on every frame
    readonly Dictionary<string, long> slotBytes = new Dictionary<string, long>(StringComparer.OrdinalIgnoreCase);
    long SlotBytes(string p)
    {
        if (!slotBytes.TryGetValue(p, out long n))
        {
            var parts = DiscImage.Parts(p);
            n = parts == null ? new FileInfo(p).Length : parts.Sum(x => new FileInfo(x).Length);
            slotBytes[p] = n;
        }
        return n;
    }
    void DiscSlot(Graphics g, string label, string path, string id, float x, float y, float w)
    {
        Txt(g, label, fSmall, Scene.Teal, x, y);
        Field(g, path == null ? "—" : Path.GetFileName(path), x, y + 18, w - 112);
        Button(g, id, new RectangleF(x + w - 104, y + 16, 104, 30), Lang.S("PROCURAR"), false, true);
        if (path != null)
            try { var (gid, n) = Core.Header(path); Txt(g, gid + Lang.S(" · disco ") + (n + 1) + " · " + SlotBytes(path) / (1 << 20) + " MB", fMono, Color.FromArgb(140, Scene.Ink), x, y + 50); } catch { }
    }

    void Field(Graphics g, string s, float x, float y, float w)
    {
        using (var path = Round(new RectangleF(x, y, w, 28), 4))
        {
            using (var b = new SolidBrush(Color.FromArgb(130, 6, 14, 17))) g.FillPath(b, path);
            using (var p = new Pen(Color.FromArgb(50, Scene.Teal), 1f)) g.DrawPath(p, path);
        }
        var fmt = new StringFormat { Trimming = StringTrimming.EllipsisPath, FormatFlags = StringFormatFlags.NoWrap };
        using var br = new SolidBrush(Scene.Ink);
        g.DrawString(s, fBody, br, new RectangleF(x + 8, y + 5, w - 14, 20), fmt);
    }

    void Toggle(Graphics g, string id, string label, bool on, float x, float y)
    {
        var box = new RectangleF(x, y, 20, 20);
        hits.Add(new Hit { R = new RectangleF(x, y - 4, 300, 28), Id = id });
        using (var p = new Pen(Scene.Teal, 1.5f)) g.DrawRectangle(p, box.X, box.Y, box.Width, box.Height);
        if (on) using (var b = new SolidBrush(Scene.Teal)) g.FillRectangle(b, box.X + 4, box.Y + 4, 12, 12);
        Txt(g, label, fBody, Scene.Ink, x + 30, y + 1);
    }

    void Segment(Graphics g, string id, string label, bool on, float x, float y, float w)
    {
        var r = new RectangleF(x, y, w, 42);
        hits.Add(new Hit { R = r, Id = id });
        hover.TryGetValue(id, out var hv);
        using (var path = Round(r, 6))
        {
            using (var b = new SolidBrush(on ? Color.FromArgb(200, 18, 58, 60) : Color.FromArgb((int)(110 + 60 * hv), 10, 22, 26))) g.FillPath(b, path);
            using (var p = new Pen(on ? Scene.Teal : Color.FromArgb(60, Scene.Teal), on ? 2f : 1f)) g.DrawPath(p, path);
        }
        TextCenter(g, label, fBtn, on ? Color.White : Color.FromArgb(180, Scene.Ink), x + w / 2, y + 12);
    }

    void Button(Graphics g, string id, RectangleF r, string label, bool primary, bool enabled, Color? accent = null)
    {
        hits.Add(new Hit { R = r, Id = id, Enabled = enabled });
        hover.TryGetValue(id, out var hv);
        Color ac = accent ?? Scene.Teal;
        float down = pressed == id && r.Contains(mouse) ? 1 : 0;
        var rr = new RectangleF(r.X + down, r.Y + down, r.Width - 2 * down, r.Height - 2 * down);
        using (var path = Round(rr, 6))
        {
            Color fill = !enabled ? Color.FromArgb(70, 20, 30, 34)
                : primary ? Color.FromArgb((int)(170 + 70 * hv), (int)(16 + 20 * hv), (int)(110 + 60 * hv), (int)(104 + 60 * hv))
                : Color.FromArgb((int)(120 + 80 * hv), 12, 26, 30);
            using (var b = new SolidBrush(fill)) g.FillPath(b, path);
            using (var p = new Pen(enabled ? Color.FromArgb((int)(90 + 160 * hv), ac) : Color.FromArgb(40, ac), 1.2f)) g.DrawPath(p, path);
        }
        TextCenter(g, label, primary ? fHead : fBtn, enabled ? Color.White : Color.FromArgb(90, 200, 200, 200), rr.X + rr.Width / 2, rr.Y + rr.Height / 2 - (primary ? 9 : 8));
    }

    static void Cube(Graphics g, float x, float y, float s, double t)
    {
        Color[] colors = { Color.FromArgb(42, 218, 212), Color.FromArgb(94, 225, 126), Color.FromArgb(159, 92, 235) };
        PointF[][] faces = {
            new[] { new PointF(x, y + 8 * s), new PointF(x + 15 * s, y), new PointF(x + 30 * s, y + 8 * s), new PointF(x + 15 * s, y + 16 * s) },
            new[] { new PointF(x, y + 8 * s), new PointF(x + 15 * s, y + 16 * s), new PointF(x + 15 * s, y + 33 * s), new PointF(x, y + 25 * s) },
            new[] { new PointF(x + 15 * s, y + 16 * s), new PointF(x + 30 * s, y + 8 * s), new PointF(x + 30 * s, y + 25 * s), new PointF(x + 15 * s, y + 33 * s) } };
        for (int f = 0; f < 3; f++)
        {
            var q = faces[f];
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++)
                {
                    PointF Pt(float a, float b) => new PointF(q[0].X + (q[1].X - q[0].X) * a + (q[3].X - q[0].X) * b, q[0].Y + (q[1].Y - q[0].Y) * a + (q[3].Y - q[0].Y) * b);
                    var r = new[] { Pt((i + .06f) / 3, (j + .06f) / 3), Pt((i + .94f) / 3, (j + .06f) / 3), Pt((i + .94f) / 3, (j + .94f) / 3), Pt((i + .06f) / 3, (j + .94f) / 3) };
                    // a light sweep travels over the stickers
                    double wave = Math.Sin(t * 1.6 - (f * 3 + i + j) * 0.55);
                    int alpha = (int)(185 + 60 * Math.Max(0, wave) + ((i + j) % 2) * 10);
                    using var br = new SolidBrush(Color.FromArgb(Math.Min(255, alpha), colors[f]));
                    g.FillPolygon(br, r);
                }
        }
    }

    static GraphicsPath Round(RectangleF r, float rad)
    {
        var p = new GraphicsPath();
        float d = rad * 2;
        p.AddArc(r.X, r.Y, d, d, 180, 90); p.AddArc(r.Right - d, r.Y, d, d, 270, 90);
        p.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90); p.AddArc(r.X, r.Bottom - d, d, d, 90, 90);
        p.CloseFigure();
        return p;
    }

    static void Txt(Graphics g, string s, Font f, Color c, float x, float y) { using var b = new SolidBrush(c); g.DrawString(s, f, b, x, y); }
    // (texto longo: quebra dentro da largura do painel)
    static void TxtBox(Graphics g, string s, Font f, Color c, float x, float y, float w) { using var b = new SolidBrush(c); g.DrawString(s, f, b, new RectangleF(x, y, w, 200)); }
    static void TextRight(Graphics g, string s, Font f, Color c, float x, float y) { var sz = g.MeasureString(s, f); Txt(g, s, f, c, x - sz.Width, y); }
    static void TextCenter(Graphics g, string s, Font f, Color c, float x, float y) { var sz = g.MeasureString(s, f); Txt(g, s, f, c, x - sz.Width / 2, y); }

    // ---------------- input ----------------
    PointF Logical(Point p) => new PointF((p.X - ox) / scale, (p.Y - oy) / scale);

    protected override void OnMouseMove(MouseEventArgs e)
    {
        mouse = Logical(e.Location);
        if (dragging) { var s = PointToScreen(e.Location); Location = new Point(s.X - dragFrom.X, s.Y - dragFrom.Y); }
        Cursor = hits.Any(h => h.Enabled && h.R.Contains(mouse)) ? Cursors.Hand : Cursors.Default;
    }
    protected override void OnMouseLeave(EventArgs e) { mouse = new PointF(-1, -1); }
    protected override void OnMouseDown(MouseEventArgs e)
    {
        mouse = Logical(e.Location);
        var h = hits.LastOrDefault(x => x.R.Contains(mouse));
        if (h != null) { pressed = h.Enabled ? h.Id : null; return; }
        if (mouse.Y < 58 && e.Clicks >= 2) { ToggleMax(); return; }  // (double click on the bar)
        if (mouse.Y < 58 && WindowState == FormWindowState.Normal) { dragging = true; dragFrom = e.Location; }
    }
    protected override void OnMouseUp(MouseEventArgs e)
    {
        dragging = false;
        mouse = Logical(e.Location);
        var h = hits.LastOrDefault(x => x.R.Contains(mouse));
        string id = pressed; pressed = null;
        if (h != null && h.Enabled && h.Id == id) Act(id);
    }
    protected override void OnKeyDown(KeyEventArgs e)
    {
        if (e.KeyCode == Keys.Escape) { if (job == null) Close(); }
        else if (e.KeyCode == Keys.Enter) { if (setup && step >= 0 && step <= 1) Act("install"); else if (!setup) Act("play"); else if (step == 3) Act("openlauncher"); }
    }
    protected override void OnDragEnter(DragEventArgs e) { e.Effect = setup && step >= 0 && step <= 1 && e.Data.GetDataPresent(DataFormats.FileDrop) ? DragDropEffects.Copy : DragDropEffects.None; }
    protected override void OnDragDrop(DragEventArgs e)
    {
        foreach (var f in (string[])e.Data.GetData(DataFormats.FileDrop))
            if (Directory.Exists(f)) TakeFolder(f); else TakeDisc(f);
    }
    // (13/12) a folder dropped on the window: the disc images in it (a part after part0 is a piece of its disc)
    void TakeFolder(string f)
    {
        foreach (var g in Directory.EnumerateFiles(f).OrderBy(x => x, StringComparer.OrdinalIgnoreCase))
            if (Array.IndexOf(DiscImage.Extensions, Path.GetExtension(g).ToLowerInvariant()) >= 0 && !DiscImage.IsLaterPart(g))
                try { var (_, n) = Core.Header(g); if ((n == 0 && disc1 == null) || (n == 1 && disc2 == null)) TakeDisc(g); } catch { }
        if (disc1 == null && disc2 == null) error = Err.Prefix(103) + Lang.S("Nenhuma imagem de disco do jogo nessa pasta.");
    }
    bool snapDone, snapping;
    protected override void OnFormClosing(FormClosingEventArgs e)
    {
        if (job != null && !job.IsCompleted)
        {
            if (MessageBox.Show(this, Lang.S("Cancelar a instalação em andamento?"), "MGSTT 2.1", MessageBoxButtons.YesNo) != DialogResult.Yes) { e.Cancel = true; return; }
            cancel.Cancel();
            try { job.Wait(5000); } catch { }
        }
        // closing turns the window to dust (SnapClose.cs, our own); MGSTT_SNAP=0: plain close
        if (!snapDone && e.CloseReason == CloseReason.UserClosing && SnapClose.Enabled)
        {
            if (snapping) { snapDone = true; base.OnFormClosing(e); return; }  // (a second close while the dust plays: close now)
            e.Cancel = true;
            snapping = true;
            try { tick.Stop(); } catch { }
            BeginInvoke(new Action(() => SnapClose.Run(this, () => { snapDone = true; try { Close(); } catch { } })));  // (after this close request returns)
            return;
        }
        base.OnFormClosing(e);
    }

    void TakeDisc(string f)
    {
        reportNote = "";
        try
        {
            f = DiscImage.Main(f);  // (a split dump: its part0)
            DiscCheck.Inspect(f);
            var (gid, n) = Core.Header(f);
            if (n == 0) disc1 = f; else if (n == 1) disc2 = f; else throw Err.E(106, Lang.S("Não parece um disco do jogo"));
            if (n == 0 && disc2 == null) disc2 = Core.FindPartner(f);
            if (n == 1 && disc1 == null) disc1 = Core.FindPartner(f);
            regionGuess = null; error = "";
            if (disc1 != null && disc2 != null && bundle != null)
            {
                var c = Core.Candidates(bundle, disc1, disc2);
                regionGuess = string.Join(" / ", c.Select(x => x.region));
            }
            step = disc1 != null && disc2 != null ? 1 : 0;
        }
        catch (Exception ex) { error = Core.Friendly(ex); lastFailed = f; }
    }

    // the error's code, from the text Core.Friendly made ("E113 · ...")
    static int CodeIn(string e)
    {
        if (e != null && e.Length > 5 && e[0] == 'E' && int.TryParse(e.Substring(1, 3), out int c)) return c;
        return 0;
    }

    void StartReport()
    {
        if (reportJob != null) return;
        reportPr = new Progress(); reportNote = Lang.S("Lendo os discos para o relatório (cerca de 1 minuto)…");
        string err = Lang.S(error); int code = CodeIn(err);
        var files = new[] { disc1, disc2, lastFailed };
        var pr = reportPr;
        reportJob = Task.Run(() => Report.Build(files, err, code, pr, CancellationToken.None));
        reportJob.ContinueWith(t => BeginInvoke(new Action(() =>
        {
            reportJob = null;
            if (t.IsFaulted) { reportNote = Core.Friendly(t.Exception); return; }
            bool copied = false;
            try { Clipboard.SetText(t.Result); copied = true; } catch { }
            try { File.WriteAllText(Path.Combine(Path.GetTempPath(), "MGSTT-report.txt"), t.Result, new UTF8Encoding(false)); } catch { }
            try { Process.Start(new ProcessStartInfo(Report.IssueUrl(t.Result, code)) { UseShellExecute = true }); }
            catch { }
            reportNote = copied ? Lang.S("Relatório pronto e copiado. A página do GitHub abriu com ele preenchido: confira e clique em Submit new issue. Se não abriu, cole (Ctrl+V) numa issue nova.")
                                : Lang.S("Relatório pronto. A página do GitHub abriu com ele preenchido: confira e clique em Submit new issue.");
        })));
    }

    void Act(string id)
    {
        if (id == "report") { StartReport(); return; }
        error = "";
        try
        {
            switch (id)
            {
                case "close": case "close2": Close(); break;
                case "min": WindowState = FormWindowState.Minimized; break;
                case "max": ToggleMax(); break;
                case "pick1":
                case "pick2":
                    using (var d = new OpenFileDialog { Filter = Lang.S("Imagens de disco") + " (*.iso;*.gcm;*.rvz;*.wia;*.gcz;*.ciso)|*.iso;*.gcm;*.rvz;*.wia;*.gcz;*.ciso|" + Lang.S("Todos os arquivos") + "|*.*", Title = Lang.S(id == "pick1" ? "Disco 1" : "Disco 2") })
                        if (d.ShowDialog(this) == DialogResult.OK) TakeDisc(d.FileName);
                    break;
                case "pickdest":
                    using (var d = new FolderBrowserDialog { Description = Lang.S("Onde instalar (uma pasta MGSTT-2.1 nova é criada dentro)") })
                        if (d.ShowDialog(this) == DialogResult.OK) dest = Path.Combine(d.SelectedPath, "MGSTT-2.1");
                    break;
                case "shortcut": shortcut = !shortcut; break;
                case "install":
                    if (disc1 == null || disc2 == null) { error = "Escolha os dois discos"; break; }
                    progress = new Progress(); cancel = new CancellationTokenSource();
                    speedBytes = 0; speedT = 0; speedMBs = 0;
                    string d1 = disc1, d2 = disc2, to = dest;
                    job = Task.Run(() => Core.Install(to, d1, d2, progress, cancel.Token));
                    step = 2;
                    break;
                case "cancel": cancel?.Cancel(); message = "Cancelando…"; break;
                case "lang0": case "lang1": case "lang2": case "lang3": case "lang4": case "lang5": case "lang6": case "lang7":
                    Lang.Code = language = Lang.Codes[id[4] - '0']; step = 0; UiSound.Play(UiSound.Kind.Choose); break;
                case "openlauncher":
                    Process.Start(new ProcessStartInfo(Path.Combine(dest, "MGSTT.exe")) { WorkingDirectory = dest, UseShellExecute = true });
                    Close();
                    break;
                case "dx12": backend = "1"; break;
                case "vk": backend = "2"; break;
                case "langprev": language = LangCodes[(Array.IndexOf(LangCodes, language) + LangCodes.Length - 1) % LangCodes.Length]; break;
                case "langnext": language = LangCodes[(Array.IndexOf(LangCodes, language) + 1) % LangCodes.Length]; break;
                case "saves":
                    string sv = Core.Safe(root, inst.profile + "\\saves");
                    Directory.CreateDirectory(sv);
                    Process.Start("explorer.exe", "\"" + sv + "\"");
                    break;
                case "licenses":
                    string lic = Path.Combine(root, "LICENCAS");
                    if (Directory.Exists(lic)) Process.Start("explorer.exe", "\"" + lic + "\""); else error = Lang.S("Pasta LICENCAS não encontrada");
                    break;
                case "play":
                    if (inst == null || game != null) break;
                    game = Core.Launch(root, inst, backend, language);
                    message = "Em operação. O launcher volta quando o jogo fechar.";
                    WindowState = FormWindowState.Minimized;
                    break;
            }
        }
        catch (Exception ex) { error = Core.Friendly(ex); }
    }

    void FinishJob()
    {
        var j = job; job = null;
        if (j.IsFaulted)
        {
            var ex = j.Exception.InnerExceptions.First();
            error = ex is OperationCanceledException ? "Instalação cancelada: nada foi deixado no destino." : Core.Friendly(ex);
            step = 1;
        }
        else if (j.IsCanceled) { error = "Instalação cancelada: nada foi deixado no destino."; step = 1; }
        else
        {
            done = j.Result; step = 3; message = "Instalação concluída e conferida.";
            if (shortcut) try { Core.DesktopShortcut(dest, done); message = Lang.S(message) + Lang.S(" Atalho criado na Área de Trabalho."); } catch (Exception ex) { error = Lang.S("Atalho: ") + ex.Message; }
        }
    }

    // (review) render one picture off screen: --snapshot <png> <setup|launcher> <seconds> [disc1 disc2 | progress]
    public void Snapshot(string png, double t, string[] extra)
    {
        fixedT = t; introT = 1; stepAnim = step;
        // (tutoriais) MGSTT_SHOT_DEST=<pasta>: o destino mostrado (o padrão é a pasta do usuário: nada pessoal nas imagens)
        string shotDest = Environment.GetEnvironmentVariable("MGSTT_SHOT_DEST");
        if (!string.IsNullOrEmpty(shotDest)) dest = shotDest;
        if (extra.Length >= 2 && File.Exists(extra[0])) { TakeDisc(extra[0]); TakeDisc(extra[1]); stepAnim = step; }
        if (extra.Length >= 1 && Directory.Exists(extra[0])) { TakeFolder(extra[0]); stepAnim = step; }  // (tests: a dropped folder)
        if (extra.Length >= 1 && extra[0] == "progress")
        {
            progress = new Progress { Total = 14L << 30, Done = 6L << 30, Phase = "Instalando a edição USA" };
            speedMBs = 412; step = 2; stepAnim = 2;
        }
        if (extra.Length >= 1 && extra[0] == "done") { done = new Installed { region = "USA" }; step = 3; stepAnim = 3; }
        if (extra.Length >= 1 && extra[0] == "hover") mouse = new PointF(W - 300, H - 130);
        using var bmp = new Bitmap(ClientSize.Width, ClientSize.Height);
        CreateControl();
        DrawToBitmap(bmp, new Rectangle(Point.Empty, ClientSize));
        bmp.Save(png, System.Drawing.Imaging.ImageFormat.Png);
    }

    protected override void Dispose(bool disposing) { if (disposing) { tick.Dispose(); scene.Dispose(); } base.Dispose(disposing); }
}

static class Program
{
    [DllImport("user32.dll")] static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr h, int cmd);
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr h);

    public static void LogError(Exception e)
    {
        try { File.AppendAllText(Path.Combine(Path.GetTempPath(), "mgstt-launcher-erro.txt"), DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss") + " " + e + "\r\n\r\n"); } catch { }
    }

    [STAThread]
    static int Main(string[] args)
    {
        try
        {
            if (args.Length == 1 && args[0] == "--selftest")
            {
                try { Core.Safe(Core.Root, "..\\escape"); return 3; } catch (IOException) { }
                if (HelixTable.Phase.Length != 128) return 4;
                return 0;
            }
            if (args.Length == 2 && args[0] == "--verify-layout") { Core.VerifyLayout(args[1]); return 0; }
            // (tests) --tidy <installation>: what the launcher does to an installation when it opens
            if (args.Length == 2 && args[0] == "--tidy") { Core.VerifyLayout(args[1]); Core.Tidy(args[1]); return 0; }
            // (tests) --launch-test <installation> <seconds>: the PLAY button's own launch, silent and off screen, closed after
            if (args.Length == 3 && args[0] == "--launch-test")
            {
                var inst = Core.VerifyLayout(args[1]);
                Core.TestEnv = new Dictionary<string, string> { ["SDL_AUDIO_DRIVER"] = "dummy", ["R2_NO_AUDIO"] = "1", ["R2_BACKGROUND"] = "1",
                                                               ["R2_WINDOW"] = "960x540", ["R2_NO_EXIT_CONFIRM"] = "1" };
                using var g = Core.Launch(args[1], inst, "1", "pt-br");
                bool exited = g.WaitForExit(int.Parse(args[2]) * 1000);
                if (!exited) { try { g.Kill(); } catch { } return 0; }
                return 10 + g.ExitCode;
            }
            // (tests) --apply-update <installation> <manifest.json>: Updater.Apply without the window
            if (args.Length == 3 && args[0] == "--apply-update")
            {
                var m = Core.Json.Deserialize<UpdateManifest>(File.ReadAllText(args[2]));
                string err = Updater.Apply(args[1], Core.VerifyLayout(args[1]), m, null);
                Console.Error.WriteLine(err ?? ("ok " + Updater.InstalledVersion(args[1])));
                return err == null ? 0 : 3;
            }
            // (tests, publicar_update.py testar) --update-now <installation>: the launcher's whole path, check + apply, no window
            if (args.Length == 2 && args[0] == "--update-now")
            {
                var m = Updater.CheckAsync(args[1], true).Result;
                if (m == null) { Console.Error.WriteLine("nenhuma atualização mais nova"); return 4; }
                string err = Updater.Apply(args[1], Core.VerifyLayout(args[1]), m, null);
                Console.Error.WriteLine(err ?? ("ok " + Updater.InstalledVersion(args[1])));
                return err == null ? 0 : 3;
            }
            // (tests) --disc-content <iso>: the content key of a disc (DiscCheck.Known); --check-disc <iso>: the checks
            // the installer runs when a disc is chosen; MGSTT_UI_LANG picks the language of the answer
            if (args.Length == 3 && args[0] == "--pack-art") { LauncherArt.Pack(args[1], args[2]); return 0; }
            if (args.Length == 2 && args[0] == "--disc-sha")
            {
                var sw = System.Diagnostics.Stopwatch.StartNew();
                using var ds = DiscImage.Open(args[1]); using var sh = SHA256.Create();
                var hb = new byte[1 << 20]; long tot = 0; int k;
                while ((k = ds.Read(hb, 0, hb.Length)) > 0) { sh.TransformBlock(hb, 0, k, null, 0); tot += k; }
                sh.TransformFinalBlock(hb, 0, 0);
                Console.Out.WriteLine(BitConverter.ToString(sh.Hash).Replace("-", "").ToLowerInvariant() + " " + tot + " " + sw.ElapsedMilliseconds + "ms");
                return 0;
            }
            // the installer's report, written to the console: --report <disc> [disc...]
            if (args.Length >= 2 && args[0] == "--report")
            {
                Lang.Code = Lang.Saved(null) ?? "pt-br";
                Console.Out.Write(Report.Build(args.Skip(1), null, 0, null, CancellationToken.None));
                return 0;
            }
            if (args.Length == 2 && args[0] == "--disc-content") { Console.Out.WriteLine(DiscCheck.Content(args[1], null, CancellationToken.None)); return 0; }
            if (args.Length == 2 && args[0] == "--check-disc")
            {
                Lang.Code = Lang.Saved(null) ?? "pt-br";
                try { DiscCheck.Inspect(args[1]); Console.Out.WriteLine("ok"); return 0; }
                catch (Exception e) { Console.Out.WriteLine(Core.Friendly(e)); return 5; }
            }
            if (args.Length == 4 && args[0] == "--install-local")
            {
                var pr = new Progress();
                Lang.Code = Lang.Saved(null) ?? "pt-br";
                var t = Task.Run(() => Core.Install(args[1], args[2], args[3], pr, CancellationToken.None));
                try { while (!t.Wait(2000)) Console.Error.WriteLine($"{pr.Phase} {pr.Fraction * 100:0}%"); }
                catch (AggregateException e) { Console.Out.WriteLine(Core.Friendly(e.InnerExceptions.First())); return 5; }
                Console.Out.WriteLine("ok " + t.Result.region);
                return 0;
            }
            if (args.Length >= 4 && args[0] == "--snapshot")
            {
                using var f = new MainForm(args[2] == "setup");
                f.Snapshot(args[1], double.Parse(args[3], System.Globalization.CultureInfo.InvariantCulture), args.Skip(4).ToArray());
                return 0;
            }
            // any error the window's events raise is written down (%TEMP%\mgstt-launcher-erro.txt) instead of a dialog
            Application.SetUnhandledExceptionMode(UnhandledExceptionMode.CatchException);
            Application.ThreadException += (s2, e2) => LogError(e2.Exception);
            AppDomain.CurrentDomain.UnhandledException += (s2, e2) => LogError(e2.ExceptionObject as Exception);
            SetProcessDPIAware();
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            bool setup = Path.GetFileNameWithoutExtension(Application.ExecutablePath).StartsWith("Instalar", StringComparison.OrdinalIgnoreCase);
            // The visual launcher (LauncherVisual.cs); the installer keeps its own window. --old-launcher: the earlier one.
            if (setup || args.Contains("--old-launcher")) Application.Run(new MainForm(setup));
            else
            {
                // one launcher per installation: a second start brings the first to the front
                bool first;
                using (var one = new Mutex(true, "Local\\MGSTT21-Launcher-" + Core.Root.ToLowerInvariant().GetHashCode().ToString("X8"), out first))
                {
                    if (!first)
                    {
                        foreach (var q in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(Application.ExecutablePath)))
                            if (q.Id != Process.GetCurrentProcess().Id && q.MainWindowHandle != IntPtr.Zero) { ShowWindow(q.MainWindowHandle, 9); SetForegroundWindow(q.MainWindowHandle); }
                        return 0;
                    }
                    Application.Run(new LauncherVisual(args.Length == 1 && args[0] == "--preview"));
                }
            }
            return 0;
        }
        catch (Exception e)
        {
            if (args.Length > 0) { Console.Error.WriteLine(e.GetBaseException().Message); return 2; }
            MessageBox.Show(e.Message, "MGSTT 2.1");
            return 2;
        }
    }
}
