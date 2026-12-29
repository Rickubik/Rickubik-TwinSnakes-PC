// VR Missions: reads missions.txt (vr_data.h).
#include "vr_data.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>

namespace rt::vr {
namespace {

std::unique_ptr<Data> s_data;

// one line, a word at a time
class Line {
public:
    explicit Line(const std::string& s) : p_(s.c_str()) {}
    std::string word() {
        while (*p_ == ' ' || *p_ == '\t') p_++;
        const char* a = p_;
        while (*p_ && *p_ != ' ' && *p_ != '\t' && *p_ != '\r') p_++;
        return {a, p_};
    }
    bool more() {
        while (*p_ == ' ' || *p_ == '\t' || *p_ == '\r') p_++;
        return *p_ != 0;
    }
    int num() { return int(strtol(word().c_str(), nullptr, 10)); }
    u32 hex() { return u32(strtoul(word().c_str(), nullptr, 16)); }
    float real() { return strtof(word().c_str(), nullptr); }
    void reals(float* to, int n) {
        for (int i = 0; i < n; i++) to[i] = real();
    }
    Box box() {
        Box b;
        reals(b.lo, 3);
        reals(b.hi, 3);
        return b;
    }

private:
    const char* p_;
};

// The words of a procedure (missions.txt "proc"): ( command ... ), { block }, [ sum ], @hash, $variable, &procedure, %argument,
// -x an option, #n the target or barrier made there, op+ and the like, whole numbers
bool procRead(Line& l, Program& p, u32 name) {
    std::vector<u32> open;
    const auto add = [&](Word::Kind kind, s32 v = 0) {
        Word w;
        w.kind = kind, w.v = v;
        p.words.push_back(w);
    };
    const auto close = [&](Word::Kind of, Word::Kind kind) {
        if (open.empty() || p.words[open.back()].kind != of) return false;
        p.words[open.back()].end = u32(p.words.size());
        open.pop_back();
        add(kind);
        return true;
    };
    if (p.words.empty()) add(Word::Num);
    p.procs[name] = u32(p.words.size());
    open.push_back(u32(p.words.size()));
    add(Word::Block);
    while (l.more()) {
        const std::string w = l.word();
        const auto hex = [&] { return s32(strtoul(w.c_str() + 1, nullptr, 16)); };
        if (w == "(") {
            open.push_back(u32(p.words.size()));
            add(Word::Open, s32(nameCode(l.word().c_str())));
        } else if (w == ")") {
            if (!close(Word::Open, Word::Close)) return false;
        } else if (w == "{") open.push_back(u32(p.words.size())), add(Word::Block);
        else if (w == "}") {
            if (!close(Word::Block, Word::BlockEnd)) return false;
        } else if (w == "[") open.push_back(u32(p.words.size())), add(Word::Sum);
        else if (w == "]") {
            if (!close(Word::Sum, Word::SumEnd)) return false;
        } else if (w[0] == '@') add(Word::Num, hex());
        else if (w[0] == '$') add(Word::Var, hex());
        else if (w[0] == '&') add(Word::Proc, hex());
        else if (w[0] == '%') add(Word::Arg, atoi(w.c_str() + 1));
        else if (w[0] == '#') add(Word::Mark, atoi(w.c_str() + 1));
        else if (w.compare(0, 2, "op") == 0) {
            static const char* const ops[] = {"neg", "!",  "~", "+",  "-", "*", "/", "%",  "==", "!=",
                                              "<",   "<=", ">", ">=", "|", "&", "^", "||", "&&", "="};
            int k = -1;
            for (int i = 0; i < int(std::size(ops)); i++)
                if (w.compare(2, std::string::npos, ops[i]) == 0) k = i;
            if (k < 0) return false;
            add(Word::Op, k);
        } else if (w[0] == '-' && w.size() > 1 && isalpha(u8(w[1]))) add(Word::Opt, w[1]);
        else add(Word::Num, atoi(w.c_str()));
    }
    return close(Word::Block, Word::BlockEnd) && open.empty();
}

std::filesystem::path pathOf(const std::string& s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }

}  // namespace

const Data* data() { return s_data.get(); }

const Mission* Data::find(int stage, int variant) const {
    const Mission* any = nullptr;
    for (const Mission& m : missions) {
        if (m.stage != stage) continue;
        if (m.variant == variant) return &m;
        if (!any) any = &m;
    }
    return any;
}

namespace {
// the main menu's layout with the EXIT row in it, by the name of one of its clips
void keepExitRow(const std::string& folder, std::unique_ptr<Data>& d) {
    for (const PackFile& f : d->files[0]) {
        if (f.id != 0x0E984557) continue;
        std::ifstream menu(pathOf(folder + "/" + f.path), std::ios::binary);
        const std::string b((std::istreambuf_iterator<char>(menu)), std::istreambuf_iterator<char>());
        d->exitRow = b.find(std::string("\x00\x56\x52\xB4", 4)) != std::string::npos;
    }
}
}  // namespace

bool load(const std::string& folder, std::string& error) {
    s_data.reset();
    std::ifstream in(pathOf(folder + "/missions.txt"), std::ios::binary);
    if (!in) return error = "no missions.txt", false;
    auto d = std::make_unique<Data>();
    d->folder = folder;
    Mission* m = nullptr;
    std::string text;
    int line = 0, way = 0;
    const auto wrong = [&](const std::string& what) {
        error = "missions.txt line " + std::to_string(line) + ": " + what;
        return false;
    };
    while (std::getline(in, text)) {
        line++;
        Line l(text);
        const std::string k = l.word();
        if (k.empty() || k[0] == '#') continue;
        if (k == "version") {
            if (l.num() != 1) return wrong("made for another version of the port");
        } else if (k == "song") {
            const std::string a = l.word();
            d->songs.emplace_back(a, l.word());
        } else if (k == "file") {  // file <stage> <id> <add 0/1> <path>
            const int stage = l.num();
            PackFile f;
            f.id = l.hex(), f.add = l.num() != 0, f.path = l.word();
            d->files[stage].push_back(f);
        } else if (k == "page") {  // page <up> <its row> <variant> <where the records are>
            Page p;
            p.up = l.num(), p.upRow = l.num(), p.variant = l.num();
            if (l.more()) p.records = l.num();
            d->pages.push_back(p);
        } else if (k == "row") {
            if (d->pages.empty()) return wrong("a row without its page");
            Page::Row r;
            r.act = l.num(), r.to = l.num();
            d->pages.back().rows.push_back(r);
        } else if (k == "mission") {
            d->missions.emplace_back();
            m = &d->missions.back();
            m->stage = l.num(), m->variant = l.num();
        } else if (!m) return wrong("'" + k + "' before any mission");
        else if (k == "group") {
            while (l.more()) m->group += (m->group.empty() ? "" : " ") + l.word();
        } else if (k == "level") m->level = l.num();
        else if (k == "slot") m->slot = l.num();
        else if (k == "limit") m->limit = u32(l.num());
        else if (k == "rules") m->rules = u32(l.num());
        else if (k == "mines") m->mines = l.num();
        else if (k == "next") m->next = l.num();
        else if (k == "weapon") m->weapon = l.num(), m->ammo = l.num();
        else if (k == "item") m->item = l.num();
        else if (k == "life") m->life = l.num();
        else if (k == "guards") m->guards = l.num();
        else if (k == "music") m->music = l.num();
        else if (k == "goal") {
            l.reals(m->goal, 3);
            if (l.more()) l.reals(m->goalHalf, 3);
        } else if (k == "start") l.reals(m->start, 3), m->dir = l.num();
        else if (k == "kit") {
            Kit t;
            t.slot = l.num(), t.count = l.num();
            m->kit.push_back(t);
        } else if (k == "cam") {
            Camera c;
            l.reals(c.off, 3);
            c.at = l.box(), c.eye = l.box();
            m->cams.push_back(c);
        } else if (k == "camplace") {
            if (m->cams.empty()) return wrong("a place without its camera");
            m->cams.back().where.push_back(l.box());
        } else if (k == "target") {
            Target t;
            l.reals(t.at, 3), l.reals(t.half, 3);
            t.draw = l.real(), t.speed = l.num(), t.turn = l.num(), t.model = l.num(), t.hides = l.num() != 0,
            t.bomb = l.num();
            m->targets.push_back(t);
        } else if (k == "targetpoint") {
            if (m->targets.empty()) return wrong("a point without its target");
            RoutePoint p;
            l.reals(p.at, 3), p.orders = u32(l.num());
            m->targets.back().route.push_back(p);
        } else if (k == "beam") {
            Beam b;
            l.reals(b.at, 3), b.x1 = l.real(), b.up = l.num(), b.ticks = l.num();
            m->beams.push_back(b);
        } else if (k == "pit") {
            Pit t;
            t.at = l.box(), t.ticks = l.num(), t.turned = l.num() != 0;
            m->pits.push_back(t);
        } else if (k == "place") {
            const std::string name = l.word();
            m->places[name].push_back(l.box());
        } else if (k == "route") m->routes.emplace_back();
        else if (k == "routepoint") {
            if (m->routes.empty()) return wrong("a point without its route");
            RoutePoint p;
            l.reals(p.at, 3), p.orders = u32(l.num());
            m->routes.back().push_back(p);
        } else if (k == "thing") {  // thing <kind> <name> [<option letter> <how many> <numbers>]...
            Thing t;
            t.kind = l.hex(), t.name = l.hex();
            while (l.more()) {
                const std::string o = l.word();
                std::vector<int> v(size_t(std::max(0, l.num())));
                for (int& x : v) x = l.num();
                t.o[o[0]] = std::move(v);
            }
            m->things.push_back(std::move(t));
        } else if (k == "piece") {  // piece <kind> <name> <numbers>...
            static constexpr const char* kKinds[] = {"door", "ray", "spot", "held", "blood", "furnace", "prints"};
            const std::string kind = l.word();
            Piece p;
            const auto at = std::find(std::begin(kKinds), std::end(kKinds), kind);
            if (at == std::end(kKinds)) return wrong("'" + kind + "' is not a piece");
            p.kind = Piece::Kind(at - std::begin(kKinds)), p.name = l.hex();
            for (int i = 0; i < 10 && l.more(); i++) l.reals(p.n + i, 1);
            m->pieces.push_back(p);
        } else if (k == "prog")
            m->prog.main = l.hex(), m->prog.begin = l.hex();  // prog <its set-up> <what the briefing's end runs>
        else if (k == "shift") l.reals(m->prog.shift, 3);
        else if (k == "proc") {
            if (const u32 name = l.hex(); !procRead(l, m->prog, name)) return wrong("a program that does not close");
        } else if (k == "var") {
            const u32 v = l.hex();
            m->prog.vars.emplace_back(v, l.num());
        } else if (k == "zone") {
            const u32 z = l.hex();
            m->prog.zones.emplace_back(z, l.box());
        } else if (k == "man") {
            Program::Man t;
            t.name = l.hex(), t.kind = l.hex(), t.route = l.num();
            m->prog.men.push_back(t);
        } else if (k == "set") {
            Program::Set t;
            t.name = l.hex(), l.reals(t.at, 3), t.yaw = l.num();
            m->prog.sets.push_back(t);
        } else if (k == "way") way = l.num(), m->prog.ways[way];
        else if (k == "waypoint") {
            RoutePoint p;
            l.reals(p.at, 3), p.orders = u32(l.num());
            m->prog.ways[way].push_back(p);
        } else return wrong("'" + k + "' is not known");
    }
    if (d->missions.empty()) return error = "missions.txt has no missions", false;
    keepExitRow(folder, d);
    s_data = std::move(d);
    return true;
}

}  // namespace rt::vr
