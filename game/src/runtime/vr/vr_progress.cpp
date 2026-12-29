// VR Missions: what is open and what is cleared, as the PlayStation game counts it (its selection screen's actor,
// winmngr.c, and the 300 levels of its save), from the records alone: a level with a time of anybody's is cleared, so
// nothing else needs keeping and older records count too.
//
// Training (SNEAKING, no weapon, practice) is open from the start; a mode opens once the ones before it are cleared, a
// level once the one above it is; the special ones by the part of the whole that is done (VR MISSION counts for ten). With
// vr_all_open set all is open.
#include "vr_core.h"

#include "../settings.h"

#include <algorithm>
#include <array>

namespace rt::vr {
namespace {
constexpr int kPuzzle = 50, kVariety = 60, kMystery = 70, kNgSelection = 80,
              kNinjas = 85;  // how much of the whole each asks for
constexpr int kTold = 70;  // the disc's own pages, by its numbers
struct Known {
    const Data* of = nullptr;
    std::array<int, kTold> page{};  // a disc's page number -> ours
    std::vector<int> told;  // and back
    std::vector<std::vector<RowState>> rows;  // by our pages
    std::vector<bool> done;  // by our pages: every row cleared
    int percent = 0;
    u32 records = ~0u;
    bool allOpen = false;
} k;

bool cleared(int stage, int variant) {
    const Mission* m = data()->find(stage, variant);
    if (!m) return false;
    const int slot = stage == 96 ? kRunSlot : m->slot;
    for (int who = 0; who <= kOutfits && slot >= 0; who++)
        if (best(slot + 1000 * who, 0) != kNoTime) return true;
    return false;
}

// the disc's pages found by the way that leads to them
void pagesFind() {
    const auto& pages = data()->pages;
    const auto to = [&](int from, size_t line) {
        if (from < 0 || size_t(from) >= pages.size() || line >= pages[size_t(from)].rows.size()) return -1;
        const Page::Row& r = pages[size_t(from)].rows[line];
        return r.act == 1 ? r.to : -1;
    };
    auto& p = k.page;
    p.fill(-1), p[0] = 0;
    for (size_t i = 0; i < 4; i++) p[1 + i] = to(0, i);
    for (size_t i = 0; i < 2; i++) p[5 + i] = to(p[1], i);
    for (size_t i = 0; i < 2; i++) p[7 + i] = to(p[5], i), p[9 + i] = to(p[6], i);
    for (size_t w = 0; w < 8; w++) {
        p[11 + w] = to(p[2], w), p[35 + w] = to(p[3], w);
        for (size_t i = 0; i < 2; i++) p[19 + 2 * w + i] = to(p[11 + w], i), p[43 + 2 * w + i] = to(p[35 + w], i);
    }
    p[59] = to(p[4], 0), p[61] = to(p[59], 0), p[62] = to(p[59], 1);
    for (size_t i = 0; i < 4; i++) p[63 + i] = to(p[4], 1 + i);
    p[68] = to(p[4], 6), p[69] = to(p[4], 7);
    k.told.assign(pages.size(), -1);
    for (int i = 0; i < kTold; i++)
        if (p[size_t(i)] >= 0) k.told[size_t(p[size_t(i)])] = i;
}

void count() {
    const auto& pages = data()->pages;
    if (k.of != data()) k.of = data(), pagesFind(), k.records = ~0u;
    const bool all = settings::get().vrAllOpen;
    if (k.records == recordsChanged() && k.allOpen == all && k.rows.size() == pages.size()) return;
    k.records = recordsChanged(), k.allOpen = all;
    k.rows.assign(pages.size(), {}), k.done.assign(pages.size(), false);
    int won = 0;
    for (size_t n = 0; n < pages.size(); n++) {
        const Page& p = pages[n];
        bool every = false;
        for (const Page::Row& r : p.rows) {
            const bool won1 = r.act == 3 && cleared(r.to, p.variant);
            k.rows[n].push_back(won1 ? RowState::Done : RowState::Open);
            if (r.act != 3) continue;
            if (won1) won += r.to == 96 ? 10 : 1;
            every = (&r == &p.rows[0] || every) && won1;
        }
        k.done[n] = every;
    }
    // (300 of them; rounded down, and never none once there is one)
    k.percent = won ? std::max(1, won / 3) : 0;
    const auto done = [&](int told) { return k.page[size_t(told)] >= 0 && k.done[size_t(k.page[size_t(told)])]; };
    const auto any = [&](int from) {
        for (int i = 0; i < 8; i++)
            if (done(from + 2 * i)) return true;
        return false;
    };
    const auto every = [&](int from) {
        for (int i = 0; i < 8; i++)
            if (!done(from + 2 * i)) return false;
        return true;
    };
    const bool bare = done(7);
    const auto shut = [&](int page, size_t line, bool open) {
        if (page < 0 || size_t(page) >= k.rows.size() || line >= k.rows[size_t(page)].size() || open || all) return;
        k.rows[size_t(page)][line] = RowState::Shut;
    };
    // the levels one after the other, but for the first practice
    for (size_t n = 0; n < pages.size(); n++) {
        const int told = k.told[n];
        if (told == 7 || told == 61 || told == 62 || told == 4) continue;
        for (size_t i = 1; i < pages[n].rows.size(); i++)
            if (pages[n].rows[i].act == 3 && k.rows[n][i] != RowState::Done)
                shut(int(n), i, k.rows[n][i - 1] == RowState::Done);
    }
    const auto& p = k.page;
    shut(p[0], 2, bare && any(19)), shut(p[0], 3, bare || any(19) || any(43));
    shut(p[1], 1, bare), shut(p[5], 1, bare), shut(p[6], 0, bare), shut(p[6], 1, done(9));
    for (int i = 0; i < 8; i++) {
        const size_t w = size_t(i);
        shut(p[11 + w], 1, done(19 + 2 * i));
        shut(p[3], w, bare && done(19 + 2 * i)), shut(p[35 + w], 0, bare && done(19 + 2 * i)),
            shut(p[35 + w], 1, done(43 + 2 * i));
        const auto fight = [&](int page, size_t line, bool open) {
            if (page >= 0 && line < k.rows[size_t(page)].size() && k.rows[size_t(page)][line] != RowState::Done)
                shut(page, line, open);
        };
        if (!i) fight(p[61], 0, bare), fight(p[62], 0, bare);
        fight(p[61], w + 1, done(19 + 2 * i)), fight(p[62], w + 1, done(43 + 2 * i));
    }
    shut(p[4], 0, bare || any(19) || any(43)), shut(p[59], 0, bare || any(19)), shut(p[59], 1, bare || any(43));
    shut(p[4], 1, every(43)), shut(p[4], 2, k.percent >= kMystery), shut(p[4], 3, k.percent >= kPuzzle),
        shut(p[4], 4, k.percent >= kVariety);
    if (p[4] >= 0 && k.rows[size_t(p[4])].size() > 5 && k.rows[size_t(p[4])][5] != RowState::Done)
        shut(p[4], 5, bare && done(9) && every(19) && every(43));
    shut(p[4], 6, k.percent >= kNinjas), shut(p[4], 7, k.percent >= kNgSelection);
    // what leads to a page is marked cleared once all it leads to is
    for (size_t pass = 0; pass < 4; pass++)
        for (size_t n = pages.size(); n-- > 0;) {
            const Page& q = pages[n];
            bool full = !q.rows.empty(), some = false;
            for (size_t i = 0; i < q.rows.size(); i++) {
                const Page::Row& r = q.rows[i];
                if (r.act == 1 && size_t(r.to) < pages.size() && k.done[size_t(r.to)] && k.rows[n][i] == RowState::Open)
                    k.rows[n][i] = RowState::Done;
                if (r.act != 1 && r.act != 3) continue;
                some = true, full = full && k.rows[n][i] == RowState::Done;
            }
            k.done[n] = some && full;
        }
}
}  // namespace

RowState rowState(u32 page, u32 row) {
    if (!data()) return RowState::Open;
    count();
    return page < k.rows.size() && row < k.rows[page].size() ? k.rows[page][row] : RowState::Open;
}
int opensAt(u32 page, u32 row) {
    if (!data()) return 0;
    count();
    static constexpr int kAsks[] = {-1, -1, kMystery, kPuzzle, kVariety, -1, kNinjas, kNgSelection};
    return page < k.told.size() && k.told[page] == 4 && row < std::size(kAsks) ? kAsks[row] : -1;
}
int percentDone() {
    if (!data()) return 0;
    count();
    return k.percent;
}

// The words of the selection screen's lines, as the disc has them (each is a key of the languages' table)
std::string rowName(u32 page, u32 row) {
    static constexpr const char* kFirst[] = {"SNEAKING MODE", "WEAPON MODE", "ADVANCED MODE", "SPECIAL MODE",
                                             "CHARACTER",     "SAVE",        "EXIT"};
    static constexpr const char* kSpecial[] = {"1 MIN. BATTLE", "VS. 12 BATTLE", "MYSTERY", "PUZZLE",
                                               "VARIETY",       "VR MISSION",    "NINJA",   "NG SELECTION"};
    static constexpr const char* kWeapons[] = {"SOCOM",    "C4",     "FA-MAS", "GRENADE",
                                               "CLAYMORE", "NIKITA", "PSG1",   "STINGER"};
    if (!data()) return "";
    count();
    if (page >= k.told.size()) return "";
    const int told = k.told[page];
    const auto one = [&](const auto& list, u32 at) {
        return at < std::size(list) ? std::string(list[at]) : std::string();
    };
    if (told == 0) return one(kFirst, row);
    if (told == 1) return row ? "SOCOM" : "NO WEAPON";
    if (told == 2 || told == 3) return one(kWeapons, row);
    if (told == 4) return one(kSpecial, row);
    if (told == 59) return row ? "VS. ENEMY" : "VS. TARGET";
    if (told == 61 || told == 62) return row ? one(kWeapons, row - 1) : "NO WEAPON";
    if (told == 5 || told == 6 || (told >= 11 && told <= 18) || (told >= 35 && told <= 42))
        return row ? "TIME ATTACK" : "PRACTICE";
    if (row < data()->pages[page].rows.size() && data()->pages[page].rows[row].act == 5)
        return one(kPlayerNames, u32(data()->pages[page].rows[row].to));
    char b[16];
    snprintf(b, sizeof b, "LEVEL %02u", row + 1);
    return b;
}
}  // namespace rt::vr
