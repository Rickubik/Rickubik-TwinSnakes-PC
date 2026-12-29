// VR Missions: the selection screen (the disc's: mode, weapon, practice / time attack, level; and who plays, the port's
// own) and the other two of the title's words, EXTRA and OPTIONS. What is chosen is kept here; the port draws it over the
// picture (gfx/vr_select.cpp) before a living backdrop (gfx/world_paint.h).
#include "vr_core.h"

#include "../gfx/world_paint.h"
#include "../settings.h"

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cmath>
#include <mutex>

namespace rt::hle {
bool rumbleChosen();  // hle_options.cpp: the game's own option
void rumbleChoose(bool on);
}  // namespace rt::hle
namespace rt::vr {
namespace {
constexpr u32 kUp = 0x1000, kRight = 0x2000, kDown = 0x4000, kLeft = 0x8000, kAccept = 0x100080, kBack = 0x20,
              kOther = 0x10;

// --- the backdrops ----------------------------------------------------------------------------
constexpr int kKinds = int(gfx::Backdrop::Count) - 1,
              kAlternate = kKinds + 1;  // the setting: 0 the disc's own, 1.. each, then all in turn
constexpr const char* kBackNames[kAlternate + 1] = {"ORIGINAL", "CIRCUITS", "MATRIX", "DIGITAL BLUE",
                                                    "HEXAGONS", "RADAR",    "HELIX",  "IN TURN"};
constexpr u64 kMixMs = 2600;
u64 turnMs() {  // (MGSTT_VR_TURN_MS: test runs)
    static const u64 ms = lab() && rt::envGet("MGSTT_VR_TURN_MS") ? u64(atoi(rt::envGet("MGSTT_VR_TURN_MS"))) : 40000;
    return ms;
}
struct Behind {
    int shown = -1, next = -1;
    u64 since = 0, mixing = 0;
} s_behind;

// `menu`: the disc's own is its circuits, in a room nothing
void backdrop(bool menu) {
    const int set = std::clamp(settings::get().vrBackground, 0, kAlternate);
    const u64 at = SDL_GetTicks();
    Behind& b = s_behind;
    int want = set == 0 ? menu ? 1 : 0 : set;
    if (set == kAlternate) want = b.shown > 0 && at - b.since < turnMs() ? b.shown : 1 + std::max(0, b.shown) % kKinds;
    if (b.shown < 0) b.shown = want, b.next = -1, b.since = at;
    if (b.next < 0 && want != b.shown) b.next = want, b.mixing = at;
    float mix = 0;
    if (b.next >= 0) {
        const float x = std::min(1.f, float(at - b.mixing) / (set == kAlternate ? kMixMs : 700.f));
        mix = x * x * (3 - 2 * x);
        if (x >= 1) b.shown = b.next, b.next = -1, b.since = at, mix = 0;
    }
    if (menu || b.shown || b.next > 0)
        gfx::paintBackdrop(gfx::Backdrop(b.shown), gfx::Backdrop(std::max(0, b.next)), mix, menu ? .85f : .58f, menu);
}

// --- the port's own pages ---------------------------------------------------------------------
enum Own : u32 { kOptions = 1000, kExtra, kMusic, kRecords };
enum Option {
    kVolume,
    kSongs,
    kEffects,
    kVibration,
    kBackground,
    kOrder,
    kControls,
    kScreen,
    kOptionsExit,
    kOptionRows
};
constexpr const char* kOptionNames[kOptionRows] = {"VOLUME",   "MUSIC",    "EFFECTS", "VIBRATION", "BACKGROUND",
                                                   "MISSIONS", "CONTROLS", "SCREEN",  "EXIT"};
constexpr const char* kExtraNames[] = {"MUSIC", "RECORDS", "EXIT"};
constexpr const char* kSongNames[] = {"SNEAKING", "BRIEFING", "DEFEAT",  "VICTORY",
                                      "ADVANCED", "ALERT",    "WEAPONS", "SELECTION"};
// the records' page: the modes, and what each one holds
constexpr u32 kModes = 4;

bool own(u32 page) { return page >= kOptions; }
u32 rowsOf(u32 page) {
    switch (page) {
    case kOptions: return kOptionRows;
    case kExtra: return u32(std::size(kExtraNames));
    case kMusic: return u32(std::size(kSongNames));
    case kRecords: return kModes;
    default: return page < data()->pages.size() ? u32(data()->pages[page].rows.size()) : 1;
    }
}
int* volumeOf(u32 row) {
    settings::Settings& s = settings::get();
    return row == kVolume ? &s.volume : row == kSongs ? &s.volumeMusic : row == kEffects ? &s.volumeEffects : nullptr;
}

// how many missions a page and all it leads to have, and how many of them are cleared
void countUnder(u32 page, int& won, int& all, int depth = 0) {
    if (page >= data()->pages.size() || depth > 6) return;
    const auto& rows = data()->pages[page].rows;
    for (u32 i = 0; i < rows.size(); i++) {
        if (rows[i].act == 1) countUnder(u32(rows[i].to), won, all, depth + 1);
        if (rows[i].act == 3) all++, won += rowState(page, i) == RowState::Done;
    }
}

// --- the state --------------------------------------------------------------------------------
struct Held {
    u32 key = 0;
    int frames = 0;
} s_held;
u32 s_turns = 0, s_refused = 0, s_saved = 0, s_left = 0;
int s_way = 1;
bool s_going = false;
std::mutex s_lookMutex;
SelectLook s_look;

void turnTo(u32 page, u32 row, int way) {
    now.page = page, now.pageRow = row;
    s_way = way, s_turns++;
}
void leave(Guest& g) {
    now.layUi = layLoad(g, kLayUi, 4);
    now.layBack = layLoad(g, kLayBack, 4);
    now.menuState = kSelBack;
    now.jukebox = 0;
}
void optionTurn(Guest& g, u32 row, int by) {
    settings::Settings& s = settings::get();
    if (int* v = volumeOf(row)) {
        const int to = std::clamp(by > 0 ? (*v / 5 + 1) * 5 : ((*v + 4) / 5 - 1) * 5, 0, 100);
        if (to == *v) return;
        *v = to;
    } else if (row == kVibration) hle::rumbleChoose(!hle::rumbleChosen());
    else if (row == kBackground)
        s.vrBackground = (std::clamp(s.vrBackground, 0, kAlternate) + by + kAlternate + 1) % (kAlternate + 1);
    else if (row == kOrder) s.vrAllOpen = !s.vrAllOpen;
    else return;
    settings::save();
    menuSound(g, 0xF8);
}
void ownChosen(Guest& g) {
    const u32 row = now.pageRow;
    if (now.page == kOptions) {
        if (row == kControls || row == kScreen)
            menuSound(g, 0xF9), gfx::menuOpenSettings(row == kControls ? "CONTROLS" : "DISPLAY");
        else if (row == kOptionsExit) menuSound(g, 0xF7), leave(g);
        else if (!volumeOf(row)) optionTurn(g, row, 1);
    } else if (now.page == kExtra) {
        if (row == 2) return menuSound(g, 0xF7), leave(g);
        sound(kRoomSounds, kPageOpens);
        turnTo(row ? kRecords : kMusic, 0, 1);
    } else if (now.page == kMusic) menuSound(g, 0xF9), now.jukebox = row + 1;
}
void ownBack(Guest& g) {
    if (now.page == kOptions || now.page == kExtra) return menuSound(g, 0xF7), leave(g);
    sound(kRoomSounds, kPageCloses);
    now.jukebox = 0;
    turnTo(kExtra, now.page == kRecords ? 1 : 0, -1);
}

void chosen(Guest& g) {
    const Page& p = data()->pages[now.page];
    const Page::Row row = p.rows[now.pageRow];
    if (rowState(now.page, now.pageRow) == RowState::Shut) {
        sound(kRoomSounds, kIsShut);
        s_refused++;
        return;
    }
    switch (row.act) {
    case 1: sound(kRoomSounds, kPageOpens), turnTo(u32(row.to), 0, 1); break;
    case 2: menuSound(g, 0xF7), leave(g); break;
    case 3:
        menuSound(g, 0xF9);
        curtain(true);
        s_going = true;
        now.menuState = kStart;
        now.menuKey = now.frames;
        break;
    case 4: menuSound(g, 0xF9), recordsWrite(), s_saved++; break;
    case 5:  // that one plays, and back
        menuSound(g, 0xF9);
        playerKeep(now.chosen = row.to);
        turnTo(u32(p.up), u32(p.upRow), -1);
        break;
    default: break;
    }
}

// a direction held goes on by itself
u32 again(u32 key) {
    const u32 down = keysHeld() & (kUp | kDown | kLeft | kRight);
    if (down != s_held.key) s_held = {down, 0};
    else if (down && ++s_held.frames >= 24 && s_held.frames % 6 == 0) key |= down;
    return key;
}

// the page of the mission he comes from, and its row there
u32 pageOf(int stage, int variant, u32& row) {
    if (stage >= 96 && stage <= 105) stage = 96;
    const auto& pages = data()->pages;
    for (u32 n = 1; n < pages.size(); n++)
        if (pages[n].variant == variant)
            for (row = 0; row < pages[n].rows.size(); row++)
                if (pages[n].rows[row].act == 3 && pages[n].rows[row].to == stage) return n;
    return row = 0;
}

// what a mission asks for, in the languages' words
void aims(const Mission& m, std::vector<std::string>& to) {
    const bool match = m.group.compare(0, 5, "1 MIN") == 0;
    if (match) to.push_back("AS MANY AS YOU CAN IN A MINUTE");
    else if (m.group.compare(0, 6, "VS. 12") == 0) to.push_back("DEFEAT TWELVE SOLDIERS");
    else if (m.rules & kKillAll) to.push_back("DEFEAT ALL THE SOLDIERS");
    if (!m.targets.empty() && !(m.rules & kTargetsMay)) to.push_back("DESTROY ALL THE TARGETS");
    if (m.rules & kMines) to.push_back("PICK UP THE MINES");
    if (!match && !m.programmed() && !(m.rules & kMines)) to.push_back("REACH THE GOAL");
    if (m.rules & kSeenEnds) to.push_back("DO NOT BE SEEN");
    if (m.rules & kNoHurt) to.push_back("DO NOT HARM THE SOLDIERS");
}
const char* weaponName(int id) {
    static constexpr std::pair<int, const char*> kNames[] = {
        {3, "SOCOM"},    {18, "FA-MAS"}, {17, "GRENADE"},      {6, "NIKITA"},         {7, "STINGER"},
        {8, "CLAYMORE"}, {9, "C4"},      {10, "STUN GRENADE"}, {11, "CHAFF GRENADE"}, {4, "PSG1"}};
    for (const auto& [k, n] : kNames)
        if (k == id) return n;
    return "NO WEAPON";
}

void ownLook(SelectLook& s) {
    const settings::Settings& set = settings::get();
    static constexpr const char* kPathOf[] = {"OPTIONS", "EXTRA", "MUSIC", "RECORDS"};
    s.path = {"VR TRAINING"};
    if (now.page >= kMusic) s.path.push_back(kPathOf[1]);
    s.path.push_back(kPathOf[now.page - kOptions]);
    s.kind = now.page == kOptions ? SelectLook::Options : now.page == kRecords ? SelectLook::Records : SelectLook::List;
    for (u32 i = 0; i < rowsOf(now.page); i++) {
        SelectLook::Row r;
        if (now.page == kOptions) {
            r.name = kOptionNames[i];
            if (const int* v = volumeOf(i)) r.bar = *v;
            else if (i == kVibration) r.value = hle::rumbleChosen() ? "ON" : "OFF";
            else if (i == kBackground) r.value = kBackNames[std::clamp(set.vrBackground, 0, kAlternate)];
            else if (i == kOrder) r.value = set.vrAllOpen ? "ALL OPEN" : "ONE BY ONE";
        } else if (now.page == kExtra) r.name = kExtraNames[i];
        else if (now.page == kMusic)
            r.name = kSongNames[i], r.state = now.jukebox == i + 1 ? RowState::Done : RowState::Open;
        else {
            r.name = rowName(0, i);
            countUnder(u32(data()->pages[0].rows[i].to), r.won, r.all);
            r.state = rowState(0, i);
        }
        s.rows.push_back(std::move(r));
    }
}

void discLook(SelectLook& s) {
    const Page& p = data()->pages[now.page];
    for (u32 n = now.page, guard = 0; n && guard < 8; guard++) {
        const Page& q = data()->pages[n];
        s.path.insert(s.path.begin(), rowName(u32(q.up), u32(q.upRow)));
        n = u32(q.up);
    }
    s.path.insert(s.path.begin(), "VR TRAINING");
    for (u32 i = 0; i < p.rows.size(); i++) {
        SelectLook::Row r;
        r.name = rowName(now.page, i), r.state = rowState(now.page, i);
        if (p.rows[i].act == 1) countUnder(u32(p.rows[i].to), r.won, r.all);
        if (p.rows[i].act == 5) r.state = p.rows[i].to == now.chosen ? RowState::Done : RowState::Open;
        s.rows.push_back(std::move(r));
    }
    s.kind = !p.rows.empty() && p.rows[0].act == 5 ? SelectLook::People : SelectLook::List;
    if (now.pageRow >= p.rows.size()) return;
    const Page::Row row = p.rows[now.pageRow];
    if (s.rows[now.pageRow].state == RowState::Shut) s.needs = opensAt(now.page, now.pageRow);
    if (row.act != 3) return;
    const Mission* m = data()->find(row.to, p.variant);
    if (!m) return;
    s.level = true;
    s.match = m->group.compare(0, 5, "1 MIN") == 0;
    s.weapon = weaponName(m->weapon);
    s.limit = m->limit, s.soldiers = m->guards, s.targets = int(m->targets.size());
    aims(*m, s.aims);
    const int slot = recordSlot(m, row.to == 96 ? kRunSlot : m->slot, playerFor(m));
    for (int k = 0; k < 3; k++) {
        const u32 t = slot < 0 ? kNoTime : best(slot, k);
        s.best[k] = t == kNoTime ? ~0u : s.match ? kCounted - t : t;
    }
}
}  // namespace

// one frame of it, the title's words away (vr_menu.cpp)
void selectTick(Guest& g, u32 key) {
    switch (now.menuState) {
    case kSelLoaded:
        s_going = false;
        now.page = now.pageRow = 0;
        now.chosen = playerKept();
        if (now.comesBack) now.page = pageOf(now.stage, now.variant, now.pageRow), now.comesBack = false;
        else if (now.wheel) now.page = now.wheel == 1 ? kExtra : kOptions;
        s_turns++, s_way = 1;
        layPlay(g, now.layUi, kClose);
        layPlay(g, now.layBack, kClose);
        now.menuState = kSelOpening;
        break;
    case kSelOpening:
        if (layBusy(g, now.layBack) || layBusy(g, now.layUi)) break;
        layFree(g, now.layUi);
        layFree(g, now.layBack);
        now.menuState = kSelect;
        break;
    case kSelect: {
        const u32 rows = std::max(1u, rowsOf(now.page));
        now.pageRow = std::min(now.pageRow, rows - 1);
        key = again(key);
        if (key & (kUp | kDown)) {
            menuSound(g, 0xF8);
            now.pageRow = (now.pageRow + (key & kUp ? rows - 1 : 1)) % rows;
        } else if (key & kBack) {
            if (own(now.page)) return ownBack(g);
            if (!now.page) return menuSound(g, 0xF7), leave(g);
            sound(kRoomSounds, kPageCloses);
            const Page& p = data()->pages[now.page];
            turnTo(u32(p.up), u32(p.upRow), -1);
        } else if (key & kAccept) {
            if (own(now.page)) ownChosen(g);
            else chosen(g);
        } else if (now.page == kOptions && (key & (kLeft | kRight))) optionTurn(g, now.pageRow, key & kLeft ? -1 : 1);
        else if (key & kOther) optionTurn(g, kBackground, 1);
        break;
    }
    case kStart:  // (the curtain comes down first)
        if (now.frames - now.menuKey < 16) break;
        loadMission(g, data()->pages[now.page].rows[now.pageRow].to, data()->pages[now.page].variant);
        now.menuState = kGone;
        break;
    case kSelBack:  // the title screen again, under this one
        if (layBusy(g, now.layBack) || layBusy(g, now.layUi)) break;
        layPlay(g, now.layBack, kOpen);
        layPlay(g, now.layUi, kOpen);
        now.menuState = kOpening;
        break;
    default: break;
    }
}

// each frame: what the port draws, and what lives behind it or around a room
void selectShow() {
    SelectLook s;
    const u32 st = now.menuState;
    if (st == kSelBack) s_left = now.frames;
    const bool lingers = st > kLoaded && st < kGone && s_left && now.frames - s_left < 22;  // (the title comes over it)
    s.on = menuOpen() && !stageHere() && ((st >= kSelLoaded && st <= kSelBack) || (st == kGone && s_going) || lingers);
    if (s.on) {
        backdrop(true);
        s.page = now.page, s.row = now.pageRow, s.turns = s_turns, s.way = s_way;
        s.refused = s_refused, s.saved = s_saved, s.leaves = st == kSelBack || lingers, s.going = s_going;
        s.percent = percentDone();
        s.who = kPlayerNames[std::clamp(now.chosen, 0, kOutfits)];
        s.discs = settings::get().vrBackground == 0;
        if (own(now.page)) ownLook(s);
        else if (now.page < data()->pages.size()) discLook(s);
    } else if (stageHere() && now.phase != Phase::Leave) backdrop(false);
    if (static u32 told = ~0u, toldRow = ~0u;
        lab() && s.on && (told != s.turns || toldRow != s.row)) {  // (for the test runs)
        told = s.turns, toldRow = s.row;
        std::string states;
        for (const auto& r : s.rows) states += char('0' + int(r.state));
        logf("vr", "lab: selection page %u row %u states %s percent %d needs %d", s.page, s.row, states.c_str(),
             s.percent, s.needs);
    }
    s.at = SDL_GetTicks();
    std::lock_guard lk(s_lookMutex);
    s_look = std::move(s);
}
SelectLook selectLook() {
    std::lock_guard lk(s_lookMutex);
    if (SDL_GetTicks() - s_look.at > 4000) return {};
    return s_look;
}
}  // namespace rt::vr
