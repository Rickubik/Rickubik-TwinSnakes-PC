// MGSTT 2.1 - what the problem report can be about: the sessions played (the game's logs) and the save states, each with
// its date, time and place. The place of a state is the area its session's log was in at that moment, or, without that
// log, the area name in the state's own memory.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;

// the game's areas, in the launcher's languages
static class Areas
{
    //                                        pt-br, en, fr, de, es, it, ja, ko
    static readonly Dictionary<string, string[]> Names = new Dictionary<string, string[]> {
        ["area01a"] = new[] { "Doca de Carga", "Cargo Dock", "Quai de chargement", "Frachtdock", "Muelle de carga",
                              "Molo di carico", "搬入口ドック", "화물 도크" },
        ["area02a"] = new[] { "Heliponto", "Heliport", "Héliport", "Hubschrauberplatz", "Helipuerto", "Eliporto",
                              "ヘリポート", "헬기장" },
        ["area05a"] = new[] { "Celas", "Holding Cells", "Cellules", "Zellentrakt", "Celdas", "Celle", "独房", "독방" },
        ["area06a"] =
            new[] { "Arsenal", "Armory", "Armurerie", "Waffenkammer", "Armería", "Armeria", "武器庫", "무기고" },
        ["area07a"] = new[] { "Hangar dos Tanques", "Tank Hangar", "Hangar des chars", "Panzerhangar",
                              "Hangar de tanques", "Hangar dei carri", "戦車格納庫", "전차 격납고" },
        ["area08b"] = new[] { "Cânion", "Canyon", "Canyon", "Schlucht", "Cañón", "Canyon", "渓谷", "협곡" },
        ["area09a"] = new[] { "Prédio Nuclear - Térreo", "Nuke Building 1F", "Bâtiment nucléaire RDC", "Atomgebäude EG",
                              "Edificio nuclear PB", "Edificio nucleare PT", "核弾頭保存棟 1F", "핵탄두 보관동 1F" },
        ["area10a"] =
            new[] { "Prédio Nuclear - Subsolo 1", "Nuke Building B1", "Bâtiment nucléaire SS1", "Atomgebäude UG1",
                    "Edificio nuclear S1", "Edificio nucleare S1", "核弾頭保存棟 B1", "핵탄두 보관동 B1" },
        ["area13a"] = new[] { "Sala do Comandante", "Commander Room", "Bureau du commandant", "Kommandantenraum",
                              "Sala del comandante", "Ufficio del comandante", "司令官室", "사령관실" },
        ["area14a"] = new[] { "Caverna", "Cave", "Grotte", "Höhle", "Cueva", "Grotta", "洞窟", "동굴" },
        ["area15a"] =
            new[] { "Passagem Subterrânea", "Underground Passage", "Passage souterrain", "Unterirdischer Gang",
                    "Pasaje subterráneo", "Passaggio sotterraneo", "地下通路", "지하 통로" },
        ["area16a"] = new[] { "Enfermaria", "Medical Room", "Infirmerie", "Krankenstation", "Enfermería", "Infermeria",
                              "医務室", "의무실" },
        ["area17a"] = new[] { "Torre de Comunicação A", "Communication Tower A", "Tour A", "Turm A", "Torre A",
                              "Torre A", "通信塔A", "통신탑 A" },
        ["area18a"] = new[] { "Torre de Comunicação B", "Communication Tower B", "Tour B", "Turm B", "Torre B",
                              "Torre B", "通信塔B", "통신탑 B" },
    };

    // "area17d" without a name of its own is that of its tower; an area not in the list shows its number
    public static string Name(string stage, int lang)
    {
        stage = stage ?? "";
        if (stage.StartsWith("demo", StringComparison.Ordinal)) return Lang.S("Cena do jogo");
        if (stage.StartsWith("n_", StringComparison.Ordinal)) return Lang.S("Título e menus");
        if (!stage.StartsWith("area", StringComparison.Ordinal) || stage.Length < 7)
            return Lang.S("Local desconhecido");
        if (Names.TryGetValue(stage.Substring(0, 7), out var n)) return n[lang];
        if (stage.StartsWith("area17", StringComparison.Ordinal)) return Names["area17a"][lang];
        return Lang.S("ÁREA") + " " + stage.Substring(4).ToUpperInvariant();
    }
    public static string Name(string stage) => Name(stage, Lang.Index);
    public static string English(string stage)
    {
        stage = stage ?? "";
        return stage.Length >= 7 && Names.TryGetValue(stage.Substring(0, 7), out var n) ? n[1] + " (" + stage + ")"
               : stage.Length > 0                                                       ? stage
                                                                                        : "unknown place";
    }
}

// One session of the game, from its log.
sealed class PlaySession
{
    public string Path, Version = "", Last = "";  // Last: the last place played in
    public DateTime Start, End;
    public int? Exit;
    public bool Open;  // still running
    public readonly List<KeyValuePair<DateTime, string>> Stages = new List<KeyValuePair<DateTime, string>>();

    public bool Bad => !Open && Exit != 0;
    public string Name => System.IO.Path.GetFileName(Path);

    public string StageAt(DateTime t)
    {
        string s = "";
        foreach (var k in Stages)
        {
            if (k.Key > t) break;
            s = k.Value;
        }
        return s;
    }

    static readonly Regex FileTime = new Regex(@"^MGSTT_(\d{4}-\d\d-\d\d_\d\d-\d\d-\d\d)\.log$");
    static readonly Regex Clock = new Regex(@"^\[(\d\d):(\d\d):(\d\d)\.(\d{3})\]", RegexOptions.Compiled);
    static readonly Regex Stage = new Regex(@"^\[[^\]]+\] \[[^\]]*state *\] stage (\S+)", RegexOptions.Compiled);
    static readonly Regex Version_ = new Regex(@"session\] MGSTT (\S+) started", RegexOptions.Compiled);

    // null: not a session's log
    public static PlaySession Read(string path, string text)
    {
        var m = FileTime.Match(System.IO.Path.GetFileName(path));
        if (!m.Success || !DateTime.TryParseExact(m.Groups[1].Value, "yyyy-MM-dd_HH-mm-ss",
                                                  CultureInfo.InvariantCulture, DateTimeStyles.None, out var start))
            return null;
        var s = new PlaySession { Path = path, Start = start, End = start };
        DateTime now = start;
        using (var r = new StringReader(text)) for (string l; (l = r.ReadLine()) != null;)
        {
            var c = Clock.Match(l);
            if (!c.Success) continue;
            // the lines have the time of day only: a big step back is the next day
            var t = now.Date + new TimeSpan(0, int.Parse(c.Groups[1].Value), int.Parse(c.Groups[2].Value),
                                            int.Parse(c.Groups[3].Value), int.Parse(c.Groups[4].Value));
            if (t < now.AddHours(-12)) t = t.AddDays(1);
            if (t > now) now = t;
            var g = Stage.Match(l);
            if (g.Success) s.Stages.Add(new KeyValuePair<DateTime, string>(now, g.Groups[1].Value));
            if (s.Version.Length == 0 && (g = Version_.Match(l)).Success) s.Version = g.Groups[1].Value;
        }
        s.End = now;
        s.Exit = GameReport.ExitOf(text);
        s.Last = s.Stages.Select(k => k.Value).LastOrDefault(v => v.StartsWith("area", StringComparison.Ordinal)) ??
                 s.Stages.Select(k => k.Value).LastOrDefault() ?? "";
        return s;
    }
}

// One save state (game/src/runtime/savestate.cpp writes them).
sealed class StateFile
{
    public const int Slots = 8, Auto = 3, Report = 3;  // the player's, the autosave's, the problem report's
    const int HeaderSize = 88;

    public string Path, Game = "", Stage = "";
    public int Slot;
    public DateTime Saved;
    public long Size;
    ulong payload;

    public bool IsAuto => Slot > Slots && Slot <= Slots + Auto;
    public bool IsReport => Slot > Slots + Auto;
    // the number shown: 1-8, A1-A3, R1-R3
    public string Number => IsReport ? "R" + (Slot - Slots - Auto) : IsAuto ? "A" + (Slot - Slots) : Slot.ToString();

    static readonly Regex FileName = new Regex(@"_slot(\d{1,2})\.mgsstate$", RegexOptions.IgnoreCase);

    // the header alone; null: not a state, or damaged
    public static StateFile Read(string path)
    {
        var m = FileName.Match(path);
        if (!m.Success) return null;
        var h = new byte[HeaderSize];
        long size;
        using (var f = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
        {
            size = f.Length;
            for (int at = 0, k; at < h.Length; at += k)
                if ((k = f.Read(h, at, h.Length - at)) <= 0) return null;
        }
        long unix = BitConverter.ToInt64(h, 56), packed = BitConverter.ToInt64(h, 80);
        int slot = int.Parse(m.Groups[1].Value);
        if (h[0] != 'M' || h[1] != 'G' || h[2] != 'S' || h[3] != 'T' || unix <= 0 || unix > 253402300799 ||
            packed <= 0 || packed > size - HeaderSize || slot < 1 || slot > Slots + Auto + Report)
            return null;
        return new StateFile { Path = path,
                               Slot = slot,
                               Size = size,
                               Game = Encoding.ASCII.GetString(h, 8, 8).TrimEnd('\0'),
                               Saved = DateTimeOffset.FromUnixTimeSeconds(unix).LocalDateTime,
                               payload = BitConverter.ToUInt64(h, 64) };
    }

    // the area in the state's memory: the stage record's name (config/<region>/symbols.txt, StageSlotA)
    public string StageInside()
    {
        const int Skip = 4, NameAt = 0x30, Len = 24;  // (the stream starts with a section's name, then MEM1)
        int at = Skip + (Game == "GGSPA4" ? 0x566590 : 0x5A18F8) + NameAt;
        if (payload < (ulong)(at + Len) || payload > 1 << 28) return "";
        // what the area name needs is in the first quarter of the file
        var all = File.ReadAllBytes(Path);
        var z = new byte[all.Length - HeaderSize];
        Buffer.BlockCopy(all, HeaderSize, z, 0, z.Length);
        var mem = Zstd.DecodeStart(z, at + Len);
        string s = Encoding.ASCII.GetString(mem, at, Len);
        int end = s.IndexOf('\0');
        s = end < 0 ? s : s.Substring(0, end);
        return Regex.IsMatch(s, @"^(area\d\d[a-z]|demo\d\d[a-z]|n_[a-z]+)") ? s : "";
    }
}

sealed class ReportData
{
    public List<PlaySession> Sessions = new List<PlaySession>();  // newest first
    public List<StateFile> States = new List<StateFile>();  // newest first

    public static string StatesDir(string profile) => Path.Combine(profile, "states");

    public static ReportData Load(string profile, bool gameOpen)
    {
        var d = new ReportData();
        foreach (string p in GameReport.LogsOf(profile)) try
            {
                var s = PlaySession.Read(p, GameReport.ReadShared(p));
                if (s != null) d.Sessions.Add(s);
            }
            catch (IOException ignored)
            {
                Err.Ignore(ignored);
            }
        if (d.Sessions.Count > 0 && gameOpen && d.Sessions[0].Exit == null)
        {
            d.Sessions[0].Open = true;
            d.Sessions[0].End = DateTime.Now;
        }
        d.States = LoadStates(profile, d.Sessions);
        return d;
    }

    public static List<StateFile> LoadStates(string profile, List<PlaySession> sessions)
    {
        var list = new List<StateFile>();
        string dir = StatesDir(profile);
        if (!Directory.Exists(dir)) return list;
        foreach (string p in Directory.GetFiles(dir, "*.mgsstate")) try
            {
                var s = StateFile.Read(p);
                if (s == null) continue;
                var own = SessionOf(sessions, s);
                s.Stage = own != null ? own.StageAt(s.Saved.AddSeconds(1)) : "";
                list.Add(s);
                if (s.Stage.Length == 0) s.Stage = s.StageInside();
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);  // (one file that cannot be read leaves the others)
            }
        return list.OrderByDescending(s => s.Saved).ToList();
    }

    // the session a state was made in (the file's time is in whole seconds): the last one begun by then, unless it had
    // already closed. One that stopped without closing may have gone on past its last line.
    public static PlaySession SessionOf(IEnumerable<PlaySession> sessions, StateFile s)
    {
        var p = sessions.FirstOrDefault(q => s.Saved >= q.Start.AddSeconds(-2));
        return p != null && (p.Exit == null || s.Saved <= p.End.AddSeconds(5)) ? p : null;
    }

    // changes when a state is written or removed (the game may be making one right now)
    public static string StatesStamp(string profile)
    {
        string dir = StatesDir(profile);
        if (!Directory.Exists(dir)) return "";
        return string.Join("|", new DirectoryInfo(dir)
                                    .GetFiles("*.mgsstate")
                                    .OrderBy(f => f.Name)
                                    .Select(f => f.Name + f.LastWriteTimeUtc.Ticks));
    }
}
