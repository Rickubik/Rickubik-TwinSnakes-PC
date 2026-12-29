// MGSTT 2.1 - the shared core: the install's paths and store, the disc headers, plain-words errors, the bundle.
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

static partial class Core
{
    public static readonly string Root = AppDomain.CurrentDomain.BaseDirectory;
    public static readonly JavaScriptSerializer Json = new JavaScriptSerializer { MaxJsonLength = int.MaxValue };
    public static readonly string[] Regions = { "PAL", "USA", "JAP", "KO" };

    // SHA-256 by Windows' own library, which has the processor's instructions for it where there are any. The .NET one
    // (SHA256.Create) is several times slower, and an install puts every byte through it once or twice.
    public static SHA256 Sha()
    {
        try
        {
            return new SHA256Cng();
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
            return SHA256.Create();
        }
    }

    // Whether the disk a path is on has to seek (a hard disk): there one thing at a time is the fastest. An SSD takes
    // several. When Windows cannot tell, as a hard disk.
    [StructLayout(LayoutKind.Sequential)]
    struct PropertyQuery
    {
        public int Id, Type;
        public byte More;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct SeekPenalty
    {
        public uint Version, Size;
        [MarshalAs(UnmanagedType.U1)]
        public bool Seeks;
    }
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern Microsoft.Win32.SafeHandles.SafeFileHandle CreateFileW(string name, uint access, uint share,
                                                                         IntPtr security, uint disposition, uint flags,
                                                                         IntPtr template);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool DeviceIoControl(Microsoft.Win32.SafeHandles.SafeFileHandle device, uint code,
                                       ref PropertyQuery query, int querySize, ref SeekPenalty answer, int answerSize,
                                       out int got, IntPtr overlapped);
    public static bool Seeks(string path)
    {
        string forced = Environment.GetEnvironmentVariable("MGSTT_INSTALL_LANES");  // (the lab: 1 as on a hard disk)
        if (!string.IsNullOrEmpty(forced)) return forced == "1";
        try
        {
            string root = Path.GetPathRoot(Path.GetFullPath(path)).TrimEnd('\\');
            using var h = CreateFileW("\\\\.\\" + root, 0, 3, IntPtr.Zero, 3, 0, IntPtr.Zero);
            if (h.IsInvalid) return true;
            var q = new PropertyQuery { Id = 7 };  // StorageDeviceSeekPenaltyProperty
            var a = new SeekPenalty();
            return !DeviceIoControl(h, 0x2D1400, ref q, Marshal.SizeOf(q), ref a, Marshal.SizeOf(a), out _,
                                    IntPtr.Zero) ||
                   a.Seeks;
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
            return true;
        }
    }

    static void RejectReparsePoint(string path)
    {
        FileAttributes attributes;
        try
        {
            attributes = File.GetAttributes(path);
        }
        catch (FileNotFoundException)
        {
            return;
        }
        catch (DirectoryNotFoundException)
        {
            return;
        }
        if ((attributes & FileAttributes.ReparsePoint) != 0)
            throw new IOException("Reparse points are not permitted in installation paths.");
    }

    public static string Safe(string root, string p)
    {
        if (string.IsNullOrWhiteSpace(p) || Path.IsPathRooted(p) || p.IndexOf(':') >= 0)
            throw new IOException("Invalid relative path.");
        string[] parts = p.Replace('/', '\\').Split('\\');
        foreach (string part in parts)
        {
            if (part.Length == 0 || part == "." || part == ".." || part.EndsWith(".") || part.EndsWith(" ") ||
                part.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0)
                throw new IOException("Invalid installation path component.");
            string device = part.Split('.') [0].TrimEnd(' ').ToUpperInvariant();
            if (device == "CON" || device == "PRN" || device == "AUX" || device == "NUL" || device == "CONIN$" ||
                device == "CONOUT$" ||
                (device.Length == 4 && (device.StartsWith("COM") || device.StartsWith("LPT")) &&
                 "123456789???".IndexOf(device[3]) >= 0))
                throw new IOException("Reserved Windows device name.");
        }
        string r = Path.GetFullPath(root).TrimEnd('\\') + "\\";
        string full = Path.GetFullPath(Path.Combine(r, p));
        if (!full.StartsWith(r, StringComparison.OrdinalIgnoreCase))
            throw new IOException("Path outside installation.");
        string current = r;
        RejectReparsePoint(current);
        foreach (string part in parts)
        {
            current = Path.Combine(current, part);
            RejectReparsePoint(current);
        }
        return full;
    }

    // Runtime resources use readable directory names. Legacy layouts are migrated by Tidy.
    // The launcher passes explicit resource locations to the game.
    static readonly string[][] StoreMap = { new[] { "Data\\mods\\", "rt\\mods\\", "rt\\s0\\" },
                                            new[] { "Data\\texmods\\", "rt\\texmods\\", "rt\\s1\\" },
                                            new[] { "Data\\textures\\", "rt\\textures\\", "rt\\s2\\" },
                                            new[] { "Data\\caixa3d\\", "rt\\case3d\\", "rt\\s3\\" } };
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
    // (2.1.3) installs from 2.1.0 to 2.1.2 marked rt, bin, Data and Discs hidden + system and the two json
    // hidden (the Explorer showed 58 MB of a 15 GB install). The launcher shows them again,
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
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
        }
        foreach (string d in new[] { "rt", "bin", "Data", "Discs" }) Show(Path.Combine(root, d), true);
        foreach (var m in StoreMap)
        {
            Show(Path.Combine(root, m[1].TrimEnd('\\')), true);
            Show(Path.Combine(root, m[2].TrimEnd('\\')), true);
        }
        foreach (string f in new[] { "installed-resources.json", "installation.json" })
            Show(Path.Combine(root, f), false);
        foreach (var m in StoreMap)
        {
            string old = Path.Combine(root, m[2].TrimEnd('\\')), now = Path.Combine(root, m[1].TrimEnd('\\'));
            try
            {
                if (Directory.Exists(old) && !Directory.Exists(now)) Directory.Move(old, now);
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }  // (in use: next time)
        }
        // (2.1.4) ours from an earlier version is written again (uninstall, --play); any other README.txt stays
        try
        {
            string r = Path.Combine(root, "README.txt");
            if (!File.Exists(r) ||
                (File.ReadAllText(r).StartsWith("MGSTT 2.1 - what is in this folder", StringComparison.Ordinal) &&
                 File.ReadAllText(r) != Readme))
                File.WriteAllText(r, Readme, new UTF8Encoding(true));
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
    }
    const string Readme =
        "MGSTT 2.1 - what is in this folder\r\n" + "==================================\r\n\r\n" +
        "MGSTT.exe     the launcher (PLAY, settings, saves, updates)\r\n" +
        "bin\\           the game and its libraries\r\n" + "Data\\          game data and controller mappings\r\n" +
        "Discs\\         Disc 1 and Disc 2, made from your own dump\r\n" +
        "rt\\mods\\      mods made from your discs (translations, audio, models)\r\n" +
        "rt\\texmods\\   texture mods\r\n" + "rt\\textures\\  HD textures\r\n" +
        "rt\\case3d\\    the 3D game case on the title screen\r\n" +
        "Profile\\       your settings, memory card saves and logs\r\n" +
        "update\\        updates being downloaded, and the backup of the files they replace\r\n" +
        "LICENCAS\\      licenses of the project and of third-party software\r\n\r\n" +
        "Everything stays in this folder. Outside it there are only the desktop shortcuts (if you chose them),\r\n" +
        "the entry in Windows' Installed apps and error logs in your temp folder. The launcher connects to GitHub, to\r\n" +
        "check for updates and, if you press SEND REPORT, to open a report; and to the project's data server, for the\r\n" +
        "list of the game's content and, if you accept it, to download what is new.\r\n\r\n" +
        "Play without the launcher: MGSTT.exe --play (FILES > SHORTCUT: PLAY DIRECTLY makes a desktop shortcut).\r\n" +
        "It starts the game with the renderer, language and window size chosen in the launcher.\r\n\r\n" +
        "Uninstall: FILES > UNINSTALL in the launcher, or Windows Settings > Apps > Installed apps > MGSTT 2.1.\r\n" +
        "It deletes this folder, the shortcuts and that entry; your saves can be kept in Documents.\r\n\r\n" +
        "Source code of the launcher and installer: https://github.com/Rickubik/Rickubik-TwinSnakes-PC\r\n\r\n\r\n" +
        "MGSTT 2.1 - o que tem nesta pasta\r\n" + "=================================\r\n\r\n" +
        "MGSTT.exe     o launcher (JOGAR, opções, saves, atualizações)\r\n" +
        "bin\\           o jogo e suas bibliotecas\r\n" +
        "Data\\          dados do jogo e mapeamento de controles\r\n" +
        "Discs\\         Disco 1 e Disco 2, feitos a partir do seu próprio dump\r\n" +
        "rt\\mods\\      mods feitos dos seus discos (traduções, áudio, modelos)\r\n" +
        "rt\\texmods\\   mods de textura\r\n" + "rt\\textures\\  texturas HD\r\n" +
        "rt\\case3d\\    a caixa 3D do jogo na tela de título\r\n" +
        "Profile\\       suas opções, saves do cartão de memória e logs\r\n" +
        "update\\        atualizações sendo baixadas e o backup dos arquivos que elas trocam\r\n" +
        "LICENCAS\\      licenças do projeto e dos programas de terceiros\r\n\r\n" +
        "Tudo fica nesta pasta. Fora dela só ficam os atalhos na Área de Trabalho (se você escolheu), a entrada em\r\n" +
        "Aplicativos instalados do Windows e logs de erro na pasta temporária. O launcher se conecta ao GitHub, para ver\r\n" +
        "se há atualização e, se você apertar ENVIAR RELATÓRIO, para abrir um relatório; e ao servidor de dados do\r\n" +
        "projeto, para ler a lista de conteúdo do jogo e, se você aceitar, baixar o que é novo.\r\n\r\n" +
        "Jogar sem o launcher: MGSTT.exe --play (ARQUIVOS > ATALHO: JOGAR DIRETO cria um atalho na Área de Trabalho).\r\n" +
        "O jogo abre com o renderizador, o idioma e o tamanho de janela escolhidos no launcher.\r\n\r\n" +
        "Desinstalar: ARQUIVOS > DESINSTALAR no launcher, ou Configurações do Windows > Aplicativos > Aplicativos\r\n" +
        "instalados > MGSTT 2.1. Apaga esta pasta, os atalhos e essa entrada; os saves podem ficar em Documentos.\r\n\r\n" +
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
            return Lang.S(
                       "Sem permissão para gravar nessa pasta. Escolha uma pasta sua, por exemplo C:\\Jogos (Arquivos de Programas e a raiz do C: pedem administrador).")
                   // Windows Defender's Controlled folder access blocks Documents, Pictures and the Desktop
                   + " " +
                   Lang.S(
                       "Em Documentos ou na Área de Trabalho, o Acesso controlado a pastas do Windows Defender também bloqueia programas novos.");
        if (e is PathTooLongException)
            return Lang.S(
                "O caminho é longo demais para o Windows. Escolha uma pasta mais curta, por exemplo C:\\Jogos.");
        if (e is System.Net.WebException w)
            return Lang.F(
                "Sem conexão para baixar os dados do jogo ({0}). Confira a internet, o firewall ou o antivírus e tente de novo: o download continua de onde parou.",
                w.Status);
        if (e is FileNotFoundException || e is DirectoryNotFoundException)
            return Lang.S(
                "Um arquivo não foi encontrado (pendrive ou HD removido, ou o arquivo foi movido). Confira e tente de novo.");
        if (e is IOException)
        {
            int code = e.HResult & 0xFFFF;
            if ((e.HResult >> 16 & 0x1FFF) == 7)
            {
                if (code == 32 || code == 33)
                    return Lang.S(
                        "Um arquivo está em uso por outro programa (o Dolphin com o disco aberto?). Feche-o e tente de novo.");
                if (code == 23 || code == 1117 || code == 483)
                    return Lang.S(
                        "Erro de leitura no disco onde está o arquivo (setor danificado ou pendrive/HD com defeito). Copie a ISO para outro disco e tente de novo.");
                if (code == 112 || code == 39)
                    return Lang.S("O disco de destino encheu durante a instalação. Libere espaço e tente de novo.");
                if (code == 21 || code == 1006)
                    return Lang.S("A unidade não está pronta (pendrive ou HD externo desconectado?).");
                if (code >= 362 && code <= 400)
                    return Lang.S(
                        "A ISO está na nuvem (OneDrive) e não foi baixada. Clique nela com o botão direito › Sempre manter neste dispositivo, ou copie-a para uma pasta local.");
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
                try
                {
                    var (id2, n2) = Header(f);
                    if (id2 == id && n2 == 1 - n) return f;
                }
                catch (Exception ignored)
                {
                    Err.Ignore(ignored);
                }
            }
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
        return null;
    }

    // which editions a pair can be (ID and size), before the hash
    public static List<DiscEntry> Candidates(Bundle b, string d1, string d2)
    {
        var (id1, n1) = Header(d1);
        var (id2, n2) = Header(d2);
        if (n1 != 0 || n2 != 1)
            throw Err.E(110, Lang.S("Ordem dos discos trocada: escolha o Disco 1 e depois o Disco 2"));
        if (id1 != id2)
            throw Err.E(111, Lang.F("O Disco 1 é {0} e o Disco 2 é {1}: os dois precisam ser da mesma edição.",
                                    DiscCheck.Edition(id1), DiscCheck.Edition(id2)));
        var c = b.discs.Where(x => x.id == id1).ToList();
        if (c.Count == 0) throw Err.E(112, Lang.F("Edição não suportada ({0})", id1));
        return c;
    }

    // the data packs this installer downloads (null: it carries the data itself)
    static DataManifest s_data;
    static byte[] s_dataRaw;
    static string s_dataSrc, s_dataName;
    static bool s_dataTried;

    // (tests) extra environment for --launch-test only: silent and off screen
    public static Dictionary<string, string> TestEnv;

    public const string ShortcutName = "MGSTT 2.1.lnk", DirectShortcutName = "MGSTT 2.1 - Play.lnk";

    // MGSTT.exe --play: the game as the launcher's PLAY starts it - the renderer and language the game
    // saved last, the launcher's window size (launcher.ini launcher_window) - with no window of the launcher's own
    static readonly string[] WindowSizes = { "", "1280x720", "1920x1080", "2560x1440", "3840x2160" };
}
