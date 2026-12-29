// VR Missions: what their achievements go by, apart from the game (tests/vr-awards tries this on its own).
//
// Only a mission won counts, as vr_core.cpp's clear() tells it, and only one played from its start: a save state loaded
// in the middle of a mission takes it out of the count until it begins again. What has been won is kept in a ledger that
// is in the profile and in no save state (achievements_vr.cpp), each player's missions apart from the others'. An
// achievement is a line of text over that ledger:
//
//   all 15 mode=sneak v=2          every mission of those chosen has been won, and there are 15 of them at least
//   some 10                        10 different ones
//   under 12.5 1 slot=33           1 of them in 12.5 seconds or less
//   left 50 1 mode=weapon          1 with half of its time left (50 in 100)
//   hits 30 1 g=1_MIN._BATTLE...   1 with 30 down (the battles of one minute)
//   better 10                      his own record beaten in 10 different ones
//   everyone 1                     1 that each of the four has won
//   run        run-under 600       a whole VR MISSION, in 600 seconds or less
//   none <why>                     nothing in the game's hands tells it: it cannot be had
//
// & between two of them: both. "as 1" before one: as that player (0, unsaid, whoever the mission is for; 1 Gray Fox,
// 2 Ocelot, 3 Mantis). Which missions: mode=sneak|weapon|advanced|run|special v=<variant> w=<weapon> g=<the group's
// name, _ for its spaces> l=<level> s=<stage> slot=<record> timed=1; 3-7 a stretch of numbers, commas for one or another.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rt::vraw {

constexpr int kPlayers = 4, kEach = 1000;  // each player's records are so many further on (vr_records.cpp, recordSlot)
constexpr int kWholeRun = 230;  // and a whole VR MISSION has this one's place
constexpr std::uint32_t kNever = ~0u;

enum Mode : int { kSneak = 1, kWeapon = 2, kAdvanced = 4, kRun = 8, kSpecial = 16 };
constexpr int modeOf(int stage) {
    return stage < 16 ? kSneak : stage < 56 ? kWeapon : stage < 96 ? kAdvanced : stage < 106 ? kRun : kSpecial;
}

// what may be asked of a mission (vr_data.h Mission)
struct Key {
    int stage = 0, variant = 0, level = 0, slot = -1, weapon = 0;
    std::uint32_t limit = 0;  // in 1/60 s, 0 none
    std::string group;  // the special ones'
    bool forNinja() const { return group == "NINJA"; }  // (his whoever has been chosen: they are in the first list)
};

using Stretch = std::pair<int, int>;
struct Select {
    int modes = 0;  // 0: any
    std::vector<Stretch> variant, weapon, level, stage, slot;
    std::vector<std::string> group;
    bool timed = false;

    static bool in(const std::vector<Stretch>& of, int v) {
        return of.empty() ||
               std::any_of(of.begin(), of.end(), [&](const Stretch& s) { return v >= s.first && v <= s.second; });
    }
    bool has(const Key& k) const {
        return (!modes || (modes & modeOf(k.stage))) && in(variant, k.variant) && in(weapon, k.weapon) &&
               in(level, k.level) && in(stage, k.stage) && in(slot, k.slot) && (!timed || k.limit) &&
               (group.empty() || std::find(group.begin(), group.end(), k.group) != group.end());
    }
};
struct Term {
    enum Kind { All, Some, Under, Left, Hits, Better, Everyone, Run } kind = Some;
    int as = 0;
    std::uint32_t many = 1;  // so many missions
    std::uint32_t mark = 0;  // Under, Run: 1/60 s (Run: 0 any); Left: in 100; Hits: how many down
    Select which;
};
struct Rule {
    std::vector<Term> terms;  // none: it cannot be had
    std::string why;
    bool can() const { return !terms.empty(); }
};

// a rule's text; false and what is wrong with it: it is not one
inline bool readRule(std::string_view text, Rule& to, std::string& wrong) {
    to = {};
    std::vector<std::string_view> w;
    for (size_t at = 0; at < text.size();) {
        while (at < text.size() && (text[at] == ' ' || text[at] == '\t' || text[at] == '\r')) at++;
        const size_t from = at;
        while (at < text.size() && text[at] != ' ' && text[at] != '\t' && text[at] != '\r') at++;
        if (at > from) w.push_back(text.substr(from, at - from));
    }
    const auto no = [&](const char* what, std::string_view word = {}) {
        wrong = std::string(what) + (word.empty() ? "" : ": ") + std::string(word);
        to = {};
        return false;
    };
    if (w.empty()) return no("empty");
    if (w[0] == "none") {
        for (size_t i = 1; i < w.size(); i++) to.why += (i > 1 ? " " : "") + std::string(w[i]);
        return true;
    }
    const auto whole = [](std::string_view s, std::uint32_t& v) {
        if (s.empty() || s.size() > 9) return false;
        v = 0;
        for (const char c : s) {
            if (c < '0' || c > '9') return false;
            v = v * 10 + std::uint32_t(c - '0');
        }
        return true;
    };
    const auto frames = [&](std::string_view s,
                            std::uint32_t& v) {  // seconds, with a point: 1/60 s, down to a whole one
        const size_t dot = s.find('.');
        std::uint32_t a = 0, b = 0;
        if (!whole(s.substr(0, dot), a) || a > 100000) return false;
        v = a * 60;
        if (dot == std::string_view::npos) return true;
        const std::string_view part = s.substr(dot + 1);
        if (part.size() > 3 || !whole(part, b)) return false;
        for (size_t i = part.size(); i < 3; i++) b *= 10;
        v += b * 60 / 1000;
        return true;
    };
    const auto each = [](std::string_view s, auto&& one) {
        for (size_t at = 0; at <= s.size();) {
            const size_t comma = std::min(s.find(',', at), s.size());
            if (!one(s.substr(at, comma - at))) return false;
            at = comma + 1;
        }
        return true;
    };
    size_t i = 0;
    while (i < w.size()) {
        Term t;
        if (w[i] == "as") {
            std::uint32_t who = 0;
            if (++i >= w.size() || !whole(w[i], who) || who >= std::uint32_t(kPlayers)) return no("as whom");
            t.as = int(who), i++;
        }
        if (i >= w.size()) return no("nothing to do");
        const std::string_view verb = w[i++];
        const auto number = [&](std::uint32_t& v) { return i < w.size() && whole(w[i++], v) && v; };
        bool good = true;
        if (verb == "all") t.kind = Term::All, good = number(t.many);
        else if (verb == "some") t.kind = Term::Some, good = number(t.many);
        else if (verb == "better") t.kind = Term::Better, good = number(t.many);
        else if (verb == "everyone") t.kind = Term::Everyone, good = number(t.many) && !t.as;
        else if (verb == "under")
            t.kind = Term::Under, good = i < w.size() && frames(w[i++], t.mark) && t.mark && number(t.many);
        else if (verb == "left") t.kind = Term::Left, good = number(t.mark) && t.mark < 100 && number(t.many);
        else if (verb == "hits") t.kind = Term::Hits, good = number(t.mark) && number(t.many);
        else if (verb == "run") t.kind = Term::Run;
        else if (verb == "run-under") t.kind = Term::Run, good = i < w.size() && frames(w[i++], t.mark) && t.mark;
        else return no("what is this", verb);
        if (!good) return no("numbers of", verb);
        for (; i < w.size() && w[i] != "&"; i++) {
            const size_t is = w[i].find('=');
            if (is == std::string_view::npos || t.kind == Term::Run) return no("what is this", w[i]);
            const std::string_view key = w[i].substr(0, is), v = w[i].substr(is + 1);
            std::vector<Stretch>* of = key == "v"      ? &t.which.variant
                                       : key == "w"    ? &t.which.weapon
                                       : key == "l"    ? &t.which.level
                                       : key == "s"    ? &t.which.stage
                                       : key == "slot" ? &t.which.slot
                                                       : nullptr;
            if (of) {
                good = each(v, [&](std::string_view s) {
                    const size_t to_ = s.find('-');
                    std::uint32_t a = 0, b = 0;
                    if (!whole(s.substr(0, to_), a)) return false;
                    if (to_ == std::string_view::npos) b = a;
                    else if (!whole(s.substr(to_ + 1), b) || b < a) return false;
                    of->push_back({int(a), int(b)});
                    return true;
                });
            } else if (key == "mode") {
                good = each(v, [&](std::string_view s) {
                    const int m = s == "sneak"      ? kSneak
                                  : s == "weapon"   ? kWeapon
                                  : s == "advanced" ? kAdvanced
                                  : s == "run"      ? kRun
                                  : s == "special"  ? kSpecial
                                                    : 0;
                    t.which.modes |= m;
                    return m != 0;
                });
            } else if (key == "g") {
                good = each(v, [&](std::string_view s) {
                    std::string name(s);
                    std::replace(name.begin(), name.end(), '_', ' ');
                    t.which.group.push_back(name);
                    return !name.empty();
                });
            } else if (key == "timed") t.which.timed = good = v == "1";
            else good = false;
            if (!good) return no("which missions", w[i]);
        }
        to.terms.push_back(std::move(t));
        if (i < w.size() && ++i >= w.size()) return no("nothing after &");
    }
    return true;
}

// --- what has been won -------------------------------------------------------------------------
struct Won {
    std::uint32_t times = 0;  // how often
    std::uint32_t best = kNever;  // in 1/60 s
    std::uint32_t hits = 0;  // a battle of one minute's: the most he has brought down
    std::uint32_t better = 0;  // how often he has beaten his own record
};
struct Ledger {
    std::map<int, Won> won;  // by the record's place
    std::map<std::uint32_t, long long> got;  // the achievements had, and when

    void add(int place, std::uint32_t time, std::uint32_t hits) {
        Won& w = won[place];
        if (w.times && (hits || w.hits ? hits > w.hits : time < w.best)) w.better++;
        w.times++;
        w.best = std::min(w.best, time);
        w.hits = std::max(w.hits, hits);
    }
    const Won* at(int place) const {
        const auto it = won.find(place);
        return it == won.end() || !it->second.times ? nullptr : &it->second;
    }

    static constexpr const char* kHead = "MGSTT_VR_ACHIEVEMENTS 1";
    std::string text() const {
        std::string s = std::string(kHead) + "\n";
        char b[96];
        for (const auto& [place, w] : won) {
            snprintf(b, sizeof b, "won %d %u %u %u %u\n", place, w.times, w.best, w.hits, w.better);
            s += b;
        }
        for (const auto& [id, when] : got) {
            snprintf(b, sizeof b, "got %u %lld\n", id, when);
            s += b;
        }
        return s;
    }
    // false: it is not one of these files (nothing is taken from it)
    bool read(const std::string& s) {
        won.clear(), got.clear();
        const std::string head = kHead;
        if (s.compare(0, head.size(), head) ||
            (s.size() > head.size() && s[head.size()] != '\n' && s[head.size()] != '\r'))
            return false;
        for (size_t at = s.find('\n'); at != std::string::npos && ++at < s.size(); at = s.find('\n', at)) {
            const std::string line = s.substr(at, std::min(s.find('\n', at), s.size()) - at);
            int place = 0;
            unsigned a = 0, b = 0, c = 0, d = 0;
            long long when = 0;
            if (sscanf(line.c_str(), "won %d %u %u %u %u", &place, &a, &b, &c, &d) == 5 && place >= 0 &&
                place < kPlayers * kEach && a)
                won[place] = {a, b, c, d};
            else if (sscanf(line.c_str(), "got %u %lld", &a, &when) == 2 && a) got[a] = when;
        }
        return true;
    }
};

// --- how a rule stands --------------------------------------------------------------------------
struct Standing {
    bool had = false;  // it is met
    bool here = false;  // there are missions enough for it, and something tells it
    std::uint32_t have = 0, need = 0;
};
inline Standing look(const Rule& r, const Ledger& l, const std::vector<Key>& missions) {
    Standing s;
    s.here = s.had = r.can();
    for (const Term& t : r.terms) {
        std::uint32_t have = 0, there = 0;
        if (t.kind == Term::Run) {
            const Won* w = l.at(kWholeRun + kEach * t.as);
            const bool ok = w && (!t.mark || w->best <= t.mark);
            s.have += ok, s.need++, s.had &= ok;
            continue;
        }
        for (const Key& k : missions) {
            if (k.slot < 0 || !t.which.has(k) || (k.forNinja() && (t.as || t.kind == Term::Everyone))) continue;
            there++;
            const Won* w = l.at(k.slot + kEach * t.as);
            bool ok = w != nullptr;
            switch (t.kind) {
            case Term::Under: ok = ok && w->best <= t.mark; break;
            case Term::Left:
                ok = ok && k.limit && std::uint64_t(w->best) * 100 <= std::uint64_t(k.limit) * (100 - t.mark);
                break;
            case Term::Hits: ok = ok && w->hits >= t.mark; break;
            case Term::Better: ok = ok && w->better; break;
            case Term::Everyone:
                for (int who = 1; who < kPlayers; who++) ok = ok && l.at(k.slot + kEach * who);
                break;
            default: break;
            }
            have += ok;
        }
        const std::uint32_t need = t.kind == Term::All ? std::max(t.many, there) : t.many;
        s.here &= there >= t.many;
        s.had &= there >= t.many && have >= need;
        s.have += std::min(have, need), s.need += need;
    }
    return s;
}

// --- a mission as it is played ------------------------------------------------------------------
struct Attempt {
    bool clean = false;  // this one, from its start to here, without a save state (false while none has begun)
    bool wholeRun = false;  // and all of the VR MISSION it is part of

    void begins(bool runToo) {  // or begins again. runToo: a VR MISSION's first stage, as he sets out
        clean = true;
        wholeRun |= runToo;
    }
    // A save state has been loaded. Before the start, at the briefing, all is still to be done
    void loaded(bool briefing, bool runToo) {
        clean = briefing;
        wholeRun = briefing && runToo;
    }
};

// --- RetroAchievements' own list of them ---------------------------------------------------------
// Which of the rules above goes for each: "<its number> <rule>" a line, # to the end of a line for a remark
inline std::map<std::uint32_t, Rule> readMap(const std::string& s, std::vector<std::string>& wrong) {
    std::map<std::uint32_t, Rule> m;
    int n = 0;
    for (size_t at = 0; at < s.size();) {
        const size_t end = std::min(s.find('\n', at), s.size());
        std::string line = s.substr(at, end - at);
        at = end + 1, n++;
        line.resize(std::min(line.find('#'), line.size()));
        char* rest = nullptr;
        const unsigned long id = strtoul(line.c_str(), &rest, 10);
        while (rest && *rest == ' ') rest++;
        if (line.find_first_not_of(" \t\r") == std::string::npos) continue;
        Rule r;
        std::string why = "its number";
        if (!id || id > 0xFFFFFFFFul || !readRule(rest, r, why))
            wrong.push_back("line " + std::to_string(n) + ": " + why);
        else if (!m.emplace(std::uint32_t(id), std::move(r)).second)
            wrong.push_back("line " + std::to_string(n) + ": twice");
    }
    return m;
}

// The marks that the menus' letters do not have (they go up to U+00FF), as the plain ones; anything else stays
inline std::string plain(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s.compare(i, 2, "\xE2\x80") || i + 2 >= s.size()) {
            o += s[i];
            continue;
        }
        const unsigned char c = static_cast<unsigned char>(s[i + 2]);
        if (c == 0x98 || c == 0x99 || c == 0x9A || c == 0x9B) o += '\'';
        else if (c == 0x9C || c == 0x9D || c == 0x9E) o += '"';
        else if (c == 0x93 || c == 0x94 || c == 0x95 || c == 0x92) o += '-';
        else if (c == 0xA6) o += "...";
        else if (c != 0x8B) o.append(s, i, 3);
        i += 2;
    }
    return o;
}

}  // namespace rt::vraw
