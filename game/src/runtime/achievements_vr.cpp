// The VR Missions' achievements: the file in the profile, what is told on the screen, the list for the menu, the pictures,
// and RetroAchievements' own list of them where the player keeps a copy of it (see achievements_vr.h).
//
// The file: Profile/achievements/vr_missions.txt, what has been won and what has been had for it (vr/vr_awards.h, Ledger).
// No save state has any of it, so none takes anything back or gives it twice. A toast comes up only once the file is
// written: a thing told once is never told again.
#include "achievements_vr.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>

#include <SDL3/SDL_filesystem.h>

#include "content/json.h"
#include "gfx/lang.h"
#include "mods.h"
#include "os.h"
#include "runtime.h"
#include "settings.h"
#include "vr/vr_awards_set.h"
#include "vr/vr_core.h"

namespace rt::vraw {
namespace {

namespace fs = std::filesystem;

Ledger s_book;
Attempt s_attempt;
bool s_read = false, s_changed = false, s_toldHelped = false;
double s_again = 0;  // the file could not be written: when to try once more
unsigned s_version = 1;  // the list has to be made anew
std::vector<ra::Popup> s_news;

std::vector<Key> s_missions;
std::vector<Rule> s_rules;  // kOwn's

struct Reference {  // one of RetroAchievements'
    uint32_t id = 0, points = 0;
    std::string title, text, badge;
    Rule rule;
};
std::vector<Reference> s_references;

double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
int language() {
    const std::string l = settings::languageNow();
    for (int i = 0; i < 8; i++)
        if (l == settings::kLanguages[i]) return i;
    return 0;
}
std::string say(Say what) { return kSays[what].t[language()]; }

fs::path folder() {
    const std::string u = mods::userDir();
    return fs::path(std::u8string(u.begin(), u.end())) / "achievements";
}
fs::path file(const char* name = "vr_missions.txt") { return folder() / name; }

bool contents(const fs::path& p, std::string& to, size_t most = 8u << 20) {
    to.clear();
    FILE* f = os::openFile(p, "rb");
    if (!f) return false;
    char b[8192];
    for (size_t n; to.size() <= most && (n = fread(b, 1, sizeof b, f)) > 0;) to.append(b, n);
    fclose(f);
    return to.size() <= most;
}
bool write() {
    std::error_code ec;
    fs::create_directories(folder(), ec);
    const fs::path to = file(), tmp = file("vr_missions.tmp");
    FILE* f = os::openFile(tmp, "wb");
    if (!f) return false;
    const std::string s = s_book.text();
    const bool written = fwrite(s.data(), 1, s.size(), f) == s.size() && fflush(f) == 0 && os::syncFile(f);
    if (fclose(f) != 0 || !written) return false;
    fs::rename(tmp, to, ec);
    return !ec;
}

// a test run plays by itself: what it wins is nobody's, but where a test asks for it
bool byItself() {
    static const bool on =
        (envGet("MGSTT_BACKGROUND") || envGet("MGSTT_HEADLESS") || envGet("MGSTT_INPUT") || vr::lab()) &&
        !envFlag("MGSTT_VR_ACH_TEST");
    return on;
}

const std::vector<Key>& missions() {
    const vr::Data* d = vr::loaded() ? vr::data() : nullptr;
    if (s_missions.size() == (d ? d->missions.size() : 0)) return s_missions;
    s_missions.clear();
    if (d)
        for (const vr::Mission& q : d->missions)
            s_missions.push_back({q.stage, q.variant, q.level, q.slot, q.weapon, q.limit, q.group});
    s_version++;
    return s_missions;
}

// RetroAchievements' list: private-cache/catalog.json and badges/<name>.png, <name>_lock.png, as fetch_vr_badges.py leaves
// them, in the achievements' folder of the profile (MGSTT_VR_RA_CACHE=<folder>: there instead). It never comes with the
// port. Its titles, texts, points and pictures are used, and nothing else: how each is won is in map.txt next to it or
// in the program's achievements/vr-ra-map.txt, by the port's own rules, and what has no rule there cannot be had here.
fs::path cache() {
    if (const char* e = envGet("MGSTT_VR_RA_CACHE"); e && *e) return fs::path(std::u8string(e, e + strlen(e)));
    return folder() / "private-cache";
}
void readReferences() {
    s_references.clear();
    std::string s;
    if (!contents(cache() / "catalog.json", s)) return;
    content::Json j;
    if (!content::Json::parse(s, j) || j["game_id"].size() != 11322) {
        logf("vr", "achievements: the private copy of RetroAchievements' list is not one of the VR Missions'");
        return;
    }
    std::map<uint32_t, Rule> rules;
    std::vector<std::string> wrong;
    const char* base = SDL_GetBasePath();
    const std::string shipped = std::string(base ? base : "") + "achievements/vr-ra-map.txt";
    if (contents(cache() / "map.txt", s) || contents(fs::path(std::u8string(shipped.begin(), shipped.end())), s))
        rules = readMap(s, wrong);
    for (const std::string& w : wrong) logf("vr", "achievements: the reference's rules, %s", w.c_str());
    size_t can = 0;
    for (const content::Json& a : j["achievements"].list) {
        Reference r;
        r.id = uint32_t(a["ID"].size()), r.points = uint32_t(a["Points"].size());
        r.title = plain(a["Title"].text), r.text = plain(a["Description"].text), r.badge = a["BadgeName"].text;
        if (!r.id || r.id >= kFirst || r.title.empty() || s_references.size() >= 2000) continue;
        if (r.badge.empty() || r.badge.size() > 32 || r.badge.find_first_not_of("0123456789") != std::string::npos)
            r.badge.clear();
        if (const auto it = rules.find(r.id); it != rules.end()) r.rule = it->second;
        can += r.rule.can();
        s_references.push_back(std::move(r));
    }
    logf("vr", "achievements: RetroAchievements' list, %zu of them, %zu with a rule here", s_references.size(), can);
}

// what the ledger has earned by now and he did not have yet
void judge() {
    const std::vector<Key>& m = missions();
    if (m.empty()) return;
    const auto now = (long long)time(nullptr);
    const std::string title = lang::t("ACHIEVEMENT UNLOCKED");
    const auto tell = [&](uint32_t id, const std::string& name, const std::string& text, const std::string& badge,
                          uint32_t points) {
        s_book.got[id] = now;
        s_changed = true, s_version++;
        ra::Popup p;
        p.title = title, p.text = name + "\n" + text, p.badgeUrl = badge, p.unlock = true, p.points = points,
        p.kind = 1;
        s_news.push_back(std::move(p));
    };
    size_t left = 0;
    for (size_t i = 0; i < std::size(kOwn); i++) {
        const Own& o = kOwn[i];
        const uint32_t id = kFirst + o.n;
        if (s_book.got.count(id)) continue;
        if (!look(s_rules[i], s_book, m).had) {
            left++;
            continue;
        }
        logf("vr", "achievement %u had: %s (%u points)", id, words(o, o.title, 0).c_str(), unsigned(o.points));
        tell(id, words(o, o.title, language()), words(o, o.text, language()),
             std::string(kPictures) + "own/" + std::to_string(o.n), o.points);
    }
    for (const Reference& r : s_references) {
        if (!r.rule.can() || s_book.got.count(r.id) || !look(r.rule, s_book, m).had) continue;
        logf("vr", "achievement %u of RetroAchievements' list had here (%u points)", r.id, r.points);
        tell(r.id, r.title, r.text, std::string(kPictures) + "ra/" + r.badge, r.points);
    }
    if (!left && !s_book.got.count(kEvery)) {
        s_book.got[kEvery] = now, s_changed = true;
        ra::Popup p;
        p.title = lang::t("SET COMPLETE"), p.text = say(sComplete), p.badgeUrl = std::string(kPictures) + "own/8",
        p.kind = 3;
        s_news.push_back(std::move(p));
        logf("vr", "achievements: all of the VR Missions'");
    }
}

void read() {
    if (s_read) return;
    s_read = true;
    std::string s, wrong;
    for (const Own& o : kOwn) {
        s_rules.emplace_back();
        if (!readRule(o.rule, s_rules.back(), wrong)) logf("vr", "achievements: number %u: %s", o.n, wrong.c_str());
    }
    if (contents(file(), s) && !s.empty() &&
        !s_book.read(s)) {  // not ours, or a later version's: put by, and a new one begun
        std::error_code ec;
        fs::copy_file(file(), file("vr_missions.unread.txt"), fs::copy_options::skip_existing, ec);
        logf("vr", "achievements: the file cannot be read; it is kept as vr_missions.unread.txt");
    }
    readReferences();
    logf("vr", "achievements: %zu missions won, %zu achievements had", s_book.won.size(), s_book.got.size());
}

// A list that has come later finds what was won before it: all of that is told at once
void catchUp() {
    static size_t seen = 0;
    if (seen == missions().size()) return;
    seen = s_missions.size();
    const size_t before = s_news.size();
    judge();
    const size_t n = s_news.size() - before;
    if (!n) return;
    s_news.resize(before);
    ra::Popup p;
    p.title = say(sMissions), p.text = filled(say(sMany), "{n}", std::to_string(n)),
    p.badgeUrl = std::string(kPictures) + "own/1", p.kind = 0;
    s_news.push_back(std::move(p));
}

}  // namespace

// --- the missions ---------------------------------------------------------------------------------
void missionStarts(bool wholeRun) {
    s_attempt.begins(wholeRun);
    if (!settings::get().achievements) return;
    read(), catchUp();
}

void stateLoaded(bool playing, bool briefing, bool wholeRun) {
    s_attempt.loaded(briefing, wholeRun);
    if (!playing || s_toldHelped || !settings::get().achievements || byItself()) return;
    s_toldHelped = true;  // (once is enough)
    ra::toast(say(sMissions), say(sHelped), std::string(kPictures) + "own_lock/1", 0);
}

void missionWon(const Victory& v) {
    if (!settings::get().achievements) return;
    read();
    const bool clean = s_attempt.clean, whole = s_attempt.wholeRun;
    s_attempt.clean = false;  // (nothing more of this one until it begins again)
    if (byItself()) return logf("vr", "achievements: a test run's victory is not counted");
    if (!clean) return logf("vr", "achievements: a victory with a save state loaded on the way is not counted");
    s_book.add(v.place, v.time, v.hits);
    if (v.runPlace >= 0 && whole) s_book.add(v.runPlace, v.runTime, 0);
    logf("vr", "achievements: victory counted, record %d%s", v.place,
         v.runPlace < 0 ? ""
         : whole        ? ", and the whole VR MISSION"
                        : "; not the whole VR MISSION, a save state was loaded on the way");
    s_changed = true, s_version++;
    judge();
}

void frame() {
    if (!s_changed && s_news.empty()) return;
    if (s_changed) {
        const double t = seconds();
        if (t < s_again) return;
        if (!write()) {
            if (!s_again) logf("vr", "achievements: %s", kSays[sResetBad].t[0]);
            s_again = t + 5;
            return;
        }
        s_changed = false, s_again = 0;
    }
    constexpr size_t kMost = 4;  // (there is room for six on the screen's list)
    size_t more = s_news.size() > kMost ? s_news.size() - (kMost - 1) : 0;
    for (size_t i = 0; i < s_news.size() - more; i++) {
        const ra::Popup& p = s_news[i];
        ra::toast(p.title, p.text, p.badgeUrl, p.kind, p.points);
    }
    if (more)
        ra::toast(say(sMissions), filled(say(sMany), "{n}", std::to_string(more)), std::string(kPictures) + "own/1", 1);
    s_news.clear();
}

// --- the list ---------------------------------------------------------------------------------------
bool here() {
    if (vr::loaded()) return true;
    read();
    return !s_book.won.empty();  // (the launcher, before the disc is in: what there was is still to be seen)
}
int lists() {
    read();
    return s_references.empty() ? 1 : 2;
}

const std::vector<ra::Achievement>& list(int which, Count& count) {
    read(), catchUp();
    const std::vector<Key>& m = missions();
    static std::vector<ra::Achievement> made;
    static Count sum;
    static unsigned version = 0;
    static int as = -1;
    const int l = language(), now = which * 8 + l;
    if (version != s_version || as != now) {
        version = s_version, as = now;
        made.clear(), sum = {};
        const auto put = [&](uint32_t id, const std::string& title, const std::string& text, uint32_t points,
                             const std::string& kind, const std::string& picture, const Rule& r) {
            ra::Achievement a;
            a.id = id, a.title = title, a.description = text, a.points = points;
            a.unlocked = s_book.got.count(id) != 0;
            a.badgeUrl = std::string(kPictures) + kind + (a.unlocked ? "/" : "_lock/") + picture;
            const Standing s = look(r, s_book, m);
            if (!r.can() || (!m.empty() && !s.here)) a.progress = say(sUnavailable);
            else if (!m.empty() && s.need > 1) a.progress = std::to_string(s.have) + "/" + std::to_string(s.need);
            sum.total++, sum.pointsTotal += points;
            if (a.unlocked) sum.had++, sum.points += points;
            made.push_back(std::move(a));
        };
        if (which == 0) {
            for (size_t i = 0; i < std::size(kOwn); i++)
                put(kFirst + kOwn[i].n, words(kOwn[i], kOwn[i].title, l), words(kOwn[i], kOwn[i].text, l),
                    kOwn[i].points, "own", std::to_string(kOwn[i].n), s_rules[i]);
        } else {
            for (const Reference& r : s_references) put(r.id, r.title, r.text, r.points, "ra", r.badge, r.rule);
        }
        std::stable_partition(made.begin(), made.end(), [](const ra::Achievement& a) {
            return !a.unlocked;
        });  // (as the campaign's: what is left to do first)
    }
    count = sum;
    return made;
}

const char* player() {
    static constexpr Name kWho[kPlayers] = {nSnake, nFox, nOcelot, nMantis};
    return kNames[kWho[std::clamp(vr::playerKept(), 0, kPlayers - 1)]].t[language()];
}

bool reset(std::string& message) {
    read();
    const Ledger before = s_book;
    s_book = {};
    if (!write()) {
        s_book = before;
        message = say(sResetBad);
        return false;
    }
    s_changed = false, s_version++;
    s_news.clear();
    s_attempt = {};
    std::erase_if(ra::popups(), [](const ra::Popup& p) { return p.badgeUrl.rfind(kPictures, 0) == 0; });
    logf("vr", "achievements: the VR Missions' begun anew");
    message = say(sResetDone);
    return true;
}

void letters(const std::function<void(const char*)>& add) {
    const auto all = [&](const auto& table) {
        for (const Words& w : table) add(w.t[6]), add(w.t[7]);
    };
    all(kNames), all(kPhrases), all(kSays);
}

// --- the pictures -----------------------------------------------------------------------------------
// one of the private copy's: a whole PNG, as far as its two ends tell
static bool badge(const std::string& name, std::string& png) {
    return contents(cache() / "badges" / (name + ".png"), png, 4u << 20) && png.size() > 45 &&
           !png.compare(0, 8, "\x89PNG\r\n\x1a\n") && !png.compare(png.size() - 8, 4, "IEND");
}
int image(const std::string& url, uint32_t& w, uint32_t& h, std::vector<uint8_t>& rgba, std::string& png) {
    const std::string rest = url.substr(std::string_view(kPictures).size());
    const size_t slash = rest.find('/');
    if (slash == std::string::npos) return -1;
    std::string kind = rest.substr(0, slash);
    const std::string name = rest.substr(slash + 1);
    const bool lock = kind.size() > 5 && kind.compare(kind.size() - 5, 5, "_lock") == 0;
    if (lock) kind.resize(kind.size() - 5);
    static double from = 0, spent = 0;  // a page of them for the first time: a few in each frame
    const double start = seconds();
    if (start - from > .012) from = start, spent = 0;
    if (spent > .006) return 0;
    const Own* o = &kOwn[0];
    if (kind == "ra") {
        const bool own = !name.empty() && badge(lock ? name + "_lock" : name, png);
        const bool other =
            !own && lock && !name.empty() && badge(name, png);  // (without its grey one: made of the coloured one)
        spent += seconds() - start;
        if (own || other) return own ? 1 : 2;
        png.clear();
    } else {
        const unsigned n = unsigned(strtoul(name.c_str(), nullptr, 10));
        for (const Own& each : kOwn)
            if (each.n == n) o = &each;
    }
    constexpr int kSize = 96;
    w = h = kSize;
    rgba = picture(*o, kSize, !lock);
    spent += seconds() - start;
    return 1;
}

}  // namespace rt::vraw
