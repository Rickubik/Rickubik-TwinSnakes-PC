// VR Missions: what its parts share (vr_core.cpp, vr_targets.cpp, vr_menu.cpp, vr_music.cpp, vr_actors.cpp).
#pragma once
#include "vr.h"
#include "vr_data.h"
#include "vr_guest.h"

namespace rt::vr {

enum class Phase : u32 { Idle, Run, Failed, Clear, Wait, Brief, Leave };  // Leave: again, or out, from the pause
enum class Why : u32 { None, Goal, Seen, Fell, Hurt, Time, Rule };  // what ended it

constexpr int kMaxTargets = 96, kMaxPanes = 48, kMaxBeams = 8, kMaxPits = 32, kMaxGlass = 8;

struct TargetNow {
    float at[3];
    u32 prop;
    s32 life, wait, to, speed, yaw, cool;
    bool up, shown, in;
    // one made by a mission's program
    bool made, goes;       // goes: along its route, once it has been told to
    s32 full, back, away;  // its whole life; frames it is away for once destroyed (0: for good), and still is
    u32 name, proc;        // proc: what its end runs
    bool strong;           // its program gave it its life: no blast alone is the end of it
    s32 fuse;              // a bomb that was hit: frames until it goes off
};

// a piece of the room that goes by itself (vr_things.cpp)
constexpr int kMaxPieces = 24;
constexpr s32 kNobody = -1;  // (he who plays)
struct PieceNow {
    u32 prop = 0;
    float v = 0, at[3] = {};  // how far it is open, or turned
    s32 hold = 0, who = kNobody, joint = 0;
    bool on = false, was = false;
};

// a footprint in the snow
constexpr int kMaxPrints = 176, kWalkers = 1 + 8;  // (he who plays, and a program's men)
struct PrintNow {
    float x = 0, z = 0;
    s16 yaw = 0;
    u16 left = 0, whole = 0;  // frames
    bool mirrored = false;
};
struct WalkerNow {
    float x = 0, z = 0, gone = 0;  // where he was, how far he has come since his last step
    bool other = false;
};

// A mission's program as it goes (vr_script.cpp). Blocks are places among the program's words
constexpr int kMaxVars = 96, kMaxDelays = 128, kMaxTraps = 64, kMaxClues = 28, kMaxMen = 8, kMaxViews = 8, kMaxPlaces = 8, kMaxBars = 40, kMaxSets = 24;
struct ScriptNow {
    struct Var {
        u32 id;
        s32 v;
    } var[kMaxVars];
    struct Delay {
        u32 block;  // 0: none
        s32 left, arg[7];
    } delay[kMaxDelays];
    struct Trap {  // someone in a zone of the map
        u32 zone, who, what, block;
        s32 dir, near;  // the way he has to face (-1: any)
        bool again, in;
    } trap[kMaxTraps];
    struct Clue {  // something to look at (or to take)
        u32 name, proc;
        float at[3];
        s32 w, h, ticks, seen;
        bool on, done, take;
    } clue[kMaxClues];
    struct Man {
        u32 name, kind, actor, proc;  // proc: what his end runs
        s32 route, look, trait;       // -b and -k of the disc's
        float place[3];               // where he comes back (his own)
        s32 wait;                     // frames until he does
        s32 again;                    // how many times more he comes back (255: always)
        bool own, move;               // move: he is to be put on his route's first point
        bool gone, ask, out, hide;    // dead and taken away; to come back; kept out of the room; to be taken out of it
        bool told;                    // his new route has not reached him yet
        bool moved, went;             // his program has told him to go on: he runs away, or gets up; and he has gone
        bool posed;                   // in a pose of the disc's: he stays where he is
        float size;                   // of the disc's giant: so many times a man's (0: he is no giant)
        s32 life, stun, fallen;       // the giant's: what is left him; frames he staggers for; since he fell
        s32 way, leg;                 // the way he is on, and the point of it he makes for
        bool solid, goes;             // there to be hit; on the move
        bool hit;                     // something has gone off near her
        float leg0[2], leg1[2];       // the giant's shins: how high each was, and since it last came down
    } man[kMaxMen];
    struct View {  // a camera: at him, from its side and distance, or from one place to another
        bool on, fixed;
        float off[3], eye[3], look[3];
        Box at, from;
    } view[kMaxViews];
    struct Goal {
        bool made, match, stopped, waits, seenMay, moved;  // waits: its program has still to be run before it opens
        char what;                                          // for: s the soldiers, b so many, c mines
        s32 need, count, kind, soon;
        u32 proc;
        float at[3], to[3];
        bool goes;
    } goal;
    struct Cut {
        s32 left;
        float eye[3], look[3];
    } cut;
    float place[kMaxPlaces][3];  // where the dead come back
    s32 places, traps, clues, most, returned;
    s32 backs;   // who has come back since the alert began: `most` at most while it lasts
    bool alert;
    bool comes, begun, setUp, radarOff;
    bool bar[kMaxBars], set[kMaxSets];
    u32 barName[kMaxBars], setProp[kMaxSets];
    float eye[3], look[3];  // the first person view, as last drawn
    u32 seed;
    s32 ticks;
    s32 held;  // the soldier in his arms (-1 none)
};

// What a player of another kind has of his own (vr_powers.cpp)
struct PowersNow {
    s32 rounds = 6, reload = 0, drawn = 0;  // Ocelot's: in the cylinder; frames left of the loading; those his gun stays in his hand
    s32 wait = 0;                           // frames until he can do it again
    struct Bounce {                         // a bullet off a wall, in so many frames
        s32 in = 0, left = 0;
        float at[3] = {}, way[3] = {};
    } bounce[4];
    float will = 600;  // Mantis's
    s32 push = 0;      // frames until what is before him is thrown
    u32 held = 0;      // the man he holds in the air, since when, and where he was
    s32 heldFor = 0;
    float heldAt[3] = {};
    u32 dazed = 0;     // and the one he let go
    s32 dazedFor = 0;
    bool hidden = false, flies = false;
    s32 itemWas = 0, itemHad = -1;                // what he had before he was not to be seen
    float glide = 0, lift = 0, liftFrom = 0;      // how fast he goes; how high he is over where he left the floor
    s32 falls = 0;
};

// All that changes as a mission goes: kept in save states as it is
struct Now {
    Phase phase = Phase::Idle;
    Why why = Why::None;
    s32 stage = 0, variant = 0;  // the mission: what the loaded stage holds
    s32 slot[2] = {}, slotVariant[2] = {};  // what the two stages of stage.dat hold (0 nothing)
    bool left = true;                       // the last stage is over: nobody is in it any more
    bool withFriend = false;                // (Meryl is among the mission's people)
    u32 frames = 0;                         // since the game started
    u32 timer = 0, after = 0, lastTime = 0;  // after: frames since the mission ended (or the briefing began)
    // the briefing's and the ending's window
    s32 layout = -1;
    u32 briefStep = 0, endStep = 0, endRow = 0;
    bool briefOurs = false;  // its window is the port's own (gfx/vr_brief.cpp)
    bool endShown = false;
    u32 pause = 0, pauseRow = 0;  // the mission's pause: 1 on, 2 over once the button is let go
    // the camera
    float lowest = 0;  // the lowest place of the mission: far below it whoever it is has fallen
    float camY = 0, camEye[3] = {}, camAt[3] = {}, camGone = 1;
    s32 padTurn = 2048;  // where the stick's up points (0 +z, 1024 +x)
    u32 camNow = 0;
    // VR MISSION: its stages one after the other
    bool runOn = false, runAll = false;
    u32 runTime = 0;
    // targets, sensors, pits, the goal
    s32 targets = 0, targetsLeft = 0;
    bool targetsIn = false, seenByBeam = false;
    TargetNow target[kMaxTargets] = {};
    s32 paneOf[kMaxPanes] = {}, panes = 0;
    u32 beamProp[kMaxBeams] = {};
    s32 pit[kMaxPits] = {};  // frames since it was stepped on
    float pitTurn[kMaxPits] = {}, pitRate[kMaxPits] = {};
    u32 pitProp[kMaxPits][2] = {};
    u32 goalProp = 0, goalOpen = 2, wallList = 0;
    s32 guardsMost = 0;
    ScriptNow script = {};
    PieceNow piece[kMaxPieces] = {};
    PrintNow print[kMaxPrints] = {};
    WalkerNow walker[kWalkers] = {};
    s32 printNext[2] = {};  // the next one's place: his, the men's
    s32 heard = 0;          // something the soldiers are to hear in the next frame: of the game's kinds, and where
    float heardAt[3] = {};
    // the menu
    u32 menuSeen = 0, menuKey = 0, menuState = 0, wheel = 0, page = 0, pageRow = 0;
    s32 layBack = -1, layUi = -1;
    int menuRow = 0;  // the main menu's row of ours that is chosen (vr_menu.cpp, Row)
    u32 menuAt = 0;   // (for the lab) the row chosen of all of them, from 1
    bool comesBack = false;
    // who plays: chosen in the menu, in each of the two stages, and in the one that is on
    s32 chosen = 0, slotPlayer[2] = {}, player = 0;
    u32 playerActor = 0, ownMotions = 0;  // the first of his own motions' number
    bool playerSet = false;
    u32 padHeld = 0, padPressed = 0, padLast = 0;  // the buttons that are the player's own
    s32 act = 0, actStep = 0;                      // what of his own he is doing (vr_people.cpp)
    u32 blows = 0, stopped = 0;                    // stopped: what the blade has kept from him
    bool bladeOut = false;
    float bladeTip[3] = {};
    int air = 0, airOut = 0;           // in a jump of his own: 1 going up, 2 coming down; the frames left since something ended it
    float airFrom = 0, airFall = 0;    // the height he left the floor at, how fast he comes down
    PowersNow powers = {};
    s32 asked = -1, cry = 0;           // the motion of Snake's the game wants of him; 1 he is hurt, 2 dying
    u32 shots = 0, ricochets = 0;      // (for the test runs)
    // the music
    u32 song = 0, songHandle = 0, songGap = 0, songOld = 0;
    bool titleHushed = false;
    u32 jukebox = 0;  // the song asked for in EXTRA, 0 none
};
extern Now now;
const Mission* mission();  // the one of the stage loaded, null none

// --- vr_core.cpp
int stageHere();  // the mission's stage loaded, 0 none
int roomHere();   // which of the two it is in, -1 none
void fail(Why why);
void curtain(bool on);
void clear();
void lifeIs(int life);  // Snake's, or whoever plays
void loadMission(Guest& g, int stage, int variant);  // the game leaves for it
void loadTitle(Guest& g);
void runCommand(Guest& g, const std::string& cmd);  // (vr_lab.cpp)
void hold(bool on);          // everything in play stands still
int guardsUp();
void menuSound(Guest& g, u32 sound);  // F7 back, F8 cursor, F9 chosen
bool specialMission();
bool paused();
// the 2D layouts (files of kind 0E)
s32 layLoad(Guest& g, u32 name, u32 layer);
bool layBusy(Guest& g, s32 id);
void layPlay(Guest& g, s32 id, u32 clip);
void layFree(Guest& g, s32& id);
u32 keys();  // buttons just pressed: 0x1000 up, 0x4000 down, 0x80 accept, 0x20 back, 0x100000 START
u32 keysHeld();
void put(int x, int y, const std::string& text, u32 color);
std::string clock(u32 frames);

// --- vr_targets.cpp
void targetsStart(Guest& g);
void targetMake(Guest& g, int i, u32 name, u32 proc, int life, bool strong, int speed, int back, bool goes);
void targetsTold(Guest& g, u32 name, u32 what);  // 9a1f go, c39b away for good
void bar(int i, bool in);                         // a barrier of the program's: in the way or not
bool wallOf(int i);                               // the collision has walls of that number
void targetsEnd(Guest& g);
void targetsFrame(Guest& g, bool running);
bool goalReady();
void hostTouched(Ctx& c);  // the game's hit system: a target was touched
void targetsBlast(u32 place, u32 reach, u32 weapon);  // the game is about to make an explosion
void targetBorn(Guest& g, u32 t, int number, const float* at, const float* half);  // one more for its hit system
bool pitFell(const float* p);                         // he is through an open trap door
void propPut(Guest& g, u32 prop, const float* at, int yaw);

// --- vr_things.cpp
void thingsStart(Guest& g);
void thingsFrame(Guest& g, bool running);
void thingTold(u32 name);                       // a door's
u32 bodyOf(u32 actor);                           // a soldier's body (as snake() is Snake's), 0 none
void thingMade(u32 name, int who, int joint);  // who: the soldier's number, kNobody he who plays

// --- vr_script.cpp: a mission's own program
void scriptSetUp(Guest& g);   // its stage has come in
void scriptBegin(Guest& g);   // the briefing has ended
void scriptHold(Guest& g);    // a frame of the briefing
void scriptFrame(Guest& g);   // one in play
void scriptDown(Guest& g, int target);
bool scriptGoalOpen();
const ScriptNow::View* scriptView(u32& which);
int manOf(u32 actor);                        // the soldier it is, -1 none
bool manRests(int i);                        // he does nothing at all
bool manSenseless(int i);                    // he takes no notice of anything
bool manDeaf(int i);                         // and nothing that happens to him is known to anyone (the giant, Meryl)
bool manRuns(int i);                         // he goes along his route at a run
bool manStill(u32 control);                  // that body is one that is not to move
bool manPrints(int i, float* at);            // he is there, and leaves his footprints in the snow: where he is
void manThinks(int i, u32 brain);            // before the game's own decision
bool manPlace(Guest* g, int i, float* to);   // where he comes back: false, the game's own choice

void scriptRuns(Guest& g, u32 proc);         // a procedure of its

void original(Ctx& c, u32 index);            // the game's own function, without looking in again

// --- vr_giant.cpp: the disc's giant, one of a program's soldiers
constexpr int kGiantParts = 0x1000;  // his boxes' number for the hit system
bool giantPut(Ctx& c, u32 index);    // an object takes its place: true, it was his body and is done
bool giantMoves(Ctx& c);             // a body is moved: the same
void giantsFrame(Guest& g);
void giantsBlast(const float* at);
void giantsEnd(Guest& g);
// ... and Meryl, whom he is after: a soldier too for the game, with her body
constexpr u32 kFriend = 0x1158, kGenome = 0x26E012, kMeryl = 0xF13930;
void friendModel(Ctx& c);  // the game makes an object of a model
void friendsFrame(Guest& g);

// --- vr_people.cpp: who plays
enum Player : s32 { kSnakeHimself, kNinja, kOcelot, kMantis };  // (as kOutfitNames, after Snake)
int playerFor(const Mission* q);
void playerStart(Guest& g);     // his stage has come in
void playerMotion(Ctx& c);      // the game sets a motion
void playerModel(Ctx& c);       // it makes an object of a model
void playerControl(Ctx& c, u32 control);  // it is about to move a body
void playerPad();               // the pad has been read
void playerFrame(Guest& g);     // a frame in play
void hostPlayerState(Ctx& c);
// what is there, for a frame: whoever it touches loses that much life, or faints (one of the game's own targets, of the attacking kind)
void blow(Guest& g, const float* at, const float* half, int life, int faint, const float* force);
bool blowOf(u32 target);  // it is one of those, and a deadly one
void hostPlayerAct(Ctx& c);
void hostPlayerDie(Ctx& c);

// --- vr_menu.cpp
bool menuInput(Ctx& c, u32 actor);  // true: the VR menu has the pad (r3 set)
bool menuOpen();                      // it is on the screen
bool menuList();                      // and its list has the keys: all of it is there
// where it is (vr_music.cpp goes by the numbers too), and the layouts of its title with their clips
enum MenuState : u32 { kNone, kLeaving, kLoaded, kOpening, kPress, kInWheel, kChosen, kGone, kClosing, kSelLoaded, kSelOpening, kSelect, kStart, kSelBack };
constexpr u32 kLayBack = 0x5652C1, kLayUi = 0x5652C2;
enum TitleClip : u32 { kScroll = 0x5652D0, kOpen, kPulse, kWheel, kUnwheel, kChoose, kClose, kWheelTurn = 0x5652E0 };
constexpr const char* kPlayerNames[] = {"SOLID SNAKE", "GRAY FOX", "REVOLVER OCELOT", "PSYCHO MANTIS"};  // (as Player)

// --- vr_select.cpp, vr_progress.cpp
void selectTick(Guest& g, u32 key);
void selectShow();
RowState rowState(u32 page, u32 row);         // of the disc's selection pages
std::string rowName(u32 page, u32 row);
int opensAt(u32 page, u32 row);  // a row that is shut: at how much of the whole it opens, -1 by the missions before it
int percentDone();
void titleShow();  // each frame: what the port's own title screen goes by

// --- vr_music.cpp
void musicFrame(Guest& g);

// --- vr_sound.cpp: the PlayStation's sounds that only these missions have
enum Sounds : u32 { kNinjaSounds = 1, kTitleSounds, kRoomSounds, kPlayerSounds, kGiantSounds, kLastSounds, kNinjaRooms };  // the converter's sets (the last: Ocelot's and Mantis's own, from the game's disc)
void contentChanged(const std::string& path, std::vector<u8>& data);  // a file of the content as this version has it (vr_changes.cpp)
void soundsFrom(const std::string& folder);
// the rooms' own, by the disc's numbers: what its actors play them for (winmngr.c, vr.c, vrwindow.c, vrclear.c)
enum RoomSound : u32 { kPitFall = 26, kPageOpens = 177, kPageCloses = 179, kTargetDown = 180, kWindowOpens = 181, kWindowCloses = 182, kGoalOpens = 184, kLastSeconds = 185, kTimeOver = 186, kCounts = 187, kRecord = 195, kIsShut = 218 };
bool sound(u32 set, u32 number, const float* at = nullptr, float volume = 1, bool again = false);  // false: it is not there
bool stageSound(u32 number, const float* at = nullptr, float volume = 1);  // by the number the disc gives it in this stage: some have a set of their own
void soundStop(u32 set, u32 number);

// --- vr_records.cpp: Profile/vr-missions.dat
constexpr u32 kNoTime = ~0u;
constexpr u32 kCounted = 1000000;  // a match's records are how many he brought down: kept as so many less, so that the least is the best
u32 best(int slot, int place = 0);  // in 1/60 s
void recordClear(int slot, u32 time);
int recordSlot(const Mission* q, int slot, int who);  // that player's place for it
u32 recordsChanged();  // grows with each change of them
void recordsWrite();   // to the file at once
int playerKept();  // who plays, as last chosen
void playerKeep(int who);
constexpr int kRunSlot = 230;  // a whole VR MISSION (its stages have 220-229)

// --- vr_stage.cpp: the packs
void stageHolds(int which, int stage);  // the slot's pack: made on a thread of its own at once
void outfitWanted(int who);             // the same for a player's
using Moves = std::shared_ptr<const std::vector<std::vector<u8>>>;
Moves outfitMoves(int who);             // his motion archives, once his pack is made (none: it is Snake's)
u32 readFlags();

// --- vr_lab.cpp: test runs (MGSTT_VR_LAB=1)
bool lab();
void labFrame(Guest& g);
void labTouched(u32 i, u32 how, u32 by, u32 me);
void labBlast(const float* at, u32 reach, u32 weapon);
bool labCamera(const float* him, float* eye, float* at);  // a look at him from nearby
void smokeFrame(bool moves);  // vr_smoke.cpp
void burst(const float* at, const float* half, bool bomb);  // vr_burst.cpp: a target breaks
void burstsFrame(bool moves);
void burstsEnd();
// vr_air.cpp: the wisp from the ground, the sensors' rows of lamps, the glass that takes three rounds
void airStart(Guest& g);
void airFrame(Guest& g, bool moves);
void airEnd(Guest& g);
void glassTouched(int i, bool blast);
void glassBlast(const float* at, float reach);
void glassBorn(Guest& g, int i, const float* at, const float* half);  // vr_targets.cpp: there to be hit
void glassFree(Guest& g, int i);
void bodySeen(bool yes);  // vr_core.cpp: the game draws the player, or does not
// vr_show.cpp: how he comes into a mission and how he leaves it
void showAway();
bool showIn(bool hurry);
bool showOut();
void showEnd();
u32 labPlayer();  // who is to play the next mission, + 1 (0: as it goes)

}  // namespace rt::vr
