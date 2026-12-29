// vr_awards.h, the port's own set (vr_awards.inc) and its pictures on their own: no game.
//   vr_awards_test [missions.txt] [pictures.raw]   the converter's own list instead of the one made here; the pictures, one after the other
#include "vr_awards_set.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>

using namespace rt::vraw;
static int done = 0, bad = 0;
static void want(bool ok, const std::string& what) {
    done++;
    if (!ok) bad++, printf("FAIL  %s\n", what.c_str());
}

// the disc's 300, as the converter numbers them
static std::vector<Key> made() {
    std::vector<Key> m;
    const auto put = [&](int stage, int variant, int level, int slot, int weapon, std::uint32_t limit,
                         const char* group = "") { m.push_back({stage, variant, level, slot, weapon, limit, group}); };
    for (int i = 0; i < 15; i++)
        for (int v = 0; v < 4; v++)
            put(1 + i, v, i + 1, (v == 2 ? 0 : v == 0 ? 15 : v == 3 ? 30 : 45) + i, v < 2 ? 3 : 0, v & 1 ? 900 : 0);
    static constexpr int kArms[8] = {3, 9, 18, 17, 8, 6, 4, 7};
    for (int i = 0; i < 40; i++)
        for (int v = 0; v < 2; v++)
            put(16 + i, v, i % 5 + 1, (v ? 140 : 60) + i, kArms[i / 5], v ? 1500 : 0),
                put(56 + i, v, i % 5 + 1, (v ? 180 : 100) + i, kArms[i / 5], v ? 1200 : 0);
    for (int i = 0; i < 10; i++) put(96 + i, 0, i + 1, 220 + i, 0, 0, "VR MISSION");
    int stage = 106;
    static constexpr std::pair<const char*, int> kGroups[] = {{"VARIETY", 13},
                                                              {"PUZZLE", 10},
                                                              {"MYSTERY", 10},
                                                              {"NG SELECTION", 8},
                                                              {"VS. 12 BATTLE", 8},
                                                              {"NINJA", 3},
                                                              {"1 MIN. BATTLE VS. ENEMY", 9},
                                                              {"1 MIN. BATTLE VS. TARGET", 9}};
    for (const auto& [name, n] : kGroups)
        for (int i = 0; i < n; i++, stage++) put(stage, 0, i + 1, 125 + stage, 0, 3600, name);
    return m;
}
static std::vector<Key> readMissions(const char* path) {
    std::vector<Key> m;
    std::ifstream in(path);
    std::string line, word;
    std::set<std::string> had;
    while (std::getline(in, line)) {
        std::istringstream l(line);
        if (!(l >> word)) continue;
        if (word == "mission") {
            had.clear();
            m.push_back({});
            l >> m.back().stage >> m.back().variant;
        } else if (!m.empty() &&
                   (word == "level" || word == "slot" || word == "limit" || word == "weapon" || word == "group") &&
                   had.insert(word).second) {
            Key& k = m.back();
            if (word == "level") l >> k.level;
            else if (word == "slot") l >> k.slot;
            else if (word == "limit") l >> k.limit;
            else if (word == "weapon") l >> k.weapon;
            else std::getline(l >> std::ws, k.group);
        }
    }
    for (Key& k : m)
        while (!k.group.empty() && (k.group.back() == '\r' || k.group.back() == ' ')) k.group.pop_back();
    return m;
}

struct Set {
    std::vector<Rule> rules;
    std::vector<unsigned> numbers;
    Set() {
        std::string wrong;
        for (const Own& o : kOwn) {
            Rule r;
            want(readRule(o.rule, r, wrong) && r.can(), "rule of " + std::to_string(o.n) + ": " + wrong);
            rules.push_back(r), numbers.push_back(o.n);
        }
    }
    std::set<unsigned> had(const Ledger& l, const std::vector<Key>& m) const {
        std::set<unsigned> s;
        for (size_t i = 0; i < rules.size(); i++)
            if (look(rules[i], l, m).had) s.insert(numbers[i]);
        return s;
    }
};
static std::string list(const std::set<unsigned>& s) {
    std::string t;
    for (const unsigned n : s) t += " " + std::to_string(n);
    return t;
}
static Rule rule(const char* text) {
    Rule r;
    std::string wrong;
    want(readRule(text, r, wrong), std::string("a rule: ") + text + ": " + wrong);
    return r;
}

static void theRules() {
    std::string wrong;
    Rule r;
    for (const char* t : {"",
                          "all",
                          "all 0",
                          "all x",
                          "some -3",
                          "some 1 mode=stealth",
                          "some 1 v=",
                          "some 1 v=3-1",
                          "some 1 colour=2",
                          "left 100 1",
                          "left 0 1",
                          "under 0 1",
                          "under 1.2345 1",
                          "run mode=run",
                          "as 4 run",
                          "as run",
                          "some 1 &",
                          "& some 1",
                          "some 1 some 2",
                          "every 3",
                          "all 5 timed=0",
                          "some 1234567890",
                          "as 1 everyone 1",
                          "run-under",
                          "hits 0 1"})
        want(!readRule(t, r, wrong) && !r.can(), std::string("not a rule: ") + t);
    want(readRule("none  the disc's own ranking is not here", r, wrong) && !r.can() &&
             r.why == "the disc's own ranking is not here",
         "none, and why");
    want(rule("under 12.5 1 slot=33").terms[0].mark == 750, "seconds and a half");
    want(rule("run-under 600").terms[0].mark == 36000, "ten minutes");
    const auto two = rule("as 2 some 3 mode=weapon,advanced v=0-1 w=3,9 & run");
    want(two.terms.size() == 2 && two.terms[0].as == 2 && two.terms[0].which.modes == (kWeapon | kAdvanced) &&
             two.terms[1].as == 0 && two.terms[1].kind == Term::Run,
         "two at once");
}

static void theLedger() {
    Ledger l;
    l.add(33, 600, 0), l.add(33, 700, 0);
    want(l.won[33].times == 2 && l.won[33].best == 600 && !l.won[33].better, "a slower time is no record");
    l.add(33, 600, 0);
    want(!l.won[33].better, "nor is the same one");
    l.add(33, 599, 0);
    want(l.won[33].better == 1 && l.won[33].best == 599, "a faster one is");
    l.add(290, 3600, 12), l.add(290, 3600, 12), l.add(290, 3600, 15);
    want(l.won[290].hits == 15 && l.won[290].better == 1, "a battle of one minute: more of them");
    l.got[91000001] = 1798345234;
    Ledger k;
    want(k.read(l.text()) && k.text() == l.text() && k.got.size() == 1, "written and read again");
    want(!k.read("") && !k.read("MGSTT_VR_ACHIEVEMENTS 12\nwon 1 1 1 0 0\n") &&
             !k.read("VR Missions records 2\n1 2 3 4\n") && k.won.empty(),
         "another file is not one");
    want(
        k.read(
            "MGSTT_VR_ACHIEVEMENTS 1\r\nwon 1 1 500 0 0\r\nwon 99999 1 1 0 0\nwon -4 1 1 0 0\nwon 5 0 9 0 0\nnonsense\ngot 0 5\ngot 91000001 7") &&
            k.won.size() == 1 && k.got.size() == 1,
        "what is wrong in one is left out");
    const std::string t = l.text();
    for (size_t i = 0; i < t.size(); i++) k.read(t.substr(0, i));  // (cut anywhere: nothing breaks)
}

static void theAttempt() {
    Attempt a;
    want(!a.clean && !a.wholeRun, "nothing begun: nothing counts");
    a.begins(false);
    want(a.clean && !a.wholeRun, "a mission from its start");
    a.loaded(false, false);
    want(!a.clean, "a save state in the middle of it");
    a.begins(false);
    want(a.clean, "RETRY: from its start again");
    a.loaded(true, false);
    want(a.clean, "a save state of the briefing: all still to be done");
    a.begins(true);
    want(a.clean && a.wholeRun, "a VR MISSION from its first stage");
    a.begins(false);
    want(a.clean && a.wholeRun, "and on to the next one");
    a.loaded(true, false);
    want(a.clean && !a.wholeRun, "a save state of the third one's briefing: that one counts, the whole does not");
    a.begins(false);
    want(!a.wholeRun, "nor does it further on");
    a.loaded(true, true);
    want(a.clean && a.wholeRun, "a save state of the first one's briefing: the whole one again");
    a.loaded(false, true);
    want(!a.clean && !a.wholeRun, "in the middle of the first: neither");
}

static void theSet(const std::vector<Key>& m, const char* which) {
    const Set set;
    const std::string of = std::string(" (") + which + ")";
    want(m.size() == 300, "300 missions" + of);
    std::set<int> slots;
    for (const Key& k : m) slots.insert(k.slot);
    want(slots.size() == 300 && !slots.count(kWholeRun), "each with a record of its own" + of);
    Ledger l;
    want(set.had(l, m).empty(), "nothing won: nothing had" + of);
    for (size_t i = 0; i < set.rules.size(); i++) {
        const Standing s = look(set.rules[i], l, m);
        want(s.here && s.need >= 1 && !s.have, "number " + std::to_string(set.numbers[i]) + " can be had" + of);
        want(!look(set.rules[i], l, {}).had &&
                 (set.rules[i].terms[0].kind == Term::Run || !look(set.rules[i], l, {}).here),
             "without the missions it cannot" + of);
    }
    // One of them alone, for each achievement of "all of these": every one of its missions but one is not enough, and
    // nothing of another's comes along
    for (size_t i = 0; i < set.rules.size(); i++) {
        const Term& t = set.rules[i].terms[0];
        if (t.kind != Term::All) continue;
        std::vector<const Key*> q;
        for (const Key& k : m)
            if (t.which.has(k)) q.push_back(&k);
        want(q.size() == t.many, "number " + std::to_string(set.numbers[i]) + " asks for " + std::to_string(t.many) +
                                     ", there are " + std::to_string(q.size()) + of);
        Ledger a;
        for (size_t j = 0; j + 1 < q.size(); j++) a.add(q[j]->slot, 100000, 0);
        want(!set.had(a, m).count(set.numbers[i]),
             "number " + std::to_string(set.numbers[i]) + ": one mission short" + of);
        a.add(q.back()->slot, 100000, 0);
        const auto had = set.had(a, m);
        want(had.count(set.numbers[i]) == 1, "number " + std::to_string(set.numbers[i]) + ": the last of them" + of);
        for (const unsigned n : had) {  // whatever else is had by then asks for no mission that has not been won
            const Rule& r =
                set.rules[size_t(std::find(set.numbers.begin(), set.numbers.end(), n) - set.numbers.begin())];
            const Standing s = look(r, a, m);
            want(s.have == s.need, "number " + std::to_string(n) + " comes along with all it asks for" + of);
            want(r.terms[0].kind == Term::All || r.terms[0].kind == Term::Some,
                 "number " + std::to_string(n) + " did not come from " + std::to_string(set.numbers[i]) + of);
        }
    }
    // a whole career, in the disc's order, slowly: how many are had after each mission
    Ledger all;
    std::map<unsigned, int> when;
    int n = 0;
    for (const Key& k : m) {
        all.add(k.slot, k.limit ? k.limit - 1 : 3000, 1), n++;
        for (const unsigned a : set.had(all, m)) when.emplace(a, n);
    }
    want(when[1] == 1 && when[2] == 10 && when[3] == 50 && when[4] == 100 && when[5] == 150 && when[6] == 200 &&
             when[7] == 250 && when[8] == 300,
         "so many missions: at the right one" + of);
    std::set<unsigned> left;
    for (const unsigned a : set.numbers)
        if (!when.count(a)) left.insert(a);
    want(left == std::set<unsigned>{61, 62, 81, 82, 83, 84, 91, 92, 93, 94, 95, 96, 97},
         "all 300 won slowly, once, by Snake: what is left is the run, the records, the times and the others:" +
             list(left) + of);
    // the times
    Ledger fast;
    std::vector<const Key*> timed;
    for (const Key& k : m)
        if (k.limit && modeOf(k.stage) <= kAdvanced) timed.push_back(&k);
    want(timed.size() == 110, "110 against time" + of);
    fast.add(timed[0]->slot, timed[0]->limit / 2 + 1, 0);
    want(!set.had(fast, m).count(83), "a frame over half of the time" + of);
    fast.add(timed[0]->slot, timed[0]->limit / 2, 0);
    want(set.had(fast, m).count(83) && set.had(fast, m).count(81), "half of it, and a record beaten" + of);
    for (int i = 1; i < 20; i++)
        want(!set.had(fast, m).count(84), "20 of them" + of), fast.add(timed[size_t(i)]->slot, 60, 0);
    want(set.had(fast, m).count(84) == 1, "and there they are" + of);
    // the whole run
    Ledger run;
    run.add(kWholeRun, 36001, 0);
    want(set.had(run, m) == std::set<unsigned>{61}, "a run in ten minutes and a frame" + of);
    run.add(kWholeRun, 36000, 0);
    want(set.had(run, m) == std::set<unsigned>({61, 62}), "in ten minutes" + of);
    // the others: nothing of theirs is Snake's, nothing of his is theirs
    for (int who = 1; who < kPlayers; who++) {
        Ledger o;
        int k = 0;
        for (const Key& q : m) {
            if (q.forNinja()) continue;
            o.add(q.slot + kEach * who, 1, 99);
            const auto had = set.had(o, m);
            std::set<unsigned> should{unsigned(90 + who)};
            if (++k >= 25) should.insert(unsigned(93 + who));
            if (had != should) {
                want(false, "player " + std::to_string(who) + ", mission " + std::to_string(k) + ":" + list(had) + of);
                break;
            }
        }
        o.add(kWholeRun + kEach * who, 1, 0);
        want(!set.had(o, m).count(61), "his run is not Snake's" + of);
    }
    Ledger four;
    four.add(m[0].slot, 100000, 0), four.add(m[0].slot + 1000, 100000, 0), four.add(m[0].slot + 2000, 100000, 0),
        four.add(m[1].slot + 3000, 100000, 0);
    want(!set.had(four, m).count(97), "the fourth in another mission" + of);
    four.add(m[0].slot + 3000, 100000, 0);
    want(set.had(four, m).count(97) == 1, "all four in the same one" + of);
    const Key* ninja = nullptr;
    for (const Key& k : m)
        if (k.forNinja()) ninja = &k;
    Ledger odd;
    for (int who = 1; who < kPlayers; who++) odd.add(ninja->slot + kEach * who, 1, 0);
    odd.add(ninja->slot, 100000, 0);
    want(set.had(odd, m) == std::set<unsigned>{1}, "the Ninja's own missions are nobody else's" + of);
    // less than the 300 (another disc's, or half a folder): what is not there cannot be had
    std::vector<Key> half(m.begin(), m.begin() + 100);
    Ledger h;
    for (const Key& k : half) h.add(k.slot, 100000, 0);
    want(!set.had(h, half).count(8) && !look(set.rules[7], h, half).here, "all 300 of 100 is not all" + of);
}

static void theWords() {
    std::set<std::string> seen;
    int points = 0;
    for (const Own& o : kOwn) {
        points += o.points;
        for (int l = 0; l < 8; l++) {
            const std::string title = words(o, o.title, l), text = words(o, o.text, l);
            want(!title.empty() && !text.empty() && (title + text).find_first_of("{}") == std::string::npos,
                 "number " + std::to_string(o.n) + " in language " + std::to_string(l));
            want(seen.insert(std::to_string(l) + title).second, "twice the same title: " + title);
        }
    }
    want(points == 1000, "1000 points");
    want(plain("Snake\xE2\x80\x99s \xE2\x80\x9CRun\xE2\x80\x9D \xE2\x80\x93 now\xE2\x80\xA6 \xC3\xA9") ==
             "Snake's \"Run\" - now... \xC3\xA9",
         "marks the letters do not have");
    want(plain("\xE2") == "\xE2" && plain("\xE2\x80") == "\xE2\x80", "cut in the middle");
}

static void theMap() {
    std::vector<std::string> wrong;
    const auto m = readMap(
        "# a remark\n\n101 some 1 slot=0   # and another\n102 none the disc's ranking is not here\r\n103 dance 3\n101 some 2\nx some 1\n104 all 5 mode=weapon v=0 w=3",
        wrong);
    want(m.size() == 3 && m.at(101).terms[0].many == 1 && !m.at(102).can() && m.at(104).can() && wrong.size() == 3,
         "a list of somebody else's");
}

int main(int argc, char** argv) {
    theRules(), theLedger(), theAttempt(), theWords(), theMap();
    theSet(made(), "made here");
    if (argc > 1) theSet(readMissions(argv[1]), "the converter's");
    // the pictures: the two of each are not the same, and no two achievements' that are had are either
    std::set<std::vector<std::uint8_t>> had, not_;
    const auto t = std::chrono::steady_clock::now();
    FILE* f = argc > 2 ? fopen(argv[2], "wb") : nullptr;
    for (const Own& o : kOwn) {
        for (const bool h : {true, false}) {
            const auto p = picture(o, 96, h);
            want(p.size() == 96 * 96 * 4, "its size");
            (h ? had : not_).insert(p);
            if (f) fwrite(p.data(), 1, p.size(), f);
        }
    }
    if (f) fclose(f);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count() /
                      double(2 * std::size(kOwn));
    want(had.size() == std::size(kOwn), "a picture for each: " + std::to_string(had.size()));
    want(not_.size() == std::size(kOwn), "and without its colour too: " + std::to_string(not_.size()));
    printf("%s: %d checks, %d failed (%zu achievements; a picture takes %.2f ms)\n", bad ? "FAILED" : "ok", done, bad,
           std::size(kOwn), ms);
    return bad != 0;
}
