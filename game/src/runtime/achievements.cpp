// RetroAchievements through rcheevos' rc_client (extern/rcheevos, MIT), softcore only: save
// states, cheats and the port's options stay usable, and nothing is reported as hardcore.
//
// The game's memory as RetroAchievements sees a GameCube (rcheevos consoleinfo.c): addresses
// 0x00000000-0x017FFFFF are MEM1, big-endian bytes as stored - here at guest 0x80000000, the
// same physical layout as on hardware and in Dolphin (whose sets these are). The VM region the
// game runs from (0x7F000000+) is paged into MEM1 frames by the game itself, as on hardware, so
// what RetroAchievements reads is what it reads in Dolphin.
//
// Threads: everything rc_client does runs on the game's thread - the retrace handler (hw.cpp
// onVi) hands it the server's replies and calls rc_client_do_frame (which reads memory), the menu
// (gfx/menu.cpp, also the game's thread) logs in and lists. HTTP requests run on worker threads
// (WinHTTP on Windows, the system's libcurl on other platform, loaded at run time), badges are decoded
// there (libpng) and become ImGui textures on the game's thread.
#include "achievements.h"
#include "achievements_vr.h"
#include "http.h"

#include "mods.h"
#include "runtime.h"
#include "savestate.h"
#include "scene_library.h"
#include "settings.h"
#include "../common/disc_image.h"
#include "gfx/lang.h"

#include <aurora/imgui.h>
#include <SDL3/SDL_filesystem.h>
#include <png.h>
#include <rc_client.h>
#include <rc_consoles.h>
#include <rc_hash.h>
#include <rc_api_runtime.h>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

#if defined(_WIN32)
#include <windows.h>
#endif

#include "os.h"

namespace rt::ra {
namespace {

rc_client_t* s_client = nullptr;
std::string s_discPath;
std::string s_userAgent;
std::string s_hash;                  // the disc's RetroAchievements hash, once computed
std::atomic<bool> s_hashReady{false};
std::thread s_hashThread;
bool s_loginStarted = false, s_gameStarted = false;
bool s_busy = false;
std::string s_message;
std::vector<Popup> s_popups;

double now() { return double(tbNow()) / double(kTbClock); }

// kind: 0 the progress as
// the game starts, 1 an unlock, 2 leaderboards, 3 the set complete, 4 the connection / login; each off in ra_toast_mask
void popup(const std::string& title, const std::string& text, const std::string& badge = {}, int kind = 4,
           uint32_t points = 0) {
    const auto& st = settings::get();
    if (!st.raNotifications || !(st.raToastMask & (1 << kind))) return;
    const bool unlock = kind == 1;
    if (s_popups.size() >= 6) s_popups.erase(s_popups.begin());
    s_popups.push_back({title, text, badge, -1.0, unlock, points, kind});
}

// Two workers: the API (unlocks, pings, logins: small and in order) and images, so a slow
// badge never holds up an unlock.
struct Job {
    std::string url, post, type;
    std::function<void(bool ok, int status, std::string body)> done;  // on the worker
};
struct Queue {
    std::mutex m;
    std::condition_variable cv;
    std::deque<Job> jobs;
    std::thread thread;
};
Queue s_api, s_images;
std::mutex s_repliesMutex;
std::vector<std::function<void()>> s_replies;  // run on the game's thread (frame)

void runQueue(Queue* q) {
    for (;;) {
        Job j;
        {
            std::unique_lock lk(q->m);
            q->cv.wait(lk, [&] { return !q->jobs.empty(); });
            j = std::move(q->jobs.front());
            q->jobs.pop_front();
        }
        http::Request req;
        req.url = j.url;
        req.post = j.post;
        req.contentType = j.type;
        req.userAgent = s_userAgent;
        http::Response res = http::fetch(req);
        j.done(res.ok, res.status, std::move(res.body));
    }
}

void enqueue(Queue& q, Job j) {
    {
        std::lock_guard lk(q.m);
        if (!q.thread.joinable()) q.thread = std::thread(runQueue, &q);
        q.jobs.push_back(std::move(j));
    }
    q.cv.notify_one();
}

// --- the local server --------------------------------------------------------
// achievements inside the game, shown without logging in, in our own look; sending them to
// retroachievements.org is the player's choice. rc_client keeps doing everything (the conditions on the game's memory,
// the unlocks, the pop-ups, save states): without a login it talks to a server of our own here instead of the site -
// it logs in as the local player, gets the achievements (the official set as the site last sent it to this computer,
// userDir/achievements/ra_set_<hash>.json, if a login ever happened; and always the port's own set, below), and its
// unlocks go to userDir/achievements/local_unlocks.txt. Logged in, the site answers as before; the port's own set is
// added to its answer and its unlocks stay here (they are never sent). The official ones unlocked offline are sent
// later from the ACHIEVEMENTS page ("send to the site"). MGSTT_RA_LOCAL=0: as before (no local server, no own set).
#include "achievements_local.inc"
// (ids: the site's run in the hundreds of thousands; rc_client takes 101000001 and up for its "warning" achievements -
// not counted, never awarded - so the port's own sit at 90000001+)
constexpr uint32_t kLocalBase = 90000000, kLocalGame = 900000;
constexpr const char* kLocalUser = "MGSTT";
constexpr const char* kLocalToken = "mgstt-local";
bool s_local = false;  // rc_client is logged in to the local server

bool localOff() {
    static const bool off = rt::envGet("MGSTT_RA_LOCAL") && atoi(rt::envGet("MGSTT_RA_LOCAL")) == 0;
    return off;
}

std::filesystem::path achDir() {
    const std::string u = mods::userDir();
    std::filesystem::path p = std::filesystem::path(std::u8string(u.begin(), u.end())) / "achievements";
    std::error_code ec;
    std::filesystem::create_directories(p, ec);
    return p;
}

std::string readFile(const std::filesystem::path& p) {
    std::string out;
    FILE* f = os::openFile(p, "rb");
    if (!f) return out;
    char buf[8192];
    for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) out.append(buf, n);
    fclose(f);
    return out;
}

bool writeFile(const std::filesystem::path& p, const std::string& text) {
    auto tmp = p;
    tmp += ".tmp";
    FILE* f = os::openFile(tmp, "wb");
    if (!f) return false;
    const bool written = fwrite(text.data(), 1, text.size(), f) == text.size();
    const bool closed = fclose(f) == 0;
    if (!written || !closed) return false;
#if defined(_WIN32)
    return MoveFileExW(tmp.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    std::error_code ec;
    std::filesystem::rename(tmp, p, ec);
    return !ec;
#endif
}

struct Unlock {
    long long when = 0;
    bool sent = false;
};
std::map<uint32_t, Unlock> s_unlocks;
bool s_unlocksRead = false;
constexpr uint32_t kJourneyAward = kLocalBase + 21;
constexpr char kJourneyHeader[] = "MGSTT_JOURNEY_V1\n";

bool writeUnlocks(bool journey, bool empty = false) {
    std::string text = journey ? kJourneyHeader : "";
    char b[64];
    if (!empty) {
        for (const auto& [id, u] : s_unlocks) {
            if ((id >= kLocalBase) != journey) continue;
            snprintf(b, sizeof b, "%u %lld %d\n", id, u.when, u.sent ? 1 : 0);
            text += b;
        }
    }
    const auto path = achDir() / (journey ? "journey_save.txt" : "local_unlocks.txt");
    if (writeFile(path, text)) return true;
    logf("ra", "could not write %s unlocks", journey ? "Journey" : "official");
    return false;
}

void parseUnlocks(const std::string& text, bool official, bool journey) {
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        unsigned id = 0;
        long long when = 0;
        int sent = 0;
        if (sscanf(text.substr(pos, nl - pos).c_str(), "%u %lld %d", &id, &when, &sent) >= 2 && id &&
            ((id < kLocalBase && official) || (id > kLocalBase && id <= kJourneyAward && journey)))
            s_unlocks[id] = {when, id < kLocalBase && sent != 0};
        pos = nl + 1;
    }
}

bool s_journeyStoreReady = false;
void readUnlocks() {
    if (s_unlocksRead) return;
    s_unlocksRead = true;
    const auto dir = achDir();
    const auto path = dir / "journey_save.txt";
    std::error_code ec;
    const bool exists = std::filesystem::exists(path, ec);
    const std::string own = readFile(path);
    parseUnlocks(readFile(dir / "local_unlocks.txt"), true, !exists && !ec);
    if (exists && own.rfind(kJourneyHeader, 0) == 0) {
        parseUnlocks(own, false, true);
        s_journeyStoreReady = true;
    } else if (!exists && !ec) {
        s_journeyStoreReady = writeUnlocks(true);  // Migrate before ever rewriting the legacy shared file.
    } else {
        logf("ra", "Journey save unreadable; preserving it");
    }
    logf("ra", "local unlocks: %zu kept on this computer", s_unlocks.size());
}

void awardJourneyIfComplete() {
    if (!s_journeyStoreReady || s_unlocks.contains(kJourneyAward)) return;
    for (const LocalAch& a : kLocalAch)
        if (!s_unlocks.contains(kLocalBase + a.n)) return;
    s_unlocks[kJourneyAward] = {(long long)time(nullptr), false};
    if (!writeUnlocks(true)) {
        s_unlocks.erase(kJourneyAward);
        return;
    }
    popup(lang::t("The Last Transmission"), lang::t("Operation complete. The signal lives on. Journey 100%."),
          "mgstt:set", 3);
    logf("ra", "Journey completion saved (20/20)");
}

void unlockHere(uint32_t id, bool sent) {
    readUnlocks();
    const bool journey = id >= kLocalBase;
    if (journey && (id <= kLocalBase || id >= kJourneyAward || !s_journeyStoreReady)) return;
    const auto it = s_unlocks.find(id);
    if (it != s_unlocks.end() && (it->second.sent || !sent)) return;
    const bool added = it == s_unlocks.end();
    if (added) s_unlocks[id] = {(long long)time(nullptr), !journey && sent};
    else it->second.sent = true;
    if ((journey || s_journeyStoreReady) && !writeUnlocks(journey)) {
        if (added) s_unlocks.erase(id);
        else it->second.sent = false;
        return;
    }
    if (journey) awardJourneyIfComplete();
}

std::string param(const std::string& post, const char* key) {
    const std::string k = std::string(key) + "=";
    for (size_t p = 0; p < post.size();) {
        size_t amp = post.find('&', p);
        if (amp == std::string::npos) amp = post.size();
        if (post.compare(p, k.size(), k) == 0) return post.substr(p + k.size(), amp - p - k.size());
        p = amp + 1;
    }
    return {};
}

int langIndex() {
    static const char* kLangs[] = {"en", "fr", "de", "it", "es", "pt-br", "ja", "ko"};
    const std::string l = settings::languageNow();
    for (int i = 0; i < 8; i++)
        if (l == kLangs[i]) return i;
    return 0;
}

std::string jsonEsc(const char* s) {
    std::string o;
    for (; *s; s++) {
        if (*s == '"' || *s == '\\') o += '\\';
        o += *s;
    }
    return o;
}

// a stage record's name (StageSlotA +0x30) is the stage's, and Snake's scenario (+0x20) "r_sna" when he is played: the
// condition as rcheevos reads MEM1 (0xG: 32 bits big-endian, 0xJ: 24, 0xI: 16, 0xH: 8; values in decimal)
std::string memAddr(const LocalAch& a, u32 slot) {
    const u32 name = (slot + 0x30) & 0x01FFFFFFu, scen = (slot + 0x20) & 0x01FFFFFFu;
    const std::string s = a.stage;
    auto be = [&](size_t at, size_t n) {
        u32 v = 0;
        for (size_t i = 0; i < n; i++) v = (v << 8) | (at + i < s.size() ? u8(s[at + i]) : 0);
        return v;
    };
    char b[256];
    // the name's first 4 letters, then its next 3 (or 2 and its end, or its end)
    const char size = s.size() >= 7 ? 'J' : s.size() >= 6 ? 'J' : 'H';
    const size_t rest = size == 'J' ? 3 : 1;
    snprintf(b, sizeof b, "0xG%06x=%u_0x%c%06x=%u", name, be(0, 4), size, name + 4, be(4, rest));
    std::string m = b;
    if (a.scenario) {
        snprintf(b, sizeof b, "_0xG%06x=%u", scen, 0x725F736Eu);  // "r_sn"
        m += b;
    }
    return m;
}

// the port's own set, as the site would send a set ("core" alone, "bonus" next to the official one)
std::string localSetJson(bool bonus) {
    const u32 slot = gameSym("StageSlotA");
    if (!slot) {
        logf("ra", "own set: StageSlotA unknown here, left out");
        return {};
    }
    const int li = langIndex();
    std::string j = "{\"AchievementSetId\":" + std::to_string(kLocalGame) +
                    ",\"GameId\":" + std::to_string(kLocalGame) + ",\"Title\":\"" + jsonEsc(kLocalSetTitle[li]) +
                    "\",\"Type\":\"" + (bonus ? "bonus" : "core") +
                    "\",\"ImageIconUrl\":\"mgstt:set\",\"Achievements\":[";
    bool first = true;
    for (const LocalAch& a : kLocalAch) {
        if (!first) j += ',';
        first = false;
        j += "{\"ID\":" + std::to_string(kLocalBase + a.n) + ",\"Title\":\"" + jsonEsc(a.title[li]) +
             "\",\"Description\":\"" + jsonEsc(a.desc[li]) + "\",\"Flags\":3,\"Points\":" + std::to_string(a.points) +
             ",\"MemAddr\":\"" + memAddr(a, slot) +
             "\",\"Author\":\"MGSTT\",\"BadgeName\":\"00000\",\"BadgeURL\":\"mgstt:badge/" + std::to_string(a.n) +
             "\",\"BadgeLockedURL\":\"mgstt:badge_lock/" + std::to_string(a.n) +
             "\",\"Created\":1796601600,\"Modified\":1796601600,\"Type\":\"\"}";
    }
    return j + "],\"Leaderboards\":[]}";
}

// a site's (or the cached) achievementsets answer with the port's own set added to its "Sets"
std::string withLocalSet(const std::string& body) {
    const std::string own = localSetJson(true);
    const size_t at = body.find("\"Sets\":[");
    if (own.empty() || at == std::string::npos) return body;
    const size_t in = at + 8;
    const bool empty = in < body.size() && body[in] == ']';
    return body.substr(0, in) + own + (empty ? "" : ",") + body.substr(in);
}

// a startsession answer with the unlocks kept here: all of them (local server), or the port's own (the site's answer)
std::string withLocalUnlocks(const std::string& body, bool all) {
    readUnlocks();
    std::string list;
    for (const auto& [id, u] : s_unlocks) {
        if (id == kJourneyAward || (!all && id < kLocalBase)) continue;
        if (!list.empty()) list += ',';
        list += "{\"ID\":" + std::to_string(id) + ",\"When\":" + std::to_string(u.when) + "}";
    }
    if (list.empty()) return body;
    const size_t at = body.find("\"Unlocks\":[");
    if (at != std::string::npos) {
        const size_t in = at + 11;
        const bool empty = in < body.size() && body[in] == ']';
        return body.substr(0, in) + list + (empty ? "" : ",") + body.substr(in);
    }
    const size_t brace = body.find('{');
    if (brace == std::string::npos) return body;
    return body.substr(0, brace + 1) + "\"Unlocks\":[" + list + "]," + body.substr(brace + 1);
}

std::filesystem::path cachePath(const std::string& hash) { return achDir() / ("ra_set_" + hash + ".json"); }

// what the local server answers (on the game's thread)
std::string localAnswer(const std::string& r, const std::string& post) {
    char b[256];
    if (r == "login2") {
        readUnlocks();
        snprintf(b, sizeof b,
                 "{\"Success\":true,\"User\":\"%s\",\"Token\":\"%s\",\"Score\":0,\"SoftcoreScore\":0,\"Messages\":0}",
                 kLocalUser, kLocalToken);
        return b;
    }
    if (r == "achievementsets") {
        const std::string hash = param(post, "m");
        const std::string cached = hash.empty() ? std::string() : readFile(cachePath(hash));
        if (!cached.empty() && cached.find("\"Sets\":[") != std::string::npos) {
            logf("ra", "local server: the official set as the site last sent it, and the port's own");
            return withLocalSet(cached);
        }
        const std::string own = localSetJson(false);
        if (own.empty()) return "{\"Success\":false,\"Error\":\"No achievements here.\",\"Code\":\"not_found\"}";
        logf("ra", "local server: the port's own set (the official one comes once a login loads it)");
        return "{\"Success\":true,\"GameId\":" + std::to_string(kLocalGame) +
               ",\"Title\":\"Metal Gear Solid: The Twin Snakes\",\"ConsoleId\":16,\"ImageIconUrl\":\"mgstt:set\","
               "\"RichPresenceGameId\":" +
               std::to_string(kLocalGame) + ",\"RichPresencePatch\":\"\",\"Sets\":[" + own + "]}";
    }
    if (r == "startsession") {
        snprintf(b, sizeof b, "{\"Success\":true,\"Unlocks\":[],\"HardcoreUnlocks\":[],\"ServerNow\":%lld}",
                 (long long)time(nullptr));
        return withLocalUnlocks(b, true);
    }
    if (r == "awardachievement") {
        const uint32_t id = uint32_t(strtoul(param(post, "a").c_str(), nullptr, 10));
        if (id) unlockHere(id, false);
        snprintf(b, sizeof b,
                 "{\"Success\":true,\"Score\":0,\"SoftcoreScore\":0,\"AchievementID\":%u,\"AchievementsRemaining\":-1}",
                 id);
        return b;
    }
    return "{\"Success\":true}";  // ping, leaderboards...: nothing to keep
}

void reply(rc_client_server_callback_t cb, void* data, bool ok, int status, const std::string& body) {
    rc_api_server_response_t r{};
    r.body = body.data();
    r.body_length = body.size();
    // no answer at all (no network): rc_client retries those
    r.http_status_code = ok ? status : RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
    cb(&r, data);
}

void RC_CCONV serverCall(const rc_api_request_t* req, rc_client_server_callback_t cb, void* data, rc_client_t*) {
    const std::string post = req->post_data ? req->post_data : "";
    const std::string r = localOff() ? std::string() : param(post, "r");
    // the local server; and, logged in to the site, the port's own achievements (never sent there)
    if (!localOff() &&
        (s_local || (r == "awardachievement" && strtoul(param(post, "a").c_str(), nullptr, 10) >= kLocalBase))) {
        std::string body = localAnswer(r, post);
        std::lock_guard lk(s_repliesMutex);
        s_replies.push_back([cb, data, body = std::move(body)] { reply(cb, data, true, 200, body); });
        return;
    }
    Job j;
    j.url = req->url;
    j.post = post;
    j.type = req->content_type ? req->content_type : "";
    const std::string hash = param(post, "m"), award = param(post, "a");
    j.done = [cb, data, r, hash, award](bool ok, int status, std::string body) {
        auto rep = [cb, data, ok, status, r, hash, award, body = std::move(body)]() mutable {
            if (ok && status == 200 && !r.empty() && body.find("\"Success\":true") != std::string::npos) {
                if (r == "achievementsets") {
                    // the official set kept for later, without a login; the port's own next to it
                    if (!hash.empty() && writeFile(cachePath(hash), body))
                        logf("ra", "official set kept on this computer");
                    body = withLocalSet(body);
                } else if (r == "startsession") {
                    body = withLocalUnlocks(body, false);
                } else if (r == "awardachievement") {
                    if (const uint32_t id = uint32_t(strtoul(award.c_str(), nullptr, 10))) unlockHere(id, true);
                }
            }
            reply(cb, data, ok, status, body);
        };
        std::lock_guard lk(s_repliesMutex);
        s_replies.push_back(std::move(rep));
    };
    enqueue(s_api, std::move(j));
}

// --- images (badges) ---------------------------------------------------------------------------
struct Image {
    enum State { Loading, Decoded, Ready, Failed } state = Loading;
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> rgba;
    ImTextureID tex{};
};
std::mutex s_imagesMutex;
std::map<std::string, std::shared_ptr<Image>> s_imageCache;

bool decodePng(const std::string& data, Image& img) {
    png_image p{};
    p.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&p, data.data(), data.size())) return false;
    p.format = PNG_FORMAT_RGBA;
    img.rgba.resize(PNG_IMAGE_SIZE(p));
    if (!png_image_finish_read(&p, nullptr, img.rgba.data(), 0, nullptr)) {
        png_image_free(&p);
        return false;
    }
    img.w = p.width;
    img.h = p.height;
    return img.w && img.h;
}

// --- disc hash: rcheevos' GameCube hash, read through the disc image reader (RVZ too) ------------
struct DiscFile {
    std::unique_ptr<disc::Image> img;
    int64_t pos = 0;
};
void* RC_CCONV discOpen(const char* path) {
    std::string err;
    auto img = disc::open(path, err);
    if (!img) return nullptr;
    return new DiscFile{std::move(img), 0};
}
void RC_CCONV discSeek(void* h, int64_t off, int origin) {
    auto* f = static_cast<DiscFile*>(h);
    const int64_t size = int64_t(f->img->size());
    f->pos = origin == SEEK_SET ? off : origin == SEEK_CUR ? f->pos + off : size + off;
    f->pos = std::clamp<int64_t>(f->pos, 0, size);
}
int64_t RC_CCONV discTell(void* h) { return static_cast<DiscFile*>(h)->pos; }
size_t RC_CCONV discReadFn(void* h, void* buf, size_t n) {
    auto* f = static_cast<DiscFile*>(h);
    const int64_t size = int64_t(f->img->size());
    const size_t len = size_t(std::max<int64_t>(0, std::min<int64_t>(int64_t(n), size - f->pos)));
    if (!len || !f->img->read(uint64_t(f->pos), buf, uint32_t(len))) return 0;
    f->pos += int64_t(len);
    return len;
}
void RC_CCONV discClose(void* h) { delete static_cast<DiscFile*>(h); }
void RC_CCONV hashMessage(const char* msg, const rc_hash_iterator_t*) { logf("ra", "hash: %s", msg); }

void computeHash() {
    rc_hash_iterator_t it;
    rc_hash_initialize_iterator(&it, s_discPath.c_str(), nullptr, 0);
    it.callbacks.verbose_message = hashMessage;
    it.callbacks.error_message = hashMessage;
    it.callbacks.filereader = {discOpen, discSeek, discTell, discReadFn, discClose};
    char hash[33] = {};
    const bool ok = rc_hash_generate(hash, RC_CONSOLE_GAMECUBE, &it) != 0;
    rc_hash_destroy_iterator(&it);
    if (ok) {
        s_hash = hash;
        logf("ra", "disc hash %s", hash);
    } else {
        logf("ra", "could not hash the disc %s", s_discPath.c_str());
    }
    s_hashReady = true;
}

// --- rc_client ---------------------------------------------------------------------------------
uint32_t RC_CCONV readMemory(uint32_t addr, uint8_t* buf, uint32_t n, rc_client_t*) {
    if (addr >= kMem1Size) return 0;
    n = std::min<uint32_t>(n, kMem1Size - addr);
    memcpy(buf, hp(0x80000000u + addr), n);
    return n;
}

// rcheevos' messages. The log is meant to be attached to bug reports as it is, so it names no
// account: rc_client's "Attempting to log in <user> (with password|token)", "<name> logged in
// successfully" and "Logging <name> out" lose the name (1.0.1 still wrote the second, so a player's
// account name could reach a shared log).
void RC_CCONV logMessage(const char* msg, const rc_client_t*) {
    static const char kLogin[] = "Attempting to log in ", kLoggedIn[] = " logged in successfully",
                      kLogout[] = "Logging ";
    const size_t len = strlen(msg);
    if (!strncmp(msg, kLogin, sizeof kLogin - 1)) {
        const char* with = strstr(msg, " (with ");
        logf("ra", "Attempting to log in%s", with ? with : "");
    } else if (len >= sizeof kLoggedIn - 1 && !strcmp(msg + len - (sizeof kLoggedIn - 1), kLoggedIn)) {
        logf("ra", "logged in successfully");
    } else if (!strncmp(msg, kLogout, sizeof kLogout - 1) && len > 4 && !strcmp(msg + len - 4, " out")) {
        logf("ra", "Logging out");
    } else {
        logf("ra", "%s", msg);
    }
}

std::string badgeUrl(const rc_client_achievement_t* a) {
    if (a->badge_url) return a->badge_url;
    char b[256];
    return rc_client_achievement_get_image_url(a, RC_CLIENT_ACHIEVEMENT_STATE_UNLOCKED, b, sizeof b) == RC_OK ? b : "";
}

void RC_CCONV onEvent(const rc_client_event_t* e, rc_client_t* client) {
    switch (e->type) {
    case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED: {
        const rc_client_achievement_t* a = e->achievement;
        logf("ra", "achievement unlocked: %s (%u points)", a->title, a->points);
        char t[64];
        snprintf(t, sizeof t, "%s", lang::t("ACHIEVEMENT UNLOCKED"));
        popup(t, std::string(a->title) + "\n" + a->description, badgeUrl(a), 1, a->points);
        break;
    }
    case RC_CLIENT_EVENT_LEADERBOARD_STARTED: popup("LEADERBOARD ATTEMPT STARTED", e->leaderboard->title, {}, 2); break;
    case RC_CLIENT_EVENT_LEADERBOARD_FAILED: popup("LEADERBOARD ATTEMPT FAILED", e->leaderboard->title, {}, 2); break;
    case RC_CLIENT_EVENT_LEADERBOARD_SUBMITTED:
        popup("LEADERBOARD SUBMITTED", std::string(e->leaderboard->title) + ": " + e->leaderboard->tracker_value, {},
              2);
        break;
    case RC_CLIENT_EVENT_GAME_COMPLETED: {
        const rc_client_game_t* g = rc_client_get_game_info(client);
        popup(lang::t("SET COMPLETE"), std::string(lang::t("Every achievement unlocked:")) + " " + (g ? g->title : ""),
              {}, 3);
        break;
    }
    case RC_CLIENT_EVENT_SERVER_ERROR:
        logf("ra", "server error (%s): %s", e->server_error->api, e->server_error->error_message);
        break;
    case RC_CLIENT_EVENT_DISCONNECTED:
        popup("RETROACHIEVEMENTS", lang::t("No connection to the server: unlocks are kept and sent later."));
        break;
    case RC_CLIENT_EVENT_RECONNECTED:
        popup("RETROACHIEVEMENTS", lang::t("Connected again: every unlock has been sent."));
        break;
    default: break;
    }
}

void startGame();

void RC_CCONV onGameLoaded(int result, const char* error, rc_client_t* client, void*) {
    s_busy = false;
    if (result != RC_OK) {
        s_message = result == RC_NO_GAME_LOADED
                        ? "RetroAchievements does not know this disc (hash " + s_hash + ")."
                        : std::string("Could not load the achievements: ") + (error ? error : "?");
        logf("ra", "%s", s_message.c_str());
        return;
    }
    const rc_client_game_t* g = rc_client_get_game_info(client);
    rc_client_user_game_summary_t sum{};
    rc_client_get_user_game_summary(client, &sum);
    char b[160];
    snprintf(b, sizeof b, lang::t("%u of %u achievements unlocked, %u of %u points."), sum.num_unlocked_achievements,
             sum.num_core_achievements, sum.points_unlocked, sum.points_core);
    s_message.clear();
    logf("ra", "game %u \"%s\": %s", g ? g->id : 0, g ? g->title : "?", b);
    char icon[256] = {};
    if (g) rc_client_game_get_image_url(g, icon, sizeof icon);
    popup(s_local ? lang::t("ACHIEVEMENTS") : (g ? g->title : "RetroAchievements"), b, s_local ? "mgstt:set" : icon, 0);
    readUnlocks();
    awardJourneyIfComplete();
}

void startGame() {
    if (s_gameStarted || !s_hashReady || !rc_client_get_user_info(s_client)) return;
    s_gameStarted = true;
    if (s_hash.empty()) {
        s_message = "The disc could not be read for RetroAchievements.";
        return;
    }
    s_busy = true;
    rc_client_set_encore_mode_enabled(s_client, settings::get().raEncore);
    rc_client_begin_load_game(s_client, s_hash.c_str(), onGameLoaded, nullptr);
}

void RC_CCONV onLogin(int result, const char* error, rc_client_t* client, void*) {
    s_busy = false;
    const rc_client_user_t* u = rc_client_get_user_info(client);
    if (result != RC_OK || !u) {
        s_message = std::string("Login failed: ") + (error ? error : "?");  // (rc_client logs it)
        webLoginResult(false, s_message);
        if (result == RC_INVALID_CREDENTIALS || result == RC_EXPIRED_TOKEN) {
            settings::get().raToken.clear();  // a token that no longer works: log in again
            settings::save();
        }
        s_loginStarted = false;
        return;
    }
    if (s_local) {  // the local server: nothing saved, no account to name
        s_message.clear();
        logf("ra", "local player in");
        startGame();
        return;
    }
    settings::Settings& s = settings::get();
    if (s.raUser != u->username || s.raToken != u->token) {
        s.raUser = u->username;
        s.raToken = u->token;
        settings::save();
    }
    s_message.clear();
    logf("ra", "logged in (%u softcore points)", u->score_softcore);  // (no account name in the log)
    char b[96];
    snprintf(b, sizeof b, "Logged in as %s (%u points).", u->display_name, u->score_softcore);
    popup("RETROACHIEVEMENTS", b);
    webLoginResult(true,
                   std::string("Signed in as ") + u->display_name + ". You can close this tab and go back to MGSTT.");
    startGame();
}

void ensureClient() {
    if (s_client) return;
    s_client = rc_client_create(readMemory, serverCall);
    rc_client_enable_logging(s_client, RC_CLIENT_LOG_LEVEL_INFO, logMessage);
    rc_client_set_event_handler(s_client, onEvent);
    rc_client_set_hardcore_enabled(s_client, 0);  // softcore only
    rc_client_set_unofficial_enabled(s_client, 0);
    char clause[64] = {};
    rc_client_get_user_agent_clause(s_client, clause, sizeof clause);
    s_userAgent = std::string("MGSTT/1.0 (Windows) ") + clause;
}

void startHash() {
    if (s_hashThread.joinable() || s_hashReady || s_discPath.empty()) return;
    s_hashThread = std::thread(computeHash);
}

void startLogin() {
    const settings::Settings& s = settings::get();
    if (s_loginStarted) return;
    if (s.raUser.empty() || s.raToken.empty()) {
        // no account on this computer: the local server (achievements shown and kept here)
        if (localOff()) return;
        s_loginStarted = true;
        s_local = true;
        s_busy = true;
        logf("ra", "no login: the local server (achievements kept on this computer)");
        rc_client_begin_login_with_token(s_client, kLocalUser, kLocalToken, onLogin, nullptr);
        return;
    }
    s_loginStarted = true;
    s_local = false;
    s_busy = true;
    rc_client_begin_login_with_token(s_client, s.raUser.c_str(), s.raToken.c_str(), onLogin, nullptr);
}

// a login to the site asked for while the local player is in: out of the local server first
void leaveLocal() {
    if (!s_local || !s_client) return;
    if (rc_client_is_game_loaded(s_client)) rc_client_unload_game(s_client);
    rc_client_logout(s_client);
    s_local = false;
    s_loginStarted = s_gameStarted = false;
}

std::string iniValue(const std::string& text, const std::string& key) {
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        std::string line = text.substr(pos, nl - pos);
        pos = nl + 1;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        auto trim = [](std::string v) {
            while (!v.empty() && (v.back() == ' ' || v.back() == '\r' || v.back() == '\t')) v.pop_back();
            size_t i = 0;
            while (i < v.size() && (v[i] == ' ' || v[i] == '\t')) i++;
            return v.substr(i);
        };
        if (trim(line.substr(0, eq)) == key) return trim(line.substr(eq + 1));
    }
    return {};
}

// Dolphin's login: <config folder>/RetroAchievements.ini, [Achievements] Username / ApiToken
bool dolphinLogin(std::string& user, std::string& token) {
    for (const std::string& dir : mods::dolphinConfigDirs()) {
        const std::filesystem::path p =
            std::filesystem::path(std::u8string(dir.begin(), dir.end())) / "RetroAchievements.ini";
        FILE* f = nullptr;
        f = os::openFile(p, "rb");
        if (!f) continue;
        std::string text;
        char buf[4096];
        for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, n);
        fclose(f);
        user = iniValue(text, "Username");
        token = iniValue(text, "ApiToken");
        if (!user.empty() && !token.empty()) return true;
    }
    return false;
}

}  // namespace

// ---------------------------------------------------------------------------------------------
void init(const std::string& discPath) {
    s_discPath = discPath;
    ensureClient();
    // achievements on once for every profile (shown in the game without logging in); the player may
    // switch them off again on the page - this happens only the first time
    if (!localOff()) {
        // the mark that this happened
        const std::filesystem::path mark = achDir() / "switched-on-once.txt";
        std::error_code ec;
        if (!std::filesystem::exists(mark, ec) && !std::filesystem::exists(achDir() / "on_c69.txt", ec)) {
            if (!settings::get().achievements) {
                settings::get().achievements = true;
                settings::save();
                logf("ra", "achievements switched on (first run of the local achievements)");
            }
            writeFile(mark, "achievements switched on once\n");
        }
    }
    if (!settings::get().achievements) return;
    startHash();
    startLogin();
}

// the disc the launcher ended up with (init had none, or another): hashed now
void setDisc(const std::string& discPath) {
    if (discPath == s_discPath || s_hashThread.joinable() || s_hashReady) return;
    s_discPath = discPath;
    if (settings::get().achievements) startHash();
}

// The set's rich presence (built from game memory, like its achievements) in the log when it
// changes, at most once every 10 s: whether the memory the set reads holds what it expects (a
// location that matches the game's) - when achievements do not unlock, the first thing to know.
void logRichPresence() {
    static u32 last = 0;
    static std::string shown;
    static int lines = 0;
    const u32 now = viRetraceCount();
    if (lines >= 300 || (last && now - last < 600)) return;
    char buf[256];
    if (rc_client_get_rich_presence_message(s_client, buf, sizeof buf) == 0 || shown == buf) return;
    shown = buf;
    last = now;
    lines++;
    logf("ra", "rich presence: %s", buf);
}

void frame() {
    vraw::frame();
    if (!s_client) return;
    std::vector<std::function<void()>> replies;
    {
        std::lock_guard lk(s_repliesMutex);
        replies.swap(s_replies);
    }
    for (auto& r : replies) r();
    webLoginPoll();
    if (!settings::get().achievements) return;
    startLogin();  // (the local server when there is no account, or after a logout)
    startGame();  // once both the login and the hash are there
    // (the DEMO THEATER goes through the story's own stages: until 24/12 Gray Fox's area and the credits, watched there,
    // unlocked theirs)
    if (rc_client_is_game_loaded(s_client) && !demoTheaterOn()) {
        rc_client_do_frame(s_client);
        logRichPresence();
    } else {
        rc_client_idle(s_client);
    }
}

// The launcher (gfx/menu.cpp), before the game runs: the server's replies (a login from the
// ACHIEVEMENTS page) and rc_client's idle work, but no frame - nothing to evaluate yet.
void idle() {
    vraw::frame();
    if (!s_client) return;
    std::vector<std::function<void()>> replies;
    {
        std::lock_guard lk(s_repliesMutex);
        replies.swap(s_replies);
    }
    for (auto& r : replies) r();
    webLoginPoll();
    if (!settings::get().achievements) return;
    startLogin();
    startGame();
    rc_client_idle(s_client);
}

Status status() {
    Status st;
    st.enabled = settings::get().achievements;
    st.busy = s_busy || (st.enabled && !s_hashReady && s_loginStarted);
    st.message = s_message;
    if (!s_client) return st;
    if (const rc_client_user_t* u = rc_client_get_user_info(s_client)) {
        st.local = s_local;
        st.loggedIn = !s_local;
        st.user = s_local ? std::string() : u->display_name;
        st.score = u->score_softcore;
    }
    readUnlocks();
    for (const auto& [id, u] : s_unlocks)
        if (id < kLocalBase && !u.sent) st.unsent++;
    if (rc_client_is_game_loaded(s_client)) {
        st.gameLoaded = true;
        if (const rc_client_game_t* g = rc_client_get_game_info(s_client)) st.game = g->title;
        rc_client_user_game_summary_t sum{};
        rc_client_get_user_game_summary(s_client, &sum);
        st.unlocked = sum.num_unlocked_achievements;
        st.total = sum.num_core_achievements;
        st.points = sum.points_unlocked;
        st.pointsTotal = sum.points_core;
    }
    return st;
}

void setEnabled(bool on) {
    ensureClient();
    if (on) {
        startHash();
        startLogin();
        return;
    }
    if (rc_client_is_game_loaded(s_client)) rc_client_unload_game(s_client);
    s_gameStarted = false;
    s_message.clear();
}

void login(const std::string& user, const std::string& password) {
    ensureClient();
    leaveLocal();
    startHash();
    s_loginStarted = true;
    s_busy = true;
    s_message.clear();
    rc_client_begin_login_with_password(s_client, user.c_str(), password.c_str(), onLogin, nullptr);
}

void logout() {
    if (!s_client || s_local) return;
    if (rc_client_is_game_loaded(s_client)) rc_client_unload_game(s_client);
    rc_client_logout(s_client);
    s_loginStarted = s_gameStarted = false;
    settings::Settings& s = settings::get();
    s.raToken.clear();
    settings::save();
    s_message = "Logged out.";
    logf("ra", "logged out");
}

bool sendToSite(std::string& message) {
    const settings::Settings& s = settings::get();
    if (!s_client || s_local || s.raUser.empty() || s.raToken.empty()) {
        message = lang::t("Log in first: the unlocks go to that account.");
        return false;
    }
    readUnlocks();
    int n = 0;
    const long long nowT = (long long)time(nullptr);
    for (const auto& [id, u] : s_unlocks) {
        if (id >= kLocalBase || u.sent) continue;
        rc_api_award_achievement_request_t p{};
        p.username = s.raUser.c_str();
        p.api_token = s.raToken.c_str();
        p.achievement_id = id;
        p.hardcore = 0;
        p.game_hash = s_hash.c_str();
        p.seconds_since_unlock = uint32_t(std::clamp<long long>(nowT - u.when, 0, 0x7FFFFFFF));
        rc_api_request_t req{};
        if (rc_api_init_award_achievement_request(&req, &p) != RC_OK) continue;
        Job j;
        j.url = req.url;
        j.post = req.post_data ? req.post_data : "";
        j.type = req.content_type ? req.content_type : "";
        rc_api_destroy_request(&req);
        const uint32_t aid = id;
        j.done = [aid](bool ok, int status, std::string body) {
            // sent: the site took it, or already had it
            const bool took =
                ok && status == 200 &&
                (body.find("\"Success\":true") != std::string::npos || body.find("already") != std::string::npos);
            std::lock_guard lk(s_repliesMutex);
            s_replies.push_back([aid, took] {
                logf("ra", "send to the site: achievement %u %s", aid,
                     took ? "sent" : "not taken (kept to send again)");
                if (took) unlockHere(aid, true);
            });
        };
        enqueue(s_api, std::move(j));
        n++;
    }
    char b[160];
    snprintf(b, sizeof b, lang::t("%d achievements sent to the site."), n);
    message = n ? b : lang::t("Nothing to send: every unlock is on the site already.");
    return n > 0;
}

bool dolphinLoginAvailable() {
    std::string u, t;
    return dolphinLogin(u, t);
}

bool importDolphinLogin(std::string& message) {
    std::string user, token;
    if (!dolphinLogin(user, token)) {
        message = "Dolphin has no RetroAchievements login on this computer.";
        return false;
    }
    ensureClient();
    leaveLocal();
    if (rc_client_get_user_info(s_client)) {
        if (rc_client_is_game_loaded(s_client)) rc_client_unload_game(s_client);
        rc_client_logout(s_client);
    }
    settings::Settings& s = settings::get();
    s.raUser = user;
    s.raToken = token;
    s.achievements = true;
    settings::save();
    s_loginStarted = s_gameStarted = false;
    startHash();
    startLogin();
    message = "Logging in as " + user + " with Dolphin's login...";
    return true;
}

bool resetJourney(std::string& message) {
    readUnlocks();
    if (s_busy || (s_client && !rc_client_is_game_loaded(s_client) && settings::get().achievements)) {
        message = lang::t("Wait for achievements to load.");
        return false;
    }
    if (!s_journeyStoreReady || !writeUnlocks(true, true)) {
        message = lang::t("Could not reset the local achievement save.");
        return false;
    }
    s_unlocks.erase(s_unlocks.lower_bound(kLocalBase), s_unlocks.end());
    std::erase_if(s_popups, [](const Popup& p) { return p.badgeUrl.rfind("mgstt:", 0) == 0; });
    if (s_client && rc_client_is_game_loaded(s_client)) rc_client_unload_game(s_client);
    s_gameStarted = false;
    logf("ra", "Journey progress reset; official unlocks preserved");
    message = lang::t("Local achievement progress cleared.");
    return true;
}

bool isSecretAchievement(const rc_client_achievement_t& a) {
    if (a.id >= kLocalBase) return a.id == kLocalBase + 12 || a.id == kLocalBase + 14 || a.id == kLocalBase + 17;
    // Story and clear-difficulty milestones stay visible. Optional challenges hide their clue and art.
    if (a.type == RC_CLIENT_ACHIEVEMENT_TYPE_PROGRESSION || a.type == RC_CLIENT_ACHIEVEMENT_TYPE_WIN) return false;
    return a.id < 400435 || a.id > 400439;
}

std::vector<Achievement> achievements() {
    std::vector<Achievement> out;
    if (!s_client || !rc_client_is_game_loaded(s_client)) return out;
    rc_client_achievement_list_t* list = rc_client_create_achievement_list(
        s_client, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
    if (!list) return out;
    for (uint32_t b = 0; b < list->num_buckets; b++) {
        const rc_client_achievement_bucket_t& bucket = list->buckets[b];
        for (uint32_t i = 0; i < bucket.num_achievements; i++) {
            const rc_client_achievement_t* a = bucket.achievements[i];
            Achievement x;
            x.id = a->id;
            x.title = a->title;
            x.description = a->description;
            x.points = a->points;
            x.unlocked = a->unlocked != RC_CLIENT_ACHIEVEMENT_UNLOCKED_NONE;
            x.hidden = !x.unlocked && isSecretAchievement(*a);
            if (x.hidden) {
                x.title = "???";
                x.description = lang::t("Secret achievement. Reveal it by unlocking it.");
                x.badgeUrl = "mgstt:badge_lock/secret";
            } else {
                x.progress = a->measured_progress;
                if (x.unlocked || !a->badge_locked_url) x.badgeUrl = badgeUrl(a);
                else x.badgeUrl = a->badge_locked_url;
            }
            out.push_back(std::move(x));
        }
    }
    rc_client_destroy_achievement_list(list);
    if (!localOff()) {
        readUnlocks();
        const bool earned = s_unlocks.contains(kJourneyAward);
        Achievement award;
        award.id = kJourneyAward;
        award.title = earned ? lang::t("The Last Transmission") : "???";
        award.description = earned ? lang::t("Operation complete. The signal lives on. Journey 100%.")
                                   : lang::t("Secret achievement. Reveal it by unlocking it.");
        award.badgeUrl = earned ? "mgstt:set" : "mgstt:badge_lock/secret";
        award.unlocked = earned;
        award.hidden = !earned;
        out.push_back(std::move(award));
    }
    return out;
}

std::vector<Popup>& popups() { return s_popups; }
void toast(const std::string& title, const std::string& text, const std::string& badge, int kind, uint32_t points) {
    popup(title, text, badge, kind, points);
}

// a badge not had yet: in grey, darker
static void grey(std::vector<uint8_t>& rgba) {
    for (size_t i = 0; i + 3 < rgba.size(); i += 4) {
        uint8_t* p = &rgba[i];
        const int g = (p[0] * 30 + p[1] * 59 + p[2] * 11) / 100;
        p[0] = p[1] = p[2] = uint8_t(g * 55 / 100);
    }
}

// the port's own badge (mgstt:badge / mgstt:set): drawn here - a dark glass square, a red rim and a red
// diamond with an exclamation mark, the alert's sign (no file, no download)
std::vector<uint8_t> ownBadge(uint32_t n) {
    std::vector<uint8_t> px(size_t(n) * n * 4);
    const float c = (n - 1) * 0.5f;
    for (uint32_t y = 0; y < n; y++)
        for (uint32_t x = 0; x < n; x++) {
            uint8_t* p = &px[(size_t(y) * n + x) * 4];
            const float dx = std::fabs(x - c), dy = std::fabs(y - c);
            const float edge = std::max(dx, dy);
            float r = 14, g = 18, b = 22;  // the glass
            r += 26.f * (1.f - y / float(n)), g += 30.f * (1.f - y / float(n)), b += 34.f * (1.f - y / float(n));
            if (edge > c - n * 0.06f) r = 200, g = 36, b = 36;  // its rim
            const float d = dx + dy;
            if (d < n * 0.34f && d > n * 0.27f) r = 225, g = 48, b = 48;  // the diamond
            // the "!": a bar and a dot
            if (dx < n * 0.035f && y > c - n * 0.17f && y < c + n * 0.05f) r = 240, g = 230, b = 230;
            if (dx < n * 0.04f && std::fabs(y - (c + n * 0.13f)) < n * 0.035f) r = 240, g = 230, b = 230;
            p[0] = uint8_t(r), p[1] = uint8_t(g), p[2] = uint8_t(b), p[3] = 255;
        }
    return px;
}

void* image(const std::string& url) {
    if (url.empty()) return nullptr;
    std::shared_ptr<Image> img;
    {
        std::lock_guard lk(s_imagesMutex);
        auto& slot = s_imageCache[url];
        if (!slot && url.rfind(vraw::kPictures, 0) == 0) {  // the VR Missions'
            Image own;
            std::string png;
            const int there = vraw::image(url, own.w, own.h, own.rgba, png);
            if (!there) {
                s_imageCache.erase(url);
                return nullptr;
            }
            own.state = there > 0 && (png.empty() || decodePng(png, own)) ? Image::Decoded : Image::Failed;
            if (there == 2) grey(own.rgba);
            slot = std::make_shared<Image>(std::move(own));
        }
        if (!slot && url.rfind("mgstt:", 0) == 0) {
            slot = std::make_shared<Image>();
            // mgstt:badge/<n>: bin\achievements\badges\
            // <n>.png when there is one, else the drawn badge; mgstt:badge_lock/<n>: the same in grey, darker (not unlocked yet)
            const bool lock = url.rfind("mgstt:badge_lock", 0) == 0;
            const size_t slash = url.find('/');
            Image file;
            bool have = false;
            if (slash != std::string::npos) {
                const char* base = SDL_GetBasePath();
                const std::string path =
                    std::string(base ? base : "") + "achievements/badges/" + url.substr(slash + 1) + ".png";
                std::string data = readFile(std::filesystem::path(std::u8string(path.begin(), path.end())));
                have = !data.empty() && decodePng(data, file) && file.w > 0 && file.h > 0;
            }
            if (have) {
                slot->w = file.w, slot->h = file.h, slot->rgba = std::move(file.rgba);
            } else {
                slot->w = slot->h = 64;
                slot->rgba = ownBadge(64);
            }
            if (lock) grey(slot->rgba);
            slot->state = Image::Decoded;
        }
        if (!slot) {
            slot = std::make_shared<Image>();
            std::weak_ptr<Image> weak = slot;
            Job j;
            j.url = url;
            j.done = [weak](bool ok, int status, std::string body) {
                auto im = weak.lock();
                if (!im) return;
                Image decoded;
                const bool good = ok && status == 200 && decodePng(body, decoded);
                std::lock_guard lk2(s_imagesMutex);
                if (good) {
                    im->w = decoded.w, im->h = decoded.h, im->rgba = std::move(decoded.rgba);
                    im->state = Image::Decoded;
                } else {
                    im->state = Image::Failed;
                }
            };
            enqueue(s_images, std::move(j));
        }
        img = slot;
        if (img->state == Image::Decoded) {
            img->tex = aurora_imgui_add_texture(img->w, img->h, img->rgba.data());
            img->rgba.clear();
            img->rgba.shrink_to_fit();
            img->state = Image::Ready;
        }
    }
    return img->state == Image::Ready ? reinterpret_cast<void*>(img->tex) : nullptr;
}

// --- save states --------------------------------------------------------------------------------
namespace {
std::vector<u8> s_loadedProgress;
bool s_haveLoadedProgress = false;
}  // namespace

void saveState(state::Writer& w) {
    w.section("RA  ");
    std::vector<u8> blob;
    if (s_client && rc_client_is_game_loaded(s_client)) {
        blob.resize(rc_client_progress_size(s_client));
        if (rc_client_serialize_progress_sized(s_client, blob.data(), blob.size()) != RC_OK) blob.clear();
    }
    w.vec(blob);
}

void loadState(state::Reader& r) {
    r.section("RA  ");
    r.vec(s_loadedProgress);
    s_haveLoadedProgress = true;
}

void afterLoad() {
    if (!s_haveLoadedProgress) return;
    s_haveLoadedProgress = false;
    if (s_client && rc_client_is_game_loaded(s_client)) {
        // a state of another session or without progress: every achievement starts over
        if (s_loadedProgress.empty()) rc_client_deserialize_progress_sized(s_client, nullptr, 0);
        else rc_client_deserialize_progress_sized(s_client, s_loadedProgress.data(), s_loadedProgress.size());
    }
    s_loadedProgress.clear();
    s_loadedProgress.shrink_to_fit();
}

}  // namespace rt::ra
