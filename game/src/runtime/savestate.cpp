// Save states (savestate.h): slots on disk, taken and restored at a safepoint.
//
// A request (hotkey, menu) waits for the guest's next safepoint (state::service). Saving hands
// control to the root (the main thread's own stack, threads.cpp), which copies everything while
// no fiber runs; the file is compressed and written on a worker thread meanwhile. Loading reads
// and checks the file first, lets Aurora finish reading guest memory, and has the root put
// everything back; the code then continues inside the service call that saved the state, as
// it was then (so nothing in service may hold a heap object across the switch).
//
// File: a header (the build, the mods and the host layout it needs, when and where it was saved, and its own checksum)
// and the zstd-compressed snapshot stream. Each edition has files of its own (they are not interchangeable). It is written
// beside the slot's file and takes its place only when it is whole; the player is told once it has.
#include "vr/vr.h"
#include "game_id.h"
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_stdinc.h>
#include <xxhash.h>
#include <zstd.h>

#include <atomic>
#include <cstddef>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <memory>
#include <thread>

#include "runtime.h"
#include "achievements.h"
#include "camera.h"
#include "code_patch.h"
#include "cover.h"
#include "cut_trim.h"
#include "file_mods.h"
#include "gfx/lang.h"
#include "mods.h"
#include "os.h"
#include "realtime_codec.h"
#include "savestate.h"
#include "settings.h"
#include "scene_library.h"
#include "scene_sound.h"
#include "stage_area.h"

namespace rt::state {

volatile bool g_pending = false;

namespace {

constexpr u32 kVersion = 6;  // 2: the port arena (memory.cpp); 3: RetroAchievements progress;
// 4: MEM1's heap extension (memory.cpp, hle_game.cpp); 5: the VR Missions;
// 6: the cutscene and the PlayStation's sounds that play, the mods, where it was saved
#if defined(MGSTT_REGION_KOREAN)
constexpr char kEdition[] = "GGSJA4KO", kFileEdition[] = "GGSJA4-KO";
#else
constexpr char kEdition[] = MGSTT_GAME_ID, kFileEdition[] = MGSTT_GAME_ID;
#endif
struct Header {
    char magic[4];  // "MGST"
    u32 version;
    char game[8];  // the edition
    u64 exeBase, exeHash, guestBase, stacksBase;
    u64 savedTb;  // host time base when saved (timers move by the difference)
    s64 savedUnix;  // wall clock (the menu shows it)
    u64 payloadSize, payloadHash, compressedSize;
    // (from version 6 on)
    u64 mods;  // the disc's files as the mods of then made them (filemods::signature)
    u32 disc;  // the one in the drive, 0 or 1
    u32 reserved;
    char place[40];  // the area, as stagearea names it
    u64 own;  // the checksum of all the above
};
static_assert(sizeof(Header) == 152);
constexpr u64 kMostPayload = 1ull << 30;
u64 ownSum(const Header& h) { return XXH3_64bits(&h, offsetof(Header, own)); }
void setGame(Header& h) { memcpy(h.game, kEdition, std::min(sizeof h.game, sizeof kEdition - 1)); }
bool sameGame(const Header& h) {
    Header mine{};
    setGame(mine);
    return !memcmp(h.game, mine.game, sizeof h.game);
}
std::filesystem::path pathOf(const std::string& s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }
const char* placeNow() {
    const std::string stage = currentStage();
    if (stage.compare(0, 4, "demo") == 0) return "Cutscene";
    return stagearea::name(stage.compare(0, 3, "vr_") == 0 ? "vr_a" : stage.substr(0, 7));
}

Op s_op = Op::None;
int s_slot = 1;
// What the root just did. Globals survive a load (the stacks do not): after one, the code goes
// on in the service call that saved the state, and learns here what happened.
enum class Done { None, Saved, Loaded } s_done = Done::None;
int s_doneSlot = 0;
Writer s_writer;  // the snapshot the root writes
std::vector<u8> s_loadPayload;  // the snapshot the root reads
u64 s_loadSavedTb = 0;
std::string s_error;  // why a load did not happen
std::thread s_writeThread;
std::atomic<int> s_written{
    0};  // what became of the last file, once: its slot, or less than 0 if it could not be written
std::atomic<bool> s_noRoom{false};
u64 s_savedTb = 0;

bool automated() {
    static const bool a = envFlag("MGSTT_BACKGROUND") || envFlag("MGSTT_HEADLESS") || rt::envGet("MGSTT_INPUT");
    return a;
}

std::string stateDir() {
    static const std::string dir = [] {
        std::string d;
        if (const char* e = rt::envGet("MGSTT_STATE_DIR"); e && *e) d = e;
        else if (automated()) d = "build/test_cache/states";
        else if (const std::string u = mods::userDir(); !u.empty()) {
            d = u + "states";
        } else {
            d = "states";
        }
        std::error_code ec;
        std::filesystem::create_directories(d, ec);
        return d;
    }();
    return dir;
}

void finishWrite() {
    if (s_writeThread.joinable()) s_writeThread.join();
}

// The root: the snapshot, in this order (loadState below reads it back the same way).
void rootSave() {
    Writer& w = s_writer;
    w.buf.clear();
    w.buf.reserve(48u << 20);
    s_savedTb = tbNow();
    memSaveState(w);
    threadsSaveState(w);
    cpuSaveState(w);
    eventsSaveState(w);
    hwSaveState(w);
    gxFifoSaveState(w);
    // (another sound library's place, which this game never used: the states of earlier versions have it)
    w.section("MUSY");
    w.pod(u32(0));
    w.pod(false);
    axSaveState(w);
    hleSaveState(w);
    vr::saveState(w);
    coverSaveState(w);
    cutTrimSaveState(w);
    sceneSoundSaveState(w);
    gfx::bridgeSaveState(w);
    ra::saveState(w);
    w.section("END ");
    s_done = Done::Saved;
}

void rootLoad() {
    Reader r;
    r.p = s_loadPayload.data();
    r.end = r.p + s_loadPayload.size();
    r.tbDelta = s64(tbNow() - s_loadSavedTb);
    memLoadState(r);
    threadsLoadState(r);
    cpuLoadState(r);
    eventsLoadState(r);
    hwLoadState(r);
    gxFifoLoadState(r);
    r.section("MUSY");
    u32 unusedSize = 0;
    bool unusedList = false;
    r.pod(unusedSize);
    r.pod(unusedList);
    axLoadState(r);
    hleLoadState(r);
    vr::loadState(r);
    coverLoadState(r);
    cutTrimLoadState(r);
    sceneSoundLoadState(r);
    gfx::bridgeLoadState(r);
    ra::loadState(r);
    r.section("END ");
    // (the file's checksum matched: a mismatch here is a bug, and the machine is half restored)
    if (!r.ok) fatal("save state %d did not fit this build's layout", s_doneSlot);
    s_done = Done::Loaded;
}

// compress and write on a worker thread (the game goes on)
void startWrite(int slot) {
    std::vector<u8> data;
    data.swap(s_writer.buf);
    const HostLayout lay = hostLayout();
    Header h{};
    memcpy(h.magic, "MGST", 4);
    h.version = kVersion;
    setGame(h);
    h.exeBase = lay.exeBase;
    h.exeHash = lay.exeHash;
    h.guestBase = lay.guestBase;
    h.stacksBase = lay.stacksBase;
    h.savedTb = s_savedTb;
    h.savedUnix = s64(time(nullptr));
    h.disc = u32(discNumber());
    h.mods = filemods::signature(discNumber());
    snprintf(h.place, sizeof h.place, "%s", placeNow());
    const std::string path = slotPath(slot);
    s_writeThread = std::thread([h, data = std::move(data), path, slot]() mutable {
        const u64 t0 = tbNow();
        h.payloadSize = data.size();
        h.payloadHash = XXH3_64bits(data.data(), data.size());
        std::vector<u8> z(ZSTD_compressBound(data.size()));
        const size_t n = ZSTD_compress(z.data(), z.size(), data.data(), data.size(), 1);
        if (ZSTD_isError(n)) {
            logf("state", "slot %d: compression failed (%s)", slot, ZSTD_getErrorName(n));
            s_noRoom = false, s_written = -slot;
            return;
        }
        h.compressedSize = n;
        h.own = ownSum(h);
        const std::string tmp = path + ".tmp";
        std::error_code ec, none;
        const auto space = std::filesystem::space(pathOf(path).parent_path(), ec);
        const bool room = ec || space.available > n + (8u << 20);
        ec.clear();
        bool ok = false;
        if (room) {
            std::unique_ptr<FILE, decltype(&fclose)> file(fopen(tmp.c_str(), "wb"), fclose);
            ok = file && fwrite(&h, sizeof h, 1, file.get()) == 1 && fwrite(z.data(), 1, n, file.get()) == n;
            if (file) ok = fclose(file.release()) == 0 && ok;
            if (ok) std::filesystem::rename(pathOf(tmp), pathOf(path), ec);
            // (what was in the slot is still there: only what was begun goes)
            if ((!ok || ec) && std::filesystem::is_regular_file(pathOf(tmp), none))
                std::filesystem::remove(pathOf(tmp), none);
        }
        if (!ok || ec) {
            logf("state", "slot %d: cannot write %s (%s)", slot, path.c_str(),
                 room ? "the file" : "no room on the disk");
            s_noRoom = !room, s_written = -slot;
            return;
        }
        logf("state", "slot %d written: %s (%.1f MiB, %.0f ms)", slot, path.c_str(), double(n) / (1 << 20),
             double(tbNow() - t0) * 1000.0 / double(kTbClock));
        s_written = slot;
    });
}

// why this game cannot load the state a header describes (null: it can). Nothing is touched by asking
const char* refused(const Header& h, bool loading) {
    const HostLayout lay = hostLayout();
    if (h.version != kVersion || h.exeHash != lay.exeHash) return "STATE %d IS FROM ANOTHER VERSION OF TWIN SNAKES";
    if (h.own != ownSum(h)) return "STATE %d IS DAMAGED";
    if (!sameGame(h)) return "STATE %d IS OF ANOTHER EDITION OF THE GAME";
    // (Android: the program loads somewhere else every start)
    if (h.exeBase != lay.exeBase) return "STATE %d IS FROM AN EARLIER SESSION";
    if (h.guestBase != lay.guestBase || h.stacksBase != lay.stacksBase)
        return "STATE %d NEEDS A RESTART (MEMORY LAYOUT)";
    // (the game in it goes on reading the disc where that session's mods had put each file)
    if (h.disc > 1 || h.mods != filemods::signature(int(h.disc))) return "STATE %d WAS SAVED WITH OTHER MODS ON";
    if (loading && int(h.disc) != discNumber() && discPath(int(h.disc)).empty())
        return "STATE %d IS ON THE OTHER DISC, NOT FOUND";
    return nullptr;
}
// a state's header; false when the file is not one, or is cut short
bool readHeader(FILE* file, Header& h, const std::string& path) {
    if (fread(&h, sizeof h, 1, file) != 1 || memcmp(h.magic, "MGST", 4) != 0) return false;
    if (h.version != kVersion) return true;
    std::error_code ec;
    const u64 size = std::filesystem::file_size(pathOf(path), ec);
    return !ec && size == sizeof h + h.compressedSize;
}

std::string text(const char* fmt, int slot) {
    char buf[256];
    snprintf(buf, sizeof buf, lang::t(fmt), slot);
    return buf;
}
void message(const char* fmt, int slot) { gfx::toast(text(fmt, slot), 3.5); }

// read and check a slot's file into s_loadPayload (false: s_error says why)
bool readState(int slot) {
    finishWrite();  // (a save to this slot may still be on its way)
    const std::string path = slotPath(slot);
    std::unique_ptr<FILE, decltype(&fclose)> file(fopen(path.c_str(), "rb"), fclose);
    if (!file) {
        s_error = text("NO STATE IN SLOT %d", slot);
        return false;
    }
    Header h{};
    if (!readHeader(file.get(), h, path)) {
        s_error = text("STATE %d IS DAMAGED", slot);
        return false;
    }
    if (const char* why = refused(h, true)) {
        s_error = text(why, slot);
        return false;
    }
    std::vector<u8> z(size_t(h.compressedSize));
    const bool whole = fread(z.data(), 1, z.size(), file.get()) == z.size();
    file.reset();
    size_t n = 0;
    if (whole && h.payloadSize <= kMostPayload && ZSTD_getFrameContentSize(z.data(), z.size()) == h.payloadSize) {
        s_loadPayload.resize(size_t(h.payloadSize));
        n = ZSTD_decompress(s_loadPayload.data(), s_loadPayload.size(), z.data(), z.size());
    }
    if (!n || ZSTD_isError(n) || n != h.payloadSize || XXH3_64bits(s_loadPayload.data(), n) != h.payloadHash) {
        s_loadPayload.clear();
        s_error = text("STATE %d IS DAMAGED", slot);
        return false;
    }
    s_loadSavedTb = h.savedTb;
    return true;
}

}  // namespace

void finishWrites() { finishWrite(); }

std::string slotPath(int slot) {
    char name[48];
    snprintf(name, sizeof name, "/%s_slot%d.mgsstate", kFileEdition, slot);
    return stateDir() + name;
}

namespace {
// what is known of a slot without reading the state itself (looked at again when its file changes)
struct Slot {
    std::filesystem::file_time_type mtime{};
    bool there = false, whole = false;  // a file; with a header that can be read
    Header h{};
};
const Slot& lookAt(int slot) {
    static Slot slots[kAllSlots + 1];
    Slot& s = slots[slot];
    std::error_code ec;
    const std::string path = slotPath(slot);
    const bool there = std::filesystem::is_regular_file(pathOf(path), ec);
    const auto mtime = there ? std::filesystem::last_write_time(pathOf(path), ec) : std::filesystem::file_time_type{};
    if (s.there == there && s.mtime == mtime) return s;
    s = {mtime, there, false, {}};
    if (!there) return s;
    if (std::unique_ptr<FILE, decltype(&fclose)> file(fopen(path.c_str(), "rb"), fclose); file)
        s.whole = readHeader(file.get(), s.h, path);
    return s;
}
}  // namespace

bool slotTaken(int slot) { return slot >= 1 && slot <= kAllSlots && lookAt(slot).there; }

std::string slotInfo(int slot) {
    if (!slotTaken(slot)) return {};
    const Slot& s = lookAt(slot);
    if (!s.whole) return lang::t("DAMAGED");
    const struct tm lt = rt::os::localTime(time_t(s.h.savedUnix));
    const std::string language = settings::languageNow();
    char when[32];
    strftime(when, sizeof when,
             language == "en"                       ? "%m-%d %H:%M"
             : language == "ja" || language == "ko" ? "%m/%d %H:%M"
                                                    : "%d/%m %H:%M",
             &lt);
    std::string out = when;
    if (s.h.version == kVersion && s.h.place[0])
        out += std::string("  ") + lang::t(std::string(s.h.place, strnlen(s.h.place, sizeof s.h.place)));
    const char* const why = refused(s.h, false);
    if (why && !strcmp(why, "STATE %d WAS SAVED WITH OTHER MODS ON"))
        out += std::string("  ") + lang::t("(OTHER MODS)");
    else if (why) out += std::string("  ") + lang::t("(ANOTHER VERSION)");
    return out;
}

void saveAsked(int slot) {
    static int asked = 0;
    static u64 since = 0;
    const u64 now = tbNow();
    if (slotTaken(slot) && !(asked == slot && now - since < 5 * kTbClock)) {
        asked = slot, since = now;
        char buf[320];
        snprintf(buf, sizeof buf, lang::t("SLOT %d HAS A STATE (%s): PRESS AGAIN TO REPLACE IT"), slot,
                 slotInfo(slot).c_str());
        gfx::toast(buf, 5.0);
        return;
    }
    asked = 0;
    request(Op::Save, slot);
}

void request(Op op, int slot) {
    if (slot < 1 || slot > kAllSlots) return;
    s_op = op;
    s_slot = slot;
    g_pending = true;
    g_irqPending = 1;
}

// At a safepoint, on the guest's fiber. No heap objects may live here across the root switch:
// after a load the code continues in the call that saved, with the stack as it was then.
void service(Ctx&) {
    g_pending = false;
    const Op op = s_op;
    s_op = Op::None;
    s_doneSlot = s_slot;
    s_done = Done::None;
    if (cutTrimActive()) {  // (seconds of a cutscene go by unseen, at the skip's speed: over in a moment)
        request(op, s_slot);
        return;
    }
    if (cinematicSkip()) {
        gfx::toast("NO SAVE STATE BEFORE THE TITLE SCREEN");
        return;
    }
    if (op == Op::Save) {
        if (demoTheaterOn()) {
            gfx::toast("NO SAVE STATES IN THE DEMO THEATER");
            return;
        }
        // (a call in the running game is half this program's, realtime_codec.cpp: not in the state. A report's is only looked at)
        if (realtimeCodecOwnsCall() && s_doneSlot < kReportFirst) {
            logf("state", "slot %d not saved: a Codec call in the game", s_doneSlot);
            gfx::toast("NO SAVE STATE DURING A LIVE CODEC CALL");
            return;
        }
        finishWrite();
        threadsYieldToRoot(rootSave);
    } else if (op == Op::Load) {
        if (!readState(s_doneSlot)) {
            logf("state", "%s", s_error.c_str());
            gfx::toast(s_error);
            return;
        }
        gfx::gpuDrain();  // Aurora reads guest memory (arrays, textures) until it has caught up
        threadsYieldToRoot(rootLoad);
    } else {
        return;
    }
    // here after the root's work (after a load: the save's own call, on the state's stack)
    if (s_done == Done::Saved) {
        startWrite(s_doneSlot);
        logf("state", "slot %d saved", s_doneSlot);  // (the player is told when it is on the disk: tellWritten)
    } else if (s_done == Done::Loaded) {
        s_loadPayload.clear();
        s_loadPayload.shrink_to_fit();
        gfx::bridgeAfterLoad();
        audio::flush();
        hleAfterLoad();
        codepatch::stateLoaded();
        filemods::stateLoaded();
        cameraStateLoaded();
        sceneLibStateLoaded();
        ra::afterLoad();
        g_irqPending = 1;
        logf("state", "slot %d loaded", s_doneSlot);
        if (s_doneSlot >= kAutoFirst) gfx::toast("AUTOSAVE LOADED");
        else message("STATE %d LOADED", s_doneSlot);
    }
    s_done = Done::None;
}

// (roadmap 10, autosave) Setting autosave: on entering an area in play, once the game has been quiet there for 3 s
// - sneaking (no alert, evasion or caution), Snake alive, no codec, pause or menu, no state request waiting - a save
// state goes into the oldest of the autosave slots (9-11, after the player's 8). The game's own saves through the
// Codec are left as they are. Loaded from GAME > Load the last autosave. MGSTT_AUTOSAVE_LOG=1: why one waits.
namespace {
std::filesystem::path autoPath(int slot) { return pathOf(slotPath(slot)); }
// the last file's end, told on the game's own thread
void tellWritten() {
    const int slot = s_written.exchange(0);
    if (!slot) return;
    if (slot < 0) {
        if (s_noRoom) message("NO ROOM ON THE DISK: STATE %d WAS NOT SAVED", -slot);
        else message("STATE %d COULD NOT BE WRITTEN: NOT SAVED", -slot);
    } else if (slot >= kReportFirst) gfx::toast("MOMENT SAVED FOR THE REPORT");
    else if (slot >= kAutoFirst) gfx::toast("AUTOSAVED");
    else message("STATE %d SAVED", slot);
}
// of a group of slots: an empty one, or the oldest
int oldestOf(int first, int count) {
    int slot = first;
    std::filesystem::file_time_type oldest = std::filesystem::file_time_type::max();
    std::error_code ec;
    for (int s = first; s < first + count; ++s) {
        const auto t = std::filesystem::last_write_time(autoPath(s), ec);
        if (ec) return s;
        if (t < oldest) oldest = t, slot = s;
    }
    return slot;
}
}  // namespace

void saveForReport() {
    const int slot = oldestOf(kReportFirst, kReportSlots);
    logf("state", "the moment of the report: %s, slot %d", currentStage().c_str(), slot);
    request(Op::Save, slot);
}

int autosaveLatest() {
    int best = 0;
    std::filesystem::file_time_type bestTime{};
    std::error_code ec;
    for (int s = kAutoFirst; s < kAutoFirst + kAutoSlots; ++s) {
        const auto t = std::filesystem::last_write_time(autoPath(s), ec);
        if (!ec && (!best || t > bestTime) && lookAt(s).whole && !refused(lookAt(s).h, false)) best = s, bestTime = t;
    }
    return best;
}

void autosaveTick() {
    tellWritten();
    if (!settings::get().autosave) return;
    static std::string lastStage;
    static u32 enteredAt = 0;
    static bool done = true;
    const std::string stage = currentStage();
    if (stage != lastStage) {
        lastStage = stage;
        enteredAt = viRetraceCount();
        done = false;
    }
    if (done || stage.compare(0, 4, "area") != 0 || !gameInPlay() || demoTheaterOn()) return;
    if (viRetraceCount() - enteredAt < 180) return;
    const bool busy = gameAlertPhase() != 0 || snakeLifeNow() <= 0 || codecShown() || gamePaused() || gfx::menuOpen() ||
                      g_pending || cinematicSkip();
    if (busy) {
        static const bool log = envFlag("MGSTT_AUTOSAVE_LOG");
        if (log && (viRetraceCount() - enteredAt) % 300 == 0)
            logf("state", "autosave in %s waits (alert %d, life %d, codec %d, pause %d, menu %d)", stage.c_str(),
                 gameAlertPhase(), snakeLifeNow(), int(codecShown()), int(gamePaused()), int(gfx::menuOpen()));
        return;
    }
    done = true;
    const int slot = oldestOf(kAutoFirst, kAutoSlots);
    logf("state", "autosave: %s, slot %d", stage.c_str(), slot);
    request(Op::Save, slot);
}

// MGSTT_STATE_SCRIPT="<seconds>:save|load:<slot>,...": saves and loads at those times (tests)
void scriptTick() {
    struct Step {
        double at;
        Op op;
        int slot;
    };
    static std::vector<Step> steps = [] {
        std::vector<Step> v;
        if (const char* s = rt::envGet("MGSTT_STATE_SCRIPT")) {
            while (*s) {
                char* end;
                const double at = strtod(s, &end);
                if (*end != ':') break;
                s = end + 1;
                const Op op = !strncmp(s, "save", 4) ? Op::Save : !strncmp(s, "load", 4) ? Op::Load : Op::None;
                while (*s && *s != ':' && *s != ',') s++;
                const int slot = *s == ':' ? int(strtol(s + 1, &end, 10)) : 1;
                if (*s == ':') s = end;
                if (op != Op::None) v.push_back({at, op, slot});
                while (*s == ',') s++;
            }
        }
        return v;
    }();
    if (steps.empty()) return;
    static const u64 start = tbNow();
    const double t = double(tbNow() - start) / double(kTbClock);
    if (t < steps.front().at) return;
    logf("state", "script: %s slot %d", steps.front().op == Op::Save ? "save" : "load", steps.front().slot);
    request(steps.front().op, steps.front().slot);
    steps.erase(steps.begin());
}

}  // namespace rt::state
