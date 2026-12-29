// VR Missions: what each mission is made of, read off the player's PlayStation disc ("VR Missions") by the converter
// (vr-missions/vr/missions.txt, one thing a line). Places are the game's units, as the stage was put there.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "../ctx.h"

namespace rt::vr {

struct Box {
    float lo[3], hi[3];
    bool has(const float* p, float below = 0) const {
        return p[0] >= lo[0] && p[0] <= hi[0] && p[2] >= lo[2] && p[2] <= hi[2] && p[1] >= lo[1] - below &&
               p[1] <= hi[1];
    }
};
// the room's camera: from the point it looks at to the eye, the box each of the two is kept in, and where Snake has to
// be for it to be the one (none: the room's own)
struct Camera {
    float off[3];
    Box at, eye;
    std::vector<Box> where;
};
struct RoutePoint {
    float at[3];
    u32 orders;
};
struct Target {
    float at[3], half[3];
    float draw;  // the model's height from the middle
    int speed;   // units a tick of 1/30 s (-1: its route says it)
    int turn, model;
    bool hides;
    int bomb;  // it goes off so many ticks after it is hit, and takes its neighbours along (0: no bomb)
    std::vector<RoutePoint> route;
};
struct Beam {  // an infrared sensor along x that goes up and down
    float at[3], x1;
    int up, ticks;
};
// a trap door: how many ticks after he steps on it it opens; its two leaves, along x or (turned) along z
struct Pit {
    Box at;
    int ticks = 20;
    bool turned = false;
    float floor() const { return at.lo[1] + 500; }
};
struct Kit {
    int slot, count;  // weapon slot, or item slot + 64
};
// Any other actor of the disc's, by its name there (the hash its scripts call it by), with its options as numbers
struct Thing {
    u32 kind = 0, name = 0;
    std::map<char, std::vector<int>> o;
    int opt(char k, size_t i = 0, int none = 0) const {
        const auto it = o.find(k);
        return it == o.end() || i >= it->second.size() ? none : it->second[i];
    }
    bool has(char k) const { return o.count(k) != 0; }
};

// What of the disc's room moves or shows by itself, a prop of the stage's script each (vr_things.cpp). Its numbers:
// Door: which barrier, place, the way it faces, how far this leaf slides, its pace; Ray and Spot (a light's beam, and
// where it falls): place, the floor's height, pitch, yaw, half the beam's angle, how far it turns, its pace; Furnace: a box
struct Piece {
    enum Kind { Door, Ray, Spot, Held, Blood, Furnace, Prints } kind = Blood;
    u32 name = 0;
    float n[10] = {};
};

// the disc's names, as its scripts keep them: 16 bits of each
constexpr u32 nameCode(const char* s) {
    u32 h = 0;
    for (; *s; s++) h = ((h >> 11 | h << 5) + u8(*s)) & 0xFFFFu;
    return h;
}

// A mission's own program (stages 120 on), as the disc's script has it: what is made when it starts, what each zone,
// delay and death runs (vr_script.cpp). Its words in a row, each opening one with its end.
struct Word {
    enum Kind : u8 { Num, Var, Proc, Arg, Op, Opt, Mark, Open, Close, Block, BlockEnd, Sum, SumEnd };
    Kind kind = Num;
    s32 v = 0;  // Open: the command's name (its hash); Mark: the number of the target or barrier made there
    u32 end = 0;  // Open, Block, Sum: where it closes
};
struct Program {
    struct Man {  // a soldier, in the order the stage's script makes them
        u32 name = 0, kind = 0;
        int route = 0;
    };
    struct Set {  // a piece of the set, a prop of the stage's script (200 + its place here)
        u32 name = 0;
        float at[3] = {};
        int yaw = 0;
    };
    std::vector<Word> words;  // (the first is none)
    std::map<u32, u32> procs;  // by name: where its block opens
    u32 main = 0, begin = 0;
    float shift[3] = {};  // from the disc's places to the stage's
    std::vector<std::pair<u32, s32>> vars;
    std::vector<std::pair<u32, Box>> zones;
    std::vector<Man> men;
    std::vector<Set> sets;
    std::map<int, std::vector<RoutePoint>> ways;  // the routes, by the disc's numbers
};

// what ends a mission and how
enum Rule : u32 {
    kKillAll = 1,  // the enemies are to be killed before the goal opens
    kSeenEnds = 2,  // being seen ends it
    kMines = 4,  // mines to pick up (Mission::mines)
    kNoHurt = 8,  // a soldier hurt ends it
    kTargetsMay = 16  // the targets may be left
};
struct Mission {
    int stage = 0, variant = 0;  // 1-175; the variant: practice, time attack and so on
    int level = 0, slot = -1;  // slot: its record
    std::string group;
    u32 limit = 0;  // in 1/60 s, 0 none
    u32 rules = 0;
    int mines = 0, next = 0;  // next: the stage after it, 0 the last
    int weapon = 0, ammo = 0;  // ammo: rounds (0: as many as he can hold)
    int item = 0, life = 0;  // life: 256 the usual, 0 untouched
    int guards = 0, dir = 0, music = 1;
    float goal[3] = {}, goalHalf[3] = {500, 1000, 500}, start[3] = {};
    std::vector<Camera> cams;
    std::vector<Target> targets;
    std::vector<Beam> beams;
    std::vector<Pit> pits;
    std::vector<Kit> kit;
    std::vector<Thing> things;
    std::vector<Piece> pieces;
    std::map<std::string, std::vector<Box>> places;  // the map's own named places
    std::vector<std::vector<RoutePoint>> routes;
    Program prog;
    bool programmed() const { return !prog.words.empty(); }
};
// A page of the selection screen: what each row does, and the page (and its row) this one came from
struct Page {
    struct Row {
        int act = 0,
            to =
                0;  // act: 0 nothing, 1 the page `to`, 2 back to the title, 3 starts the stage `to`, 4 saves, 5 `to` plays
    };
    std::vector<Row> rows;
    int up = 0, upRow = 0, variant = -1;
    int records = -1;  // how far to the right the records are, in the disc's pixels (-1: none on it)
};
struct PackFile {
    u32 id = 0;
    bool add = false;  // not there: added after the last of its kind
    std::string path;
};
struct Data {
    std::string folder;
    std::vector<Mission> missions;  // by stage, then variant
    std::vector<Page> pages;
    std::map<int, std::vector<PackFile>> files;  // the stage's (0: the title's)
    std::vector<std::pair<std::string, std::string>> songs;  // 1..: left, right
    bool exitRow = false;  // the main menu's layout has EXIT under VR MISSIONS
    const Mission* find(int stage, int variant) const;
    int stages() const { return missions.empty() ? 0 : missions.back().stage; }
};

bool load(const std::string& folder, std::string& error);  // <mod folder>/vr
const Data* data();  // null: no VR Missions

}  // namespace rt::vr
