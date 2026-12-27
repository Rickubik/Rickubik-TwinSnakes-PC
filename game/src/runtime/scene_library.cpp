// The scene library: the parts of a DEMO THEATER chapter, one played alone (scene_library.h).
#include "scene_library.h"
#include "cut_trim.h"
#include "mods.h"

#include <SDL3/SDL_timer.h>
#include <dolphin/pad.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace rt {
u32 gameSym(const char* name);
bool cinematicSpeed(int speed);  // (hle_game.cpp) x1 / x2 / x4, seen and heard; 0 = back to the game's own rate

namespace gfx {
void theaterHold();                   // (gx_bridge.cpp) pictures of the port's own until the page closes
void theaterPresent();                // (gx_bridge.cpp) one, when the game sends none
bool theaterPicture(const char* file, bool lastTry, LibKind kind);  // (menu_theater.cpp) the game's picture now, small, into a file: false: still dark
void theaterPictureAsk();
}  // namespace gfx

namespace {

// The manifest: what each chapter plays, in its order, cut where the theater itself cuts it
constexpr LibPart kParts[] = {
#include "scene_parts.inc"
};

// The game's `load`, read whole from its script (the place of each word in it; every edition's are the same)
enum : u32 {
    kStage = 0x00,        // 8 letters each: the stage,
    kModels = 0x08,       // up to four models
    kModelCount = 0x28,
    kModule = 0x40,       // the module
    kProc = 0x48,         // the routine the new stage begins with
    kHasModels = 0x50,
    kHasProc = 0x51,
    kHasModule = 0x56,
    kDiscs = 0x58,        // the discs it is on (1, 2)
    kCommandSize = 0x5C,
};
constexpr u32 kTitleProc = 0x180720;  // (what every script of the theater gives with the title stage)
#if defined(MGSTT_REGION_PAL)
constexpr u32 kLoadCommand = 0x7F011878, kOtherDiscCommand = 0x7F011AD0, kLoadWord = 0x80556C90;
#else
constexpr u32 kLoadCommand = 0x7F0190E0, kOtherDiscCommand = 0x7F019338, kLoadWord = 0x80556CC0;
#endif

// What the title's script sets for a part. The status record (the Japanese, Korean and European ones have four bytes
// more from 0xDC on) ...
#if defined(MGSTT_REGION_PAL) || defined(MGSTT_REGION_JAPAN)
constexpr u32 kShift = 4;
#else
constexpr u32 kShift = 0;
#endif
constexpr u32 kRecordSize = 0x1B64 + kShift;
constexpr u32 kCostume = 0x07;
constexpr u32 kMark = 0x15DA + kShift;     // 16 bits: the story's mark
constexpr u32 kTheater = 0x15E0 + kShift;  // 32 bits, 1: the theater plays (0 in a game of the player's)
constexpr u32 kOnDisc = 0x1B5C + kShift;   // 16 bits: the discs the stage's `load` named (0: none)
// ... and the scripts' own variables
constexpr u32 kVarsSize = 0xB90;
constexpr u32 kChapterVar = 0x44;     // bit 0: Otacon's chapter
constexpr u32 kPageVar = 0x1CA;       // 16 bits: the part's number
constexpr u32 kFromPartVar = 0x1CC;   // 16 bits, 1: the title stage tells the story (0: it shows its chapters)
constexpr u32 kChoiceVar = 0x5B0, kScreenVar = 0x62C;  // the title's screen: 0, 3 for both
constexpr u32 kRexVar = 0x57C;        // 32 bits: how far the fight with Rex is; 1: its stage begins with Gray Fox
// what the stages of the story leave in the record: from this part on
struct Left {
    u8 page;
    u32 at;
    u8 value;
};
constexpr Left kLeft[] = {
    {1, 0x1577 + kShift, 5},  {1, 0x15EF + kShift, 1},  {1, 0x15B1 + kShift, 2},   // the heliport
    {11, 0x15D3 + kShift, 0xBD},                                                   // Meryl in the ladies' room
    {18, 0x15B1 + kShift, 21}, {41, 0x15B1 + kShift, 40},                          // the area: the medical room, Rex's
};

constexpr const char* kFirstStage = "demo01a";
constexpr int kRexPage = 41;         // Gray Fox: a stage of play, not one of scenes
constexpr u64 kHoldMs = 700;         // Back held this long
constexpr u64 kUnseenMaxMs = 45000;  // hidden longer than this: something else happened, shown again

std::recursive_mutex s_mutex;
LibState s_state = LibState::Off;
u64 s_since = 0;
LibChapter s_chapter;
std::vector<const LibPart*> s_cards;
int s_card = -1;           // the part playing (or played last)
int s_cursor = 0;
bool s_onward = false;     // to the chapter's end
bool s_chosen = false;     // (the page) a card, not Back
int s_speed = 1;
u64 s_shownAt = 0;         // the part's first picture, or the speed's last change
int s_scene = 0;           // the part's scenes so far
bool s_called = false;     // (a part that begins with a call) the call is up
bool s_title = false;      // (Whole) the title stage between two parts
u64 s_holdSince = 0;
bool s_holdDone = false;
u32 s_polls = 0;
std::vector<u8> s_record, s_vars;  // both as the chapter was chosen: every part begins from there
u32 s_varsAt = 0;
int s_marksAgain = 0;
u64 s_leaveTried = 0;
// Pictures
std::vector<int> s_toMake;
size_t s_making = 0;
int s_made = 0;            // counts every picture made
bool s_pictureDone = false, s_stopPictures = false;
u64 s_shotAt = 0;
int s_shotTries = 0;
u32 s_clock = 0;           // the scene's clock as last read,
int s_clockRuns = 0;       // and how often it went on from there (a player begins with the one before it's clock)
int s_quiet = 0;           // (leaving) passes since the last scene's player and call were gone
u32 s_creditsFrom = 0;     // the retrace the credits' stage was first seen in: they have no scene's clock

const char* stateName(LibState s) {
    constexpr const char* names[] = {"off", "page", "starting", "playing", "whole", "leaving", "pictures"};
    return names[int(s)];
}

const LibPart* part() { return s_card >= 0 && s_card < int(s_cards.size()) ? s_cards[size_t(s_card)] : nullptr; }

void go(LibState s, const char* why) {
    const LibPart* p = part();
    logf("scenes", "%s -> %s (%s)%s%s, retrace %u", stateName(s_state), stateName(s), why, p ? ": " : "",
         p ? p->id : "", viRetraceCount());
    s_state = s;
    s_since = SDL_GetTicks();
    s_polls = 0;
    s_holdSince = 0;
}

u32 record() { return gameSym("StageSlotA"); }
bool theaterOn() {
    const u32 r = record();
    return r && rd32(r + kTheater) == 1;
}
bool radioUp() {  // (the Codec's own bit of the game's pause mask: from its opening to its close, in any stage)
    static const u32 mask = gameSym("PauseMask");
    return mask && (rd32(mask) & 1) != 0;
}

std::string name8(u32 at) {
    std::string s;
    for (u32 i = 0; i < 8; i++) {
        const u32 ch = rd8(at + i);
        if (!ch) break;
        s += char(ch);
    }
    return s;
}
void setName8(u32 at, const char* name) {
    const size_t n = name ? strlen(name) : 0;
    for (u32 i = 0; i < 8; i++) wr8(at + i, i < n && i < 7 ? u8(name[i]) : 0);
}

// The record's own names of the stage and the module, and the stages before, are the game's to write
bool gamesOwn(u32 at) { return (at >= 0x20 && at < 0x40) || (at >= 0xDC && at < 0x108); }

void keepRecord() {
    const u32 r = record();
    if (!s_varsAt)
        if (const u32 at = gameSym("CardVars")) s_varsAt = rd32(at + 8);
    s_record.resize(kRecordSize);
    s_vars.resize(kVarsSize);
    for (u32 i = 0; i < kRecordSize; i++) s_record[i] = u8(rd8(r + i));
    for (u32 i = 0; i < kVarsSize; i++) s_vars[i] = s_varsAt ? u8(rd8(s_varsAt + i)) : 0;
}
void putRecordBack() {
    const u32 r = record();
    if (s_record.empty() || !r || !s_varsAt) return;
    for (u32 i = 0; i < kRecordSize; i++)
        if (!gamesOwn(i)) wr8(r + i, s_record[i]);
    for (u32 i = 0; i < kVarsSize; i++) wr8(s_varsAt + i, s_vars[i]);
}

// what the title's script would have set for the part
void setMarks(const LibPart& p) {
    const u32 r = record();
    if (!r || !s_varsAt) return;
    if (p.kind != LibKind::Credits) wr16(r + kMark, p.mark);
    wr32(r + kTheater, 1);
    for (const Left& l : kLeft)
        if (p.page >= l.page) wr8(r + l.at, l.value);
    wr16(s_varsAt + kPageVar, std::min<u32>(p.page, 45));
    wr16(s_varsAt + kFromPartVar, p.page ? 1 : 0);
    if (p.page == kRexPage) wr32(s_varsAt + kRexVar, 1);  // (0, and it is the player's fight that begins)
    if (p.inTitle()) {
        wr8(s_varsAt + kChoiceVar, 0);
        wr16(s_varsAt + kScreenVar, 3);
    }
}

// the script's `load` becomes this one
void give(u32 cmd, const char* stage, const char* module, const char* const* models, u32 discs) {
    for (u32 i = 0; i < kCommandSize; i++) wr8(cmd + i, 0);
    setName8(cmd + kStage, stage);
    setName8(cmd + kModule, module);
    wr8(cmd + kHasModule, 1);
    u32 n = 0;
    for (int i = 0; models && i < 2; i++) {
        const char* m = models[i];
        if (!m) continue;
#if defined(MGSTT_REGION_JAPAN)
        if (!strcmp(m, "jhU_dmo")) m = "jhJ_dmo";  // (Japan's Johnny; the script asks the disc's country)
#endif
        setName8(cmd + kModels + 8 * n++, m);
    }
    wr32(cmd + kModelCount, n);
    wr8(cmd + kHasModels, n != 0);
    if (!strcmp(stage, "n_title")) {
        wr32(cmd + kProc, kTitleProc);
        wr8(cmd + kHasProc, 1);
    }
    wr8(cmd + kDiscs, discs);
}

void begin(u32 cmd, const char* why) {
    const LibPart& p = *part();
    putRecordBack();
    setMarks(p);
    s_marksAgain = 2;  // (the title's script zeroes its count after its own `load`: set again when it is through)
    const bool other = p.disc != discNumber() + 1;
    const u32 disc = 1u << (p.disc - 1);
    give(cmd, p.stage, p.module[s_chapter.costume], s_chapter.costume ? p.dressed : p.models,
         p.page && !p.inTitle() && p.kind != LibKind::Credits ? disc : other ? disc : 0);
    s_scene = 0;
    s_called = false;
    s_title = false;
    s_pictureDone = false;
    s_shotAt = 0;
    s_shotTries = 0;
    s_clockRuns = 0;
    s_quiet = 0;
    s_creditsFrom = 0;
    go(s_toMake.empty() ? LibState::Starting : LibState::Pictures, why);
    if (other) logf("scenes", "%s is on disc %d", p.id, p.disc);
    cinematicFastForward(true);  // (unseen until its first picture)
}

void chapterIs(LibChapter c) {
    if (c == s_chapter && !s_cards.empty()) return;
    s_chapter = c;
    s_cards.clear();
    for (const LibPart& p : kParts)
        if (p.chapters & (c.otacon ? kLibOtacon : kLibMeryl)) s_cards.push_back(&p);
    s_cursor = 0;
    s_card = -1;
}
int cardOfPage(u32 page) {
    for (int i = 0; i < int(s_cards.size()); i++)
        if (s_cards[size_t(i)]->page == page) return i;
    return -1;
}

// The game is held here, inside its script's `load`, until the page is done with
void page(u32 cmd, const char* why, int cursor = -1) {
    cinematicFastForward(false);
    cinematicSpeed(0);
    if (cursor >= 0) s_cursor = cursor;
    else if (s_card >= 0) s_cursor = s_card;
    s_chosen = false;
    s_onward = false;
    s_toMake.clear();
    s_stopPictures = false;
    s_speed = 1;
    go(LibState::Page, why);
    s_mutex.unlock();
    gfx::theaterHold();
    s_mutex.lock();
    if (!s_toMake.empty()) {
        s_making = 0;
        s_card = s_toMake[0];
        return begin(cmd, "the pictures");
    }
    if (s_chosen && part()) return begin(cmd, s_onward ? "from here on" : "a card");
    // the chapters again: as the title's own script goes back to them
    putRecordBack();
    if (const u32 r = record()) wr32(r + kTheater, 0);
    if (s_varsAt) {
        wr16(s_varsAt + kPageVar, 0);
        wr16(s_varsAt + kFromPartVar, 0);
        wr8(s_varsAt + kChoiceVar, 0);
        wr16(s_varsAt + kScreenVar, 3);
    }
    give(cmd, "n_title", "r_title", nullptr, 0);
    if (s_state != LibState::Off) go(LibState::Off, "back to the chapters");
}

// (Pictures) the next one, or the page
void nextPicture(u32 cmd) {
    if (!s_stopPictures && ++s_making < s_toMake.size()) {
        s_card = s_toMake[s_making];
        return begin(cmd, "the next picture");
    }
    s_card = -1;
    page(cmd, s_stopPictures ? "the pictures stopped" : "the pictures made");
}

void shown(const char* why) {
    if (s_state != LibState::Starting) return;
    cinematicFastForward(false);
    s_speed = 1;
    s_shownAt = SDL_GetTicks();
    go(s_onward ? LibState::Whole : LibState::Playing, why);
}

void leave(const char* why) {
    cinematicSpeed(0);
    s_speed = 1;
    cinematicFastForward(true);
    s_leaveTried = 0;
    s_quiet = 0;
    go(LibState::Leaving, why);
}

void setSpeed(int k) {
    s_speed = k;
    s_shownAt = SDL_GetTicks();
    cinematicSpeed(k);
}

// a picture being made: the game at its own pace, still covered and silent
void quietPace() {
    cinematicFastForward(false);
    setAudioSpeed(1.0, true);
}

// the moment of a card's picture; (lab) MGSTT_THEATER_SHOTS="p05=2@40.5,...": another one, to choose them
std::pair<int, float> shotOf(const LibPart& p) {
    static const std::map<std::string, std::pair<int, float>> other = [] {
        std::map<std::string, std::pair<int, float>> m;
        for (const char* s = envGet("MGSTT_THEATER_SHOTS"); s && *s;) {
            const char *eq = strchr(s, '='), *end = strchr(s, ',');
            int scene = 0;
            float at = 0.f;
            if (eq && (!end || eq < end) && sscanf(eq + 1, "%d@%f", &scene, &at) == 2) m[std::string(s, eq)] = {scene, at};
            s = end ? end + 1 : nullptr;
        }
        return m;
    }();
    if (const auto it = other.find(p.id); it != other.end()) return it->second;
    return {p.shotScene, p.shotAt};
}

// (lab) MGSTT_SCENE_SWEEP=1: a whole chapter unseen and silent at the skip's speed, from the theater's first stage
// on - with MGSTT_CUT_TRIM_DUMP=1 each step's record. The test presses CONTINUE.
bool sweeping(const std::string& asked) {
    static const bool on = envFlag("MGSTT_SCENE_SWEEP");
    static bool running = false;
    if (on && !running && asked == kFirstStage) {
        running = cinematicFastForward(true);
        logf("scenes", "sweep: the chapter from %s, unseen%s", asked.c_str(), running ? "" : " (refused: the boot skip)");
    }
    return on;
}

bool isPlaying() { return s_state == LibState::Playing || (s_state == LibState::Whole && !s_title); }

}  // namespace

// A script's `load`, read whole, before the game acts on it (hooks.txt)
void sceneLibLoad(u32 cmd) {
    static const bool off = envGet("MGSTT_THEATER") && atoi(envGet("MGSTT_THEATER")) == 0;
    const std::string asked = name8(cmd + kStage);
    if (off || asked.empty() || sweeping(asked)) return;
    std::lock_guard lock(s_mutex);
    const LibPart* p = part();
    const bool title = asked == "n_title";
    if (!theaterOn()) {
        // the credits' end: the theater's own end, its flag already off. Anything else: another game began
        if (title && p && p->kind == LibKind::Credits && s_state != LibState::Off)
            return page(cmd, "the chapter's end", s_state == LibState::Whole ? 0 : -1);
        if (s_state != LibState::Off) {
            cinematicFastForward(false);
            cinematicSpeed(0);
            go(LibState::Off, "no longer the theater");
        }
        return;
    }
    if (asked == kFirstStage && s_state != LibState::Starting && s_state != LibState::Pictures) {  // a chapter chosen
        LibChapter c;
        keepRecord();
        c.costume = s_record[kCostume] != 0;
        c.otacon = (s_vars[kChapterVar] & 1) != 0;
        chapterIs(c);
        s_card = -1;
        return page(cmd, c.otacon ? c.costume ? "Otacon's chapter, in costume" : "Otacon's chapter"
                         : c.costume ? "Meryl's chapter, in costume" : "Meryl's chapter");
    }
    switch (s_state) {
    case LibState::Leaving: return page(cmd, "Back");
    case LibState::Starting:
    case LibState::Playing:
        if (title || (asked == "ending" && p && p->kind != LibKind::Credits)) page(cmd, "the part's end");
        return;
    case LibState::Pictures:
        if (s_pictureDone || title || asked == "ending") nextPicture(cmd);
        return;
    case LibState::Whole: {
        s_title = title;
        if (title) {
            cinematicSpeed(0);  // (the game's own page between two parts: at its own pace)
            return;
        }
        const int now = asked == "ending" ? cardOfPage(46) : s_varsAt ? cardOfPage(rd16(s_varsAt + kPageVar)) : -1;
        if (now >= 0 && now != s_card) {
            s_card = now;
            s_scene = 0;
            s_creditsFrom = 0;
            s_shownAt = SDL_GetTicks();
            logf("scenes", "whole: now %s", part()->id);
        }
        if (s_speed != 1) cinematicSpeed(s_speed);
        return;
    }
    default: return;
    }
}

void sceneLibStageSet(const std::string& stage) {
    std::lock_guard lock(s_mutex);
    const LibPart* p = part();
    if ((s_state != LibState::Starting && s_state != LibState::Pictures) || !p || stage != p->stage) return;
    if (s_scene) return;  // (its later scenes begin with the same stage again: the story's mark has gone on by then)
    // (asked for with its disc only so that the game puts it in: the theater's own `load` names none here)
    if (p->inTitle() || !p->page || p->kind == LibKind::Credits)
        if (const u32 r = record()) wr16(r + kOnDisc, 0);
    s_marksAgain = 2;
}

// Each pass of the game's actors, before the first of them (hooks.txt): where the game's own scripts would run
void sceneLibFrame(Ctx& c) {
    std::lock_guard lock(s_mutex);
    if (s_state == LibState::Off) return;
    const LibPart* p = part();
    if (s_marksAgain > 0 && p && !s_scene) {
        s_marksAgain--;
        setMarks(*p);
    }
    const bool leaving = s_state == LibState::Leaving || (s_state == LibState::Pictures && s_pictureDone);
    // A scene is passed and a call hung up first, by the game's own buttons (sceneLibPad): most parts' scripts then
    // `load` the next stage themselves, which is the way out. Gone to another stage in the middle of a scene the game
    // stopped or crashed: its player's reads of the drive came in after its memory was another's (24/12)
    if (!leaving || !theaterOn() || radioUp() || cutTrimPlaying()) {
        s_quiet = 0;
        return;
    }
    if (++s_quiet < 30) return;  // (half a second of the game's time: what was being read has come)
    if (rd32(kLoadWord) || rd32(kLoadWord + 4) || rd32(kLoadWord + 8)) return;  // (a stage is being gone to already)
    const u64 now = SDL_GetTicks();
    if (s_leaveTried && now - s_leaveTried < 500) return;
    s_leaveTried = now;
    // `load "n_title" -r "r_title" -c 180720`, as the theater's scripts end a part, in a frame of its own on the stack
    const auto r = std::to_array(c.r);
    const auto f = std::to_array(c.f), ps1 = std::to_array(c.ps1);
    const auto cr = std::to_array(c.cr);
    const u32 lr = c.lr, ctr = c.ctr, so = c.so, ov = c.ov, ca = c.ca, frame = c.r[1] - 0x80, cmd = frame + 0x10;
    wr32(frame, c.r[1]);
    c.r[1] = frame;
    give(cmd, "n_title", "r_title", nullptr, 0);
    sceneLibLoad(cmd);  // (the page: another part's `load` or the chapters')
    const u32 discs = rd8(cmd + kDiscs);
    if (const u32 rec = record()) wr16(rec + kOnDisc, discs);
    c.r[3] = cmd;
    if (discs && !(discs & (1u << discNumber()))) {
        c.r[4] = discs == 2 ? 2 : 1;
        dispatch(c, kOtherDiscCommand);
    } else {
        dispatch(c, kLoadCommand);
    }
    logf("scenes", "left the part: load word %08X", rd32(kLoadWord));
    std::copy(r.begin(), r.end(), c.r);
    std::copy(f.begin(), f.end(), c.f);
    std::copy(ps1.begin(), ps1.end(), c.ps1);
    std::copy(cr.begin(), cr.end(), c.cr);
    c.lr = lr, c.ctr = ctr, c.so = so, c.ov = ov, c.ca = ca;
}

void sceneLibDemoPicked(u32, const std::string&) {
    std::lock_guard lock(s_mutex);
    if (s_state == LibState::Off) return;
    s_scene++;
    s_clockRuns = 0;
    s_clock = 0;
    shown("its first scene");
}

void sceneLibCodecOpened() {
    std::lock_guard lock(s_mutex);
    if (s_state == LibState::Whole && s_title) {  // (a call of the title stage's own, between two parts)
        const int now = s_varsAt ? cardOfPage(rd16(s_varsAt + kPageVar)) : -1;
        if (now >= 0) s_card = now;
        s_title = false;
        s_shownAt = SDL_GetTicks();
        if (s_speed != 1) cinematicSpeed(s_speed);
        if (part()) logf("scenes", "whole: now %s, a call", part()->id);
        return;
    }
    const LibPart* p = part();
    if (!p || !p->inTitle() || s_called) return;
    s_called = true;
    if (s_state == LibState::Pictures && p->kind == LibKind::Codec) {
        s_shotAt = SDL_GetTicks() + (p->shotAt > 0.f ? u64(p->shotAt * 1000.f) : 2600u);  // (the faces come up after the screen)
        quietPace();
    }
    shown("its call");
}

void sceneLibTick() {
    std::lock_guard lock(s_mutex);
    const u64 now = SDL_GetTicks();
    const LibPart* p = part();
    switch (s_state) {
    case LibState::Starting:
        if (p && p->kind == LibKind::Credits && currentStage() == p->stage) shown("the credits");
        [[fallthrough]];
    case LibState::Leaving:
        gfx::theaterPresent();
        if (now - s_since > kUnseenMaxMs) {
            cinematicFastForward(false);
            s_shownAt = now;
            go(LibState::Playing, "hidden too long: shown");
        }
        break;
    case LibState::Pictures:
        gfx::theaterPresent();
        if (now - s_since > 2 * kUnseenMaxMs && !s_pictureDone) {
            logf("scenes", "no picture of %s", p ? p->id : "?");
            s_pictureDone = true;
        }
        break;
    default: break;
    }
    if (!p || s_pictureDone) return;
    // The card's picture: at its moment, when the part is seen anyway or while they are being made (covered then)
    const bool making = s_state == LibState::Pictures;
    if (!making && !isPlaying()) return;
    const bool credits = p->kind == LibKind::Credits;
    if (credits && !s_creditsFrom && currentStage() == p->stage) s_creditsFrom = viRetraceCount();
    if (const u32 clock = cutTrimClock(); clock != s_clock) {
        s_clockRuns = clock > s_clock && clock - s_clock < 600 ? s_clockRuns + 1 : 0;
        s_clock = clock;
    }
    if (!s_shotAt) {
        const auto [scene, second] = shotOf(*p);
        const bool there = p->kind == LibKind::Codec ? !making && s_called && now - s_shownAt > 6000
                           : credits ? s_creditsFrom && viRetraceCount() - s_creditsFrom >= u32(second * 60.f)
                                                     : s_scene == scene && s_clockRuns >= 3 && s_clock >= u32(second * 300.f);
        if (!there) return;
        if (!making && std::filesystem::exists(std::filesystem::path(sceneLibPictureFile(*p)))) {
            s_pictureDone = true;
            return;
        }
        s_shotAt = now;
        if (making) quietPace();
        logf("scenes", "picture of %s: scene %d at %.1f s", p->id, s_scene, cutTrimClock() / 300.0);
        return;
    }
    if (now < s_shotAt + 400) return;  // (the first pictures after the hidden run: the game's effects fill again)
    if (s_shotTries == 0 || now - s_shotAt > 400 + u64(s_shotTries) * 700) {
        if (s_shotTries == 0) {
            gfx::theaterPictureAsk();
            s_shotTries = 1;
            return;
        }
        const bool last = s_shotTries >= 8;
        const std::string file = sceneLibPictureFile(*p);
        if (file.empty() || gfx::theaterPicture(file.c_str(), last, p->kind) || last) {
            s_pictureDone = true;
            s_made++;
            s_leaveTried = 0;
            logf("scenes", "picture of %s made (try %d)", p->id, s_shotTries);
            if (making) cinematicFastForward(true);
            return;
        }
        gfx::theaterPictureAsk();
        s_shotTries++;
    }
}

void sceneLibPad(u16& buttons) {
    std::lock_guard lock(s_mutex);
    if (s_state == LibState::Off || s_state == LibState::Page) return;
    const u64 now = SDL_GetTicks();
    const bool making = s_state == LibState::Pictures;
    if (isPlaying() || (making && !s_stopPictures)) {
        // Back, held: the list again (a short press is the game's: it is the Codec's too)
        if (!(buttons & PAD_BUTTON_B)) s_holdSince = 0, s_holdDone = false;
        else if (!s_holdSince) s_holdSince = now;
        else if (!s_holdDone && now - s_holdSince >= kHoldMs) {
            s_holdDone = true;
            if (making) {
                s_stopPictures = true;
                s_pictureDone = true;
                s_leaveTried = 0;
                cinematicFastForward(true);
                logf("scenes", "the pictures: stopped by the player");
            } else {
                leave("Back held");
            }
        }
    }
    if (isPlaying()) {  // Y: x1, x2, x4 and round again
        static bool was = false;
        const bool down = (buttons & PAD_BUTTON_Y) != 0;
        if (down && !was) setSpeed(s_speed == 1 ? 2 : s_speed == 2 ? 4 : 1);
        was = down;
        buttons &= u16(~PAD_BUTTON_Y);
    }
    if (!making && s_state != LibState::Leaving && s_state != LibState::Starting) return;
    // hidden: none of the player's buttons reach the game, and what has to be passed is, by the game's own buttons
    buttons = 0;
    const u32 step = s_polls++ % 48;
    const LibPart* p = part();
    const bool leaving = s_state == LibState::Leaving || (making && s_pictureDone);
    // a scene is passed, a call hung up: on the way out, and before the picture's scene
    if (leaving ? radioUp() || cutTrimPlaying() || now - s_since > 6000
                : making && p && p->kind != LibKind::Codec &&
                      ((s_called && radioUp()) || (s_scene < shotOf(*p).first && cutTrimPlaying()))) {
        if (step < 12) buttons = PAD_BUTTON_START;
        else if (step >= 24 && step < 36) buttons = PAD_BUTTON_A;
    } else if (!leaving && making && p && !p->inTitle() && radioUp()) {  // (a call before the picture's scene)
        if (step < 12) buttons = PAD_BUTTON_START;
        else if (step >= 24 && step < 36) buttons = PAD_BUTTON_A;
    } else if (!leaving && p && p->inTitle() && !s_called && currentStage() == "n_title") {
        // the title's page before the call: CONTINUE
        if (step < 12) buttons = PAD_BUTTON_LEFT;
        else if (step >= 24 && step < 36) buttons = PAD_BUTTON_A;
    }
}

bool demoTheaterOn() {
    static bool on = false;  // until the title is back: as the page closes the last stage seen is still the game's
    std::lock_guard lock(s_mutex);
    if (s_state != LibState::Off || theaterOn()) on = true;
    else if (on && currentStage() == "n_title") on = false;
    return on;
}
bool sceneLibHidden() {
    std::lock_guard lock(s_mutex);
    return s_state == LibState::Starting || s_state == LibState::Leaving || s_state == LibState::Pictures;
}
bool sceneLibPageOpen() {
    std::lock_guard lock(s_mutex);
    return s_state == LibState::Page;
}
LibState sceneLibState() {
    std::lock_guard lock(s_mutex);
    return s_state;
}
LibChapter sceneLibChapter() { return s_chapter; }
const std::vector<const LibPart*>& sceneLibParts() { return s_cards; }
int sceneLibCursor() { return s_cursor; }
bool sceneLibDiscHere(const LibPart& p) { return p.disc == discNumber() + 1 || !discPath(p.disc - 1).empty(); }

void sceneLibPlay(int card, bool onward) {
    std::lock_guard lock(s_mutex);
    if (s_state != LibState::Page || card < 0 || card >= int(s_cards.size())) return;
    if (!sceneLibDiscHere(*s_cards[size_t(card)])) return;
    s_card = s_cursor = card;
    s_onward = onward;
    s_chosen = true;
    go(LibState::Starting, onward ? "chosen, to the end" : "chosen");
}

void sceneLibMakePictures() {
    std::lock_guard lock(s_mutex);
    if (s_state != LibState::Page) return;
    s_toMake.clear();
    std::error_code ec;
    for (int i = 0; i < int(s_cards.size()); i++) {
        const LibPart& p = *s_cards[size_t(i)];
        const std::string f = sceneLibPictureFile(p);
        if (!f.empty() && !std::filesystem::exists(std::filesystem::path(f), ec) && sceneLibDiscHere(p))
            s_toMake.push_back(i);
    }
    // (the disc in the drive first: one change at most)
    std::stable_partition(s_toMake.begin(), s_toMake.end(),
                          [](int i) { return s_cards[size_t(i)]->disc == discNumber() + 1; });
    if (s_toMake.empty()) return;
    s_card = -1;
    go(LibState::Pictures, "the pictures asked for");
}

void sceneLibClose() {
    std::lock_guard lock(s_mutex);
    if (s_state != LibState::Page) return;
    s_chosen = false;
    s_toMake.clear();
    go(LibState::Off, "closed");
}

void sceneLibStateLoaded() {
    std::lock_guard lock(s_mutex);
    if (s_state == LibState::Off) return;
    s_chosen = false;
    s_toMake.clear();
    cinematicFastForward(false);
    cinematicSpeed(0);
    go(LibState::Off, "a save state was loaded");
}

std::string sceneLibPictureFile(const LibPart& part) {
    static const std::string dir = [] {
        std::string d = envGet("MGSTT_CACHE_DIR") ? envGet("MGSTT_CACHE_DIR") : "";
        if (d.empty()) d = mods::userDir() + (mods::dataDirGiven() ? "cache/" : "");
        if (!d.empty() && d.back() != '/' && d.back() != '\\') d += '/';
        return d + "theater/";
    }();
    return dir + part.id + (s_chapter.costume ? "c" : "") + ".png";
}
int sceneLibPicturesDone() { return s_made; }

LibOverlay sceneLibOverlay() {
    std::lock_guard lock(s_mutex);
    LibOverlay o;
    const u64 now = SDL_GetTicks();
    o.card = s_card;
    o.speed = s_speed;
    o.playing = isPlaying();
    o.cover = s_state == LibState::Starting || s_state == LibState::Leaving || s_state == LibState::Pictures;
    o.shownFor = double(now - s_shownAt) / 1000.0;
    if (s_holdSince) o.hold = std::min(1.f, float(now - s_holdSince) / float(kHoldMs));
    if (s_state == LibState::Pictures) o.made = int(s_making), o.toMake = int(s_toMake.size());
    return o;
}

}  // namespace rt
