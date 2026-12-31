// MGSTT 2.1 - error codes: every problem the player can meet has a short code (E105) beside the plain explanation,
// the same code in every language, so a report or a screenshot tells us at once what happened.
// The list is public in docs/ERRORS.md. 1xx the discs, 2xx the installation, 3xx the saves,
// 4xx updates, 5xx dubs, 9xx Windows (permission, disk, network...).
using System;
using System.Collections.Concurrent;
using System.IO;
using System.Runtime.CompilerServices;

sealed class MgsError : IOException
{
    public readonly int Code;
    public readonly string Where = "";  // for the report, in English: nothing of the player's in it
    public MgsError(int code, string message, string where = "") : base(message)
    {
        Code = code;
        Where =
            where;
    }
}

static class Err
{
    // A best-effort step that failed (a temporary file left behind, an icon not found, a window already closed): the
    // player goes on as before, and the failure is written to %TEMP%\mgstt-launcher-ignored.txt (the first three times
    // per place, with the file, method and line), so nothing fails silently.
    static readonly ConcurrentDictionary<string, int> ignoredAt = new ConcurrentDictionary<string, int>();
    public static void Ignore(Exception e, [CallerMemberName] string member = "", [CallerFilePath] string file = "",
                              [CallerLineNumber] int line = 0)
    {
        string at = Path.GetFileName(file) + ":" + line;
        if (ignoredAt.AddOrUpdate(at, 1, (_, n) => n + 1) > 3) return;
        try
        {
            string log = Path.Combine(Path.GetTempPath(), "mgstt-launcher-ignored.txt");
            if (File.Exists(log) && new FileInfo(log).Length > 256 * 1024) File.Delete(log);
            File.AppendAllText(log, DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss") + " " + at + " " + member + ": " +
                                        e.GetType().Name + ": " + e.Message + "\r\n");
        }
        catch (IOException)
        {
        }  // (the log itself could not be written: nothing more to do)
        catch (UnauthorizedAccessException)
        {
        }
    }

    public static MgsError E(int code, string message) => new MgsError(code, message);

    // Whatever a decoder of a compressed disc stops on (a table that adds up to nothing, a copy past the end) says one
    // thing: the file is not what was written. What Windows says of the drive itself (a bad sector, unplugged) stays.
    public static Exception Damaged(Exception e, string where)
    {
        if (e is OutOfMemoryException || (CodeOf(e) != 999 && !(e is InvalidDataException) && !(e is MgsError)))
            return e;
        if (e is MgsError m && (m.Code != 109 || m.Where.Length > 0)) return e;
        return new MgsError(
            109,
            Lang.S("O arquivo do disco está incompleto ou danificado.") + " " +
                Lang.S("Confira-o no Dolphin (Propriedades › Verificar) e converta de novo a partir do dump original."),
            where + ", " + e.GetType().Name);
    }
    public static string WhereOf(Exception e) => e is MgsError m && m.Where.Length > 0? " | " + m.Where : "";

    // "E105 · " in front of the message (nothing for 0)
    public static string Prefix(int code) => code > 0? "E" + code + " · " : "";

    // the code of an exception, as Core.Friendly explains it
    public static int CodeOf(Exception e)
    {
        if (e is AggregateException a && a.InnerExceptions.Count > 0) e = a.InnerExceptions[0];
        if (e is MgsError m) return m.Code;
        if (e is OperationCanceledException) return 0;
        if (e is UnauthorizedAccessException) return 901;
        if (e is PathTooLongException) return 902;
        if (e is System.Net.WebException) return 903;
        if (e is FileNotFoundException || e is DirectoryNotFoundException) return 904;
        if (e is EndOfStreamException) return 107;
        if (e is IOException)
        {
            int code = e.HResult & 0xFFFF;
            if ((e.HResult >> 16 & 0x1FFF) == 7)
            {
                if (code == 32 || code == 33) return 905;
                if (code == 23 || code == 1117 || code == 483) return 906;
                if (code == 112 || code == 39) return 907;
                if (code == 21 || code == 1006) return 908;
                if (code >= 362 && code <= 400) return 909;
            }
        }
        if (e is InvalidDataException) return 304;
        return 999;
    }

    // what each code means, in English (for the report and docs/ERRORS.md)
    public static string Title(int code)
    {
        switch (code)
        {
        case 101:
            return "archive (.zip/.7z/.rar), not a disc image";
        case 102:
            return "Wii disc, not GameCube";
        case 103:
            return "not a disc image";
        case 104:
            return "not a GameCube disc image";
        case 105:
            return "disc of another game";
        case 106:
            return "not one of the game's two discs";
        case 107:
            return "dump incomplete (download or copy stopped)";
        case 108:
            return "disc file table damaged";
        case 109:
            return "compressed disc file (RVZ/WIA/GCZ/CISO) damaged";
        case 110:
            return "discs swapped (disc 2 chosen as disc 1)";
        case 111:
            return "the two discs are from different editions";
        case 112:
            return "edition not supported";
        case 113:
            return "disc content differs from the original (modified or bad dump)";
        case 114:
            return "a file of the disc is not the expected one";
        case 115:
            return "a part of a split dump (.partN.iso) is missing";
        case 116:
            return "disc 1 and disc 2 are from different editions (Japan and Korea share GGSJA4)";
        case 201:
            return "no destination folder chosen";
        case 202:
            return "destination folder already exists";
        case 203:
            return "not enough free space";
        case 204:
            return "installer file corrupted or missing (zip not fully extracted, or removed by antivirus)";
        case 205:
            return "installer package damaged";
        case 206:
            return "installation damaged or incomplete";
        case 207:
            return "the game is already open";
        case 208:
            return "a part of the game's data is missing (next to the installer, or on the server)";
        case 209:
            return "the game's data found is not the one this installer was made for";
        case 301:
            return "not a Twin Snakes save";
        case 302:
            return "save damaged (CRC)";
        case 303:
            return "save from an unknown version of the game";
        case 304:
            return "game memory card damaged";
        case 305:
            return "not enough room on the memory card";
        case 306:
            return "game open while importing saves";
        case 401:
            return "update address not trusted";
        case 402:
            return "a tool of the launcher is missing or changed (bin\\tools)";
        case 501:
            return "not a full PlayStation disc image (.bin)";
        case 502:
            return "not disc 1 of the Spanish Metal Gear Solid (SLES-01734)";
        case 503:
            return "PlayStation disc image damaged";
        case 504:
            return "Spanish dub mod (voice-es) missing or changed";
        case 505:
            return "edition whose cutscenes do not use the Spanish dub";
        case 506:
            return "the Spanish lines could not be made";
        case 507:
            return "not a valid fan dub package";
        case 508:
            return "fan dub made for another edition";
        case 509:
            return "a line of the fan dub does not fit in its scene";
        case 510:
            return "a fan dub is already installed";
        case 901:
            return "no permission to write to that folder";
        case 902:
            return "path too long for Windows";
        case 903:
            return "no internet connection";
        case 904:
            return "file not found (moved, or drive removed)";
        case 905:
            return "file in use by another program";
        case 906:
            return "read error on the drive (bad sector or failing drive)";
        case 907:
            return "drive full";
        case 908:
            return "drive not ready (disconnected?)";
        case 909:
            return "file is in the cloud (OneDrive) and not downloaded";
        case 999:
            return "unexpected error";
        }
        return "";
    }
}
