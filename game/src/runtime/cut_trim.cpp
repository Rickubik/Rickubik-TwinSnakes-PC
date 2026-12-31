// The remake's over-the-top cutscene moments, cut (cut_trim.h).
#include "cut_trim.h"
#include "scene_library.h"
#include "scene_remake.h"
#include "scene_sound.h"
#include "file_mods.h"
#include "game_id.h"
#include "settings.h"
#include "hle_game_internal.h"

#include <SDL3/SDL_timer.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace rt {
std::string stageName(const char* sym);  // (hle_game.cpp)

namespace {

// The stream player (the same layout in every region: hle_controls.cpp cut60HoldLift reads it too)
constexpr u32 kPlayerSize = 0x2610u, kPlayerClock = 0x25D8u, kPlayerRecord = 0x25E8u, kPlayerNode = 0x25ECu;
constexpr u32 kClockHz = 300;
constexpr u32 kToTheEnd = 0;           // a stretch's end: the demo's own end
constexpr u64 kSafetyMs = 90000;       // a cut never lasts longer than this (90 s of the player's time)

// A stretch to cut: the demo (as scene_remake.h's list names its stream, whatever its place on the region's disc) and
// its clock from..to (300 a second; to = 0: to the demo's end), the same in every region. Measured in the lab (the log's
// "trim" lines and MGSTT_CUT_TRIM, below).
struct Stretch {
    const char* piece;
    u32 stream, from, to;  // (stream: the lab's, by its id)
    const char* what;
};
constexpr Stretch kTable[] = {
#include "cut_table.inc"
    {nullptr, 0, 0, 0, nullptr},
};

// MGSTT_CUT_TRIM=<id hex>:<from>-<to>[,...] (clock, 300 a second; to 0 = the end): stretches of the lab's, in place
// of the table's (the setting is taken as on)
std::vector<Stretch> s_lab;
bool s_labRead = false;
bool labStretches() {
    if (s_labRead) return !s_lab.empty();
    s_labRead = true;
    const char* e = envGet("MGSTT_CUT_TRIM");
    if (!e || !*e) return false;
    for (const char* p = e; *p;) {
        char* q = nullptr;
        const u32 id = u32(strtoul(p, &q, 16));
        if (!q || *q != ':') break;
        const u32 from = u32(strtoul(q + 1, &q, 10));
        if (!q || *q != '-') break;
        const u32 to = u32(strtoul(q + 1, &q, 10));
        s_lab.push_back({nullptr, id | (id >> 24 ? 0u : 0x06000000u), from, to, "lab"});
        logf("trim", "lab stretch: demo %08x clock %u-%u", s_lab.back().stream, from, to);
        p = q;
        while (*p == ',' || *p == ' ') p++;
    }
    return !s_lab.empty();
}

std::mutex s_mutex;
struct Play {
    u32 node = 0, stream = 0, plays = 0, owner = 0, lastClock = 0;  // (plays: the stream the player is given)
    u64 since = 0;
    std::string stage;
    const char* piece = nullptr;  // (scene_remake.h's list) which of its streams, and how it is to play
    int mode = kSceneVanilla;
} s_play;
bool s_cutting = false;
const Stretch* s_now = nullptr;
u64 s_cutSince = 0;
u32 s_cutFrom = 0;

const Stretch* stretchAt(u32 stream, u32 clock) {
    auto in = [&](const Stretch& s) { return s.what && clock >= s.from && (s.to == kToTheEnd || clock < s.to); };
    if (labStretches()) {
        for (const auto& s : s_lab)
            if (s.stream == stream && in(s)) return &s;
        return nullptr;
    }
    for (const auto& s : kTable)
        if (s.piece && s_play.piece && !strcmp(s.piece, s_play.piece) && in(s)) return &s;
    return nullptr;
}

void stopCut(const char* why) {
    if (!s_cutting) return;
    cinematicFastForward(false);
    s_cutting = false;
    logf("trim", "demo %08x: the cut from clock %u ends at %u (%s), %.1f s of the player's time", s_play.stream,
         s_cutFrom, s_play.lastClock, why, (SDL_GetTicks() - s_cutSince) / 1000.0);
    // (s_now stays: a stretch is cut once per play of its demo)
}

// (lab) MGSTT_CUT_TRIM_DUMP=1: the status record (StageSlotA, 0x1B64 bytes up to StageSlotB) written to the log
// folder at each stage request and each demo pick - what the DEMO THEATER sets that a new game does not
void dumpRecord(const char* why, const std::string& tag) {
    static const bool on = envGet("MGSTT_CUT_TRIM_DUMP") && atoi(envGet("MGSTT_CUT_TRIM_DUMP")) != 0;
    const char* dir = envGet("MGSTT_LOG_DIR");
    if (!on || !dir) return;
    const u32 a = gameSym("StageSlotA"), b = gameSym("StageSlotB");
    if (!a || b <= a || b - a > 0x4000) return;
    static int n = 0;
    if (n >= 400) return;
    char name[512];
    snprintf(name, sizeof name, "%s/rec_%03d_%s_%s.bin", dir, n++, why, tag.c_str());
    if (FILE* f = fopen(name, "wb")) {
        for (u32 i = 0; i < b - a; i++) fputc(int(rd8(a + i)), f);
        fclose(f);
    }
}

}  // namespace

void cutTrimEvent(u32 kind, u32 subject, u32 value) {
    std::lock_guard lock(s_mutex);
    switch (kind) {
    case kTrimSelect:
        if ((value >> 24) == 6 && isMem1(subject)) {
            if (const u32 to = labDemoSwap(value); to != value) {
                logf("trim", "lab: demo %08x plays in place of %08x", to, value);
                value = to;
            }
            stopCut("another demo");
            s_play = {};
            s_now = nullptr;
            s_play.node = subject;
            s_play.stream = value;
            s_play.since = SDL_GetTicks();
            s_play.stage = stageName("StageSlotA");
            // (the lab reads these lines to learn each demo's id, its stage and its length)
            s_play.mode = sceneModeOfStream(value, &s_play.piece);
            const u32 plays = s_play.plays = sceneRemakePick(value);  // (hooks.txt: the stream the player is given)
            logf("trim", "demo %08x picked in stage %s%s", value, s_play.stage.c_str(),
                 plays != value ? ": the one with the PlayStation game's direction plays" : "");
            if (const std::string says = sceneSays(value); !says.empty()) logf("trim", "%s", says.c_str());
            {
                char t[64];
                snprintf(t, sizeof t, "%s_%08x", s_play.stage.c_str(), value);
                dumpRecord("pick", t);
            }
            sceneLibDemoPicked(value, s_play.stage);
            sceneSoundPicked(plays);
        }
        break;
    case kTrimAttach:
        if (s_play.node && value == s_play.node && isMem1(subject) && isMem1(subject + kPlayerSize))
            s_play.owner = subject;
        break;
    case kTrimEnd:
    case kTrimStop:
        if (s_play.owner && (kind == kTrimEnd ? subject == s_play.owner : subject == s_play.owner + 0x30u)) {
            logf("trim", "demo %08x ends at clock %u (%.1f s) in stage %s", s_play.stream, s_play.lastClock,
                 s_play.lastClock / double(kClockHz), s_play.stage.c_str());
            stopCut("the demo's end");
            s_play = {};
            s_now = nullptr;
        }
        break;
    default: break;
    }
}

void cutTrimTick() {
    std::lock_guard lock(s_mutex);
    const bool on = s_play.mode == kSceneReduced || labStretches();
    const u32 owner = s_play.owner;
    if (!owner || !isMem1(owner) || rd32(owner + kPlayerNode) != s_play.node) {
        stopCut("no demo playing");
        return;
    }
    const u32 clock = rd32(owner + kPlayerClock);
    if (s32(clock) < 0) return;
    s_play.lastClock = clock;
    // (lab) MGSTT_CUT_TRIM_LOG=1: the clock once a second, to line the lab's pictures up with it
    static const bool clockLog = envGet("MGSTT_CUT_TRIM_LOG") && atoi(envGet("MGSTT_CUT_TRIM_LOG")) != 0;
    static u64 lastLog = 0;
    if (clockLog && SDL_GetTicks() - lastLog >= 1000) {
        lastLog = SDL_GetTicks();
        logf("trim", "demo %08x clock %u (%.1f s)", s_play.stream, clock, clock / double(kClockHz));
    }
    if (!on) return;
    const Stretch* s = stretchAt(s_play.stream, clock);
    if (s_cutting) {
        if (!s) stopCut("past the stretch");
        else if (SDL_GetTicks() - s_cutSince > kSafetyMs) stopCut("too long: shown");
        return;
    }
    if (s && s != s_now && cinematicFastForward(true)) {
        s_cutting = true;
        s_now = s;
        s_cutSince = SDL_GetTicks();
        s_cutFrom = clock;
        logf("trim", "demo %08x: cutting %s from clock %u (%.1f s) to %s", s_play.stream, s->what, clock,
             clock / double(kClockHz), s->to == kToTheEnd ? "its end" : std::to_string(s->to).c_str());
    }
}

// (lab) MGSTT_LAB_PROC=<area>:<routine, hex>:<seconds>[,...]: that routine of the area's script run once, after so many
// seconds of play with nothing paused, as the game runs the routine of a call that ends: the story's own way on (the
// lift out of the dock, a scene's start) without walking there. Before a frame's actors (cpu.cpp).
void labProcTick(const Ctx& c) {
    static std::string left = envGet("MGSTT_LAB_PROC") ? envGet("MGSTT_LAB_PROC") : "";
    if (left.empty()) return;
    static u32 since = 0, last = 0;
    const u32 now = viRetraceCount();
    if (now == last) return;
    last = now;
    char area[16] = {};
    unsigned routine = 0, seconds = 0;
    if (sscanf(left.c_str(), "%15[^:]:%x:%u", area, &routine, &seconds) != 3) return left.clear();
    if (!gameInPlay() || currentStage() != area || rd32(gameSym("PauseMask"))) since = 0;
    else if (!since) since = now | 1u;
    if (!since || now + 1 - since < seconds * 60 + 1) return;
    since = 0;
    const size_t comma = left.find(',');
    left = comma == std::string::npos ? "" : left.substr(comma + 1);
    logf("trim", "lab: routine %06X of %s run vi=%u", routine, area, now);
    cardGuestCall(c, gameSym("ActorScheduler") - 0x5A0, {routine, 0});
}

// (lab) MGSTT_STAGE_FORCE=<from>:<to>: the game's request for stage <from> (the stage function's name, r4) goes to
// <to> once - a scene's own demo stage reached from a new game's opening, to see and time it. The name is written into
// the stage record's own name (the function copies it there next, onto itself) so no other memory is touched.
u32 cutTrimStageRequest(u32 name) {
    if (!name) return name;  // (the name is often the module's own data, 0x7F...: read through the VM)
    std::string cur;
    for (u32 i = 0; i < 24; i++) {
        const u32 ch = rd8(name + i);
        if (!ch) break;
        cur += char(ch);
    }
    dumpRecord("ask", cur);
    static int seen = 0;
    if (seen++ < 400) logf("trim", "lab: stage %s asked (%08X)", cur.c_str(), name);
    sceneLibStageSet(cur);  // (scene_library.cpp)
    filemods::vrStageAsked(cur);
    static const char* v = envGet("MGSTT_STAGE_FORCE");
    static bool done = false;
    if (!v || done) return name;
    const char* colon = strchr(v, ':');
    if (!colon || strlen(colon + 1) == 0 || strlen(colon + 1) > 15) return name;
    const std::string from(v, colon), to(colon + 1);
    // ("area*": the first request whose name starts so - the area a loaded save asks for)
    const bool prefix = !from.empty() && from.back() == '*';
    if (prefix ? cur.compare(0, from.size() - 1, from, 0, from.size() - 1) != 0 : cur != from) return name;
    // (MGSTT_STAGE_FORCE_SKIP=<n>: the first n such requests go through - an area has to have been in play before a
    // story scene's stage finds what it reads)
    static int skip = envGet("MGSTT_STAGE_FORCE_SKIP") ? atoi(envGet("MGSTT_STAGE_FORCE_SKIP")) : 0;
    if (skip-- > 0) return name;
    // (the function copies the name to StageSlotTable's first record +0x30: StageSlotA, seen with MGSTT_WATCH)
    const u32 rec = gameSym("StageSlotA");
    if (!rec) {
        logf("trim", "lab: StageSlotA unknown here, stage left as asked");
        return name;
    }
    for (u32 i = 0; i <= to.size(); i++) wr8(rec + 0x30 + i, i < to.size() ? u8(to[i]) : 0);
    // (lab) MGSTT_REC_POKE=<offset hex>=<byte hex>[,...]: bytes of the status record set with the swap (the story's
    // progress marks the stage's script reads)
    if (const char* pk = envGet("MGSTT_REC_POKE")) {
        for (const char* p = pk; *p;) {
            char* q = nullptr;
            const u32 off = u32(strtoul(p, &q, 16));
            if (!q || *q != '=') break;
            const u32 val = u32(strtoul(q + 1, &q, 16));
            if (off < 0x1B64) {
                wr8(rec + off, u8(val));
                logf("trim", "lab: record +%04X = %02X", off, val & 0xFF);
            }
            p = q;
            while (*p == ',') p++;
        }
    }
    done = true;
    logf("trim", "lab: stage %s asked, %s given", cur.c_str(), to.c_str());
    return rec + 0x30;
}

u32 movieWaitsForScreen(u32 state, u32 screen) {
    if (state != 0 || rd32(screen)) return state;
    static u32 n = 0;
    if (n++ == 0) logf("trim", "a cutscene's movie waits for its screen");
    return 4;
}

u32 cutTrimClock() {
    std::lock_guard lock(s_mutex);
    return s_play.owner ? s_play.lastClock : 0;
}

bool cutTrimNow(u32& stream, u32& clock) {
    std::lock_guard lock(s_mutex);
    const u32 owner = s_play.owner;
    if (!owner || !isMem1(owner) || rd32(owner + kPlayerNode) != s_play.node) return false;
    // (what is on the screen is the last record decoded, whose time stands before it: a record or two off the clock,
    // which the sound moves on and back)
    const u32 record = rd32(owner + kPlayerRecord);
    stream = s_play.plays, clock = rd32(isMem1(record) ? record - 8 : owner + kPlayerClock);
    return s32(clock) >= 0;
}

bool cutTrimPlaying() {
    std::lock_guard lock(s_mutex);
    if (!s_play.node) return false;
    if (s_play.owner) return isMem1(s_play.owner) && rd32(s_play.owner + kPlayerNode) == s_play.node;
    return SDL_GetTicks() - s_play.since < 8000;
}

bool cutTrimActive() {
    std::lock_guard lock(s_mutex);
    return s_cutting;
}

bool cutTrimHas(const char* piece) {
    for (const auto& s : kTable)
        if (s.piece && !strcmp(s.piece, piece)) return true;
    return false;
}

void cutTrimSaveState(state::Writer& w) {
    std::lock_guard lock(s_mutex);
    w.section("DEMO");
    w.pod(s_play.node), w.pod(s_play.stream), w.pod(s_play.plays), w.pod(s_play.owner), w.pod(s_play.lastClock);
    w.pod(s_play.mode);
    w.vec(std::vector<char>(s_play.stage.begin(), s_play.stage.end()));
}

void cutTrimLoadState(state::Reader& r) {
    std::lock_guard lock(s_mutex);
    stopCut("a save state was loaded");
    s_play = {};
    s_now = nullptr;
    r.section("DEMO");
    r.pod(s_play.node), r.pod(s_play.stream), r.pod(s_play.plays), r.pod(s_play.owner), r.pod(s_play.lastClock);
    r.pod(s_play.mode);
    std::vector<char> stage;
    r.vec(stage);
    s_play.stage.assign(stage.begin(), stage.end());
    s_play.since = SDL_GetTicks();
    if (s_play.stream) sceneModeOfStream(s_play.stream, &s_play.piece);  // (its mode stays as it began)
}

}  // namespace rt
