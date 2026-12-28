// The game module: the game options, cheats and Ocelot's torture.
#include "hle_game_internal.h"

namespace rt {

// --- The game options kept ----------------------------------------------------------------
// Preserve blood and rumble settings across loads. The game options live in the halfword at
// *(0x7F47D798) + 0xC (0x1 rumble, 0x4/0x20 radar, 0x8 blood, 0x10/0x400 sound, 0x2 language, 0x8000/0x40/0x80/0x200
// the controls), the state every save carries: loading a save put ITS options back over the player's (the heliport
// save: 0x0205 - blood and radar off whatever OPTIONS said). They are kept here.
// What the player sets on the game's Options screen (rumble, radar, blood, the controls: mask 0x82ED; sound and
// language stay the game's) goes to game-options.ini next to settings.ini, and is put back whenever a load or a new
// game brings other bits - never while the Options screen is up. MGSTT_GAME_OPTIONS=0: off.
namespace hle {
constexpr u16 kGameOptMask = 0x82ED;
u32 s_optScreenVi = 0;      // the last retrace the game's Options screen ran (hle_OptionsUpdate)
bool s_optScreenUp = false;
int s_optSaved = -1;        // -1: not read yet, -2: none kept, else the word
bool s_bloodHolding = false;  // (bloodRearm's OFF quarter second: not put back)
bool gameOptionsOn() {
    static const bool on = !rt::envGet("MGSTT_GAME_OPTIONS") || atoi(rt::envGet("MGSTT_GAME_OPTIONS")) != 0;
    return on;
}
std::string gameOptionsFile() {
    const std::string d = mods::userDir();
    return d.empty() ? std::string() : d + "game-options.ini";
}
int gameOptionsKept() {
    if (s_optSaved != -1) return s_optSaved;
    s_optSaved = -2;
    const std::string path = gameOptionsFile();
    if (FILE* f = path.empty() ? nullptr : fopen(path.c_str(), "rb")) {
        char line[128];
        while (fgets(line, sizeof line, f))
            if (unsigned v = 0; sscanf(line, "options_word=0x%x", &v) == 1 && v <= 0xFFFF) s_optSaved = int(v);
        fclose(f);
    }
    if (s_optSaved >= 0)
        logf("options", "game options kept: 0x%04X (rumble %s, blood %s)", s_optSaved, (s_optSaved & 1) ? "on" : "off",
             (s_optSaved & 8) ? "on" : "off");
    return s_optSaved;
}
void gameOptionsKeep(u16 word) {
    const std::string path = gameOptionsFile();
    if (path.empty()) return;
    const std::string tmp = path + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return;
    fprintf(f,
            "# the game options chosen on its Options screen (rumble 0x1, radar 0x4/0x20, blood 0x8, controls "
            "0x8000/0x40/0x80/0x200), put back over a save's\noptions_word=0x%04X\nmask=0x%04X\n",
            word, kGameOptMask);
    const bool ok = fclose(f) == 0;
    std::remove(path.c_str());
    if (ok && std::rename(tmp.c_str(), path.c_str()) == 0) s_optSaved = word;
    logf("options", "game options chosen: 0x%04X %s (rumble %s, blood %s)", word,
         s_optSaved == word ? "kept" : "NOT kept", (word & 1) ? "on" : "off", (word & 8) ? "on" : "off");
}
// the rumble, chosen elsewhere than on the game's Options screen (vr_select.cpp)
bool rumbleChosen() {
    const int kept = gameOptionsKept();
    const u32 rec = gameOptionsRecord();
    return kept >= 0 ? kept & 1 : !rec || (rd16(rec + 0xC) & 1);
}
void rumbleChoose(bool on) {
    const u32 rec = gameOptionsRecord();
    if (!rec) return;
    const u16 word = u16((rd16(rec + 0xC) & ~1u) | (on ? 1u : 0u));
    wr16(rec + 0xC, word);
    gameOptionsKeep(word);
}
u32 gameOptionsRecord() {
    const u32 rec = peekGuest32(0x7F47D798);
    return rec < 0x80000000u || rec >= 0x82000000u || (rec & 3u) ? 0 : rec;  // (VR Missions: 32 MiB)
}
}  // namespace hle

// hle_OptionsUpdate: the Options screen ran this retrace - what the player sets there is theirs
void gameOptionsOnScreen() {
    if (!gameOptionsOn()) return;
    s_optScreenVi = viRetraceCount();
    s_optScreenUp = true;
    const u32 rec = gameOptionsRecord();
    if (!rec) return;
    const u16 word = rd16(rec + 0xC);
    const int kept = gameOptionsKept();
    if (kept < 0 || ((word ^ u16(kept)) & kGameOptMask)) gameOptionsKeep(word);
}

// every retrace: a load or a new game brought other options - the player's put back
void gameOptionsTick() {
    if (!gameOptionsOn() || s_bloodHolding) return;
    if (s_optScreenUp && viRetraceCount() - s_optScreenVi < 20) return;  // (the screen is up: the player's own edits)
    s_optScreenUp = false;
    const int kept = gameOptionsKept();
    const u32 rec = gameOptionsRecord();
    if (kept < 0 || !rec) return;
    const u16 word = rd16(rec + 0xC);
    if (!((word ^ u16(kept)) & kGameOptMask)) return;
    const u16 fixed = u16((word & ~kGameOptMask) | (u16(kept) & kGameOptMask));
    wr16(rec + 0xC, fixed);
    static int said = 0;
    if (said++ < 24)
        logf("options", "game options put back: 0x%04X -> 0x%04X (blood %s, rumble %s)", word, fixed,
             (fixed & 8) ? "on" : "off", (fixed & 1) ? "on" : "off");
}

// the blood rearmed: the game can show BLOOD ON in its
// options and still draw no blood until the option goes OFF and ON once (after a save is loaded, it may drop its
// blood drawing). On entering each area in play (the record the module's data points at from 0x7F47D798: "area..."
// at +0x30 and a real content, "r_...", at +0x20), with BLOOD ON in its options word (+0xC, 0x8) the bit is
// cleared for a quarter of a second and set again - never when the player chose BLOOD OFF; the save is not touched.
void bloodRearm() {
    static std::string lastArea;
    static u32 offAt = 0, offRec = 0;
    s_bloodHolding = offRec != 0;
    const u32 rec = peekGuest32(0x7F47D798);
    if (rec < 0x80000000u || rec >= 0x82000000u || (rec & 3u)) return;  // (VR Missions: 32 MiB)
    if (offRec) {  // (the OFF quarter second: ON again)
        if (viRetraceCount() - offAt < 9) return;
        if (offRec == rec) wr16(rec + 0xC, rd16(rec + 0xC) | 8u);
        logf("blood", "BLOOD ON again (options %04X)", rd16(rec + 0xC));
        offRec = 0;
        s_bloodHolding = false;
        return;
    }
    const u8* area = physPtr((rec + 0x30) & 0x01FFFFFFu, 8);
    const u8* content = physPtr((rec + 0x20) & 0x01FFFFFFu, 8);
    if (!area || !content || memcmp(area, "area", 4) != 0 || content[0] != 'r' || content[1] != '_') return;
    std::string a(reinterpret_cast<const char*>(area), strnlen(reinterpret_cast<const char*>(area), 8));
    a += '/';
    a.append(reinterpret_cast<const char*>(content), strnlen(reinterpret_cast<const char*>(content), 8));
    if (a == lastArea) return;
    lastArea = a;
    const u16 options = rd16(rec + 0xC);
    if (!(options & 8u)) {
        logf("blood", "%s: BLOOD OFF in the options (%04X): left as it is", a.c_str(), options);
        return;
    }
    wr16(rec + 0xC, options & ~8u);
    offAt = viRetraceCount();
    offRec = rec;
    s_bloodHolding = true;
    logf("blood", "%s: BLOOD rearmed (options %04X: OFF for a quarter of a second, then ON)", a.c_str(), options);
}

// Slot A takes a new stage first and slot B follows it a moment later (B: the stage before).
std::string areaText() {
    const std::string a = stageName("StageSlotA"), b = stageName("StageSlotB");
    if (a.empty() && b.empty()) return "no stage loaded";
    const std::string& cur = a.empty() ? b : a;
    const char* k = stageKind(cur);
    std::string s = (a != b && !a.empty() && !b.empty() ? "loading stage " : "stage ") + cur;
    if (*k) s += std::string(" (") + k + ")";
    if (a != b && !a.empty() && !b.empty()) s += " from " + b;
    return s;
}

// For marker and state lines: what the game is doing.
std::string gameStateText() {
    char b[64];
    snprintf(b, sizeof b, "; retrace %u", viRetraceCount());
    return areaText() + b;
}

// The current stage is one the player plays (area*): the MGS2 button layout's play buttons
// (input.cpp), the codec on View (menu.cpp)
bool s_inPlay = false;
bool gameInPlay() { return s_inPlay; }
// the stage now ("area02a"), as gameStateTick last saw it
std::mutex s_stageMutex;
std::string s_stageNow;
std::string currentStage() {
    std::lock_guard lk(s_stageMutex);
    return s_stageNow;
}
// The heliport's night: the area alone - the stage
// record's area "area02a" and Snake's scenario "r_sna" (+0x20) - so cutscenes, the codec and menus over it keep it.
// (MGSTT_NIGHT_AREA=<area>: another area taken for the heliport in tests - the regions' camera and player addresses
// checked where a test can get to)
bool nightArea() {
    static const std::string area = [] {
        const char* e = rt::envGet("MGSTT_NIGHT_AREA");
        return std::string(e && *e && strlen(e) < 8 ? e : "area02a");
    }();
    const u32 a = gameSym("StageSlotA");
    const u8* p = a ? physPtr((a + 0x20) & 0x01FFFFFFu, 0x18) : nullptr;
    return p && !memcmp(p, "r_sna", 6) && !memcmp(p + 0x10, area.c_str(), area.size() + 1);
}
bool s_inScene = false;  // a cutscene or event stage (demo*): the torture cheat works there too
bool s_inTitle = false;  // the title stage (n_*: the title screen and its menus)
bool gameInTitle() { return s_inTitle; }

// The codec: XfbToTexture snapshots the frame on screen as it opens (its background), and it is
// on screen until a frame draws the 3D scene again (it is all 2D; 30 retraces' grace for the
// frames before its first). The MGS2 layout's Menu closes it (input.cpp).
bool s_codec = false;
u32 s_codecAt = 0;
bool codecOpen() {
    if (s_codec &&
        (!s_inPlay || (!realtimeCodecOwnsCall() && viRetraceCount() - s_codecAt > 30 && gfx::frameHadWorld()))) {
        s_codec = false;
        realtimeCodecClosed();
        logf("state", "codec closed");
    }
    // a live call does not cover the game: the camera mod, the quick change, the night
    // sky, the first-person checks... carry on as in play (codecShown still says the codec is up)
    return s_codec && !realtimeCodecLive();
}
// the same, only read (the menu's drawing: the codec's opening transition), no closing check
bool codecShown() { return s_codec; }

// --- cheats -----------------------------------------------------------------------------------
// The game keeps Snake's state in one status record (the area's name at +0x30 - StageSlotA - and
// what the LIFE bar and the O2 gauge show: life +0x11E with its most at +0x120, O2 +0x122 with its
// most at +0x124), and the module's bss points at its arrays per weapon (ammo, and the most each can
// hold; -1: a weapon Snake does not have) and per item. The cheats write the game's own maximums
// back every retrace in play: a hit or a breath underwater takes some, the next retrace fills it
// again. Life is only filled while Snake is alive (0 is the game's death: left alone). Damage is
// taken from Snake's actor (SnakeActorPtr: life +0x5B2, the record shows a copy), so that is filled
// too; so is its grip time (+0x158, counting down while he hangs) and the magazine in hand.
// Dolphin's code list for this game (GGSEA4.ini) names the same places. The stealth suit and the
// bandana (the game's rewards for finishing it) are items 8 and 32: given while the cheat is on.
// Pass the torture (pass_torture): Ocelot's torture (stage area16a, in play) drains Snake's life and
// he dies when it runs out; he passes a round by holding out until it ends. The life it drains is a
// field of the torture's own object (hle_TortureUpdate below): the record and the actor only show
// copies of it there. Here the cheat also keeps the record's life full in cutscene stages.
constexpr u32 kWeaponInHand = 0x128;  // s16, the slot
constexpr u32 kLife = 0x11E, kLifeMax = 0x120, kO2 = 0x122, kO2Max = 0x124, kAmmoInRecord = 0x2D4;
constexpr u32 kActorLife = 0x5B2, kActorGrip = 0x158;
constexpr int kWeapons = 22;  // weapon slots: M9 1, SOCOM 3, ... FAMAS 18, PSG1-T 19, book 21
constexpr int kItemStealth = 8, kItemBandana = 32;
// More of the record (Dolphin's code list names them): the grip level (s16), the alert phase (s16:
// 0 sneaking, 1 alert, 2 evasion, 3 caution; hle_RadarUpdate below), and the figures the
// end-of-game rank counts


// The status record (StageSlotTable's first pointer; that table is in paged module data), found from
// the bss pointer to its weapon array: 0 while the game has none in MEM1.
u32 statusRecord() {
    static const u32 ammoPtr = gameSym("WeaponAmmoPtr");
    const u32 ammo = ammoPtr ? rd32(ammoPtr) : 0;
    return isMem1(ammo) && ammo >= 0x80000000u + kAmmoInRecord ? ammo - kAmmoInRecord : 0;
}

// for realtime_codec.cpp: the record's alert phase (0 sneaking, 1 alert, 2 evasion,
// 3 caution; 0 out of play) and Snake's life (1 out of play)
int gameAlertPhase() {
    const u32 rec = s_inPlay ? statusRecord() : 0;
    return rec ? rd16s(rec + kAlertPhase) : 0;
}
int weaponInHand() {
    const u32 rec = s_inPlay ? statusRecord() : 0;
    return rec ? rd16s(rec + kWeaponInHand) : 0;
}
int snakeLifeNow() {
    const u32 rec = s_inPlay ? statusRecord() : 0;
    return rec ? rd16s(rec + kLife) : 1;
}

void cheatsTick() {
    // MGSTT_TEST_DIE=<seconds> (tests): that long into play Snake's life goes to 0, once (the Game Over)
    if (static const char* die = rt::envGet("MGSTT_TEST_DIE"); die && *die && s_inPlay) {
        static u64 since = 0;
        static bool done = false;
        if (!since) since = SDL_GetTicks();
        static const u32 actorPtr0 = gameSym("SnakeActorPtr");
        const u32 rec0 = statusRecord(), actor0 = actorPtr0 ? rd32(actorPtr0) : 0;
        if (!done && rec0 && SDL_GetTicks() - since >= u64(atoi(die)) * 1000) {
            done = true;
            wr16(rec0 + kLife, 0);
            if (isMem1(actor0) && isMem1(actor0 + 0x600)) wr16(actor0 + kActorLife, 0);
            // (forced with a codec open - live or the original - the Game Over ran over the radio
            // and called a null function, 7F0FB4BC < 7F018220 < 7F0186C0; the original game never gets there.)
            // MGSTT_TEST_DIE_COUNT=0: only the life (the death as the game plays it: Snake's own fall, then the count)
            static const u32 gameOverCount = gameSym("GameOverCount");  // (Europe only so far)
            if (gameOverCount && !(rt::envGet("MGSTT_TEST_DIE_COUNT") && rt::envGet("MGSTT_TEST_DIE_COUNT")[0] == '0'))
                wr32(gameOverCount, 2);
            logf("cheat", "test: Snake's life set to 0");
        }
    }
    const settings::Settings& s = settings::get();
    const bool sceneLife = s.passTorture && s_inScene;  // (outside play: only the torture cheat's life)
    const bool any = s.invincible || s.passTorture || s.infiniteAmmo || s.infiniteO2 || s.infiniteGrip || s.noReload ||
                     s.stealthSuit || s.bandana || s.cheatItems || s.cheatWeapons || s.palKey >= 0 || s.maxGrip ||
                     s.radarAlert || s.rankLowTime || s.rankNoSaves || s.rankNoContinues || s.rank999Kills ||
                     s.rankNoRations;
    if (!(s_inPlay || sceneLife) || !any) return;
    static const u32 ammoPtr = gameSym("WeaponAmmoPtr"), ammoMaxPtr = gameSym("WeaponAmmoMaxPtr");
    if (!ammoPtr || !ammoMaxPtr) return;
    const u32 ammo = rd32(ammoPtr), ammoMax = rd32(ammoMaxPtr);
    // (only while the record is where the game keeps it: MEM1, the bss)
    if (!isMem1(ammo) || !isMem1(ammoMax) || ammo < 0x80000000u + kAmmoInRecord) return;
    const u32 rec = ammo - kAmmoInRecord;
    // MGSTT_GIVE_WEAPON=<slot> (tests, with a cheat on): Snake has that weapon (3: the SOCOM) - the
    // weapon window with something in it
    if (static const char* give = rt::envGet("MGSTT_GIVE_WEAPON"); give && *give) {
        const int w = atoi(give);
        if (w >= 0 && w < kWeapons && rd16s(ammo + 2 * w) < 0) {
            const s16 most = rd16s(ammoMax + 2 * w);
            wr16(ammo + 2 * w, u16(most > 0 ? most : 12));
            logf("cheat", "test: weapon %d given (%d rounds, most %d)", w, rd16s(ammo + 2 * w), most);
        }
    }
    static bool told = false;
    if (!told) {
        told = true;
        logf("cheat", "status record %08X: life %d/%d, O2 %d/%d", rec, rd16s(rec + kLife), rd16s(rec + kLifeMax),
             rd16s(rec + kO2), rd16s(rec + kO2Max));
    }
    static const u32 actorPtr = gameSym("SnakeActorPtr");
    const u32 actor = actorPtr ? rd32(actorPtr) : 0;
    const bool actorOk = isMem1(actor) && isMem1(actor + 0x600);
    // MGSTT_CHEAT_LOG=1: life (record, actor), O2, grip and the magazine whenever one changes, before
    // the cheats write (what the game did since the last retrace)
    if (static const bool log = envFlag("MGSTT_CHEAT_LOG"); log) {
        static s16 last[5] = {};
        static const u32 rounds = gameSym("MagazineRounds");
        const s16 now[5] = {rd16s(rec + kLife), actorOk ? rd16s(actor + kActorLife) : s16(-999), rd16s(rec + kO2),
                            actorOk ? rd16s(actor + kActorGrip) : s16(-999), rounds ? rd16s(rounds) : s16(-999)};
        if (memcmp(now, last, sizeof now)) {
            memcpy(last, now, sizeof now);
            logf("cheat", "life %d (actor %d) of %d, O2 %d, grip %d, magazine %d", now[0], now[1],
                 rd16s(rec + kLifeMax), now[2], now[3], now[4]);
        }
    }
    if (s.invincible || s.passTorture) {
        const s16 life = rd16s(rec + kLife), most = rd16s(rec + kLifeMax);
        if (life > 0 && most > 0 && life < most) {
            wr16(rec + kLife, u16(most));
            if (!s_inPlay) {  // (the torture cheat in a cutscene or event stage: once a stage)
                static std::string told;
                const std::string stage = stageName("StageSlotA");
                if (stage != told) {
                    told = stage;
                    logf("cheat", "pass the torture: Snake's life filled in stage %s (%d of %d)", stage.c_str(), life,
                         most);
                }
            }
        }
        // (the actor only in play: in a cutscene stage the pointer may still name a removed actor)
        if (s_inPlay && actorOk && most > 0) {
            const s16 a = rd16s(actor + kActorLife);
            if (a > 0 && a < most) wr16(actor + kActorLife, u16(most));
        }
    }
    if (!s_inPlay) return;  // (the rest only in play)
    if (s.infiniteO2) {
        const s16 o2 = rd16s(rec + kO2), most = rd16s(rec + kO2Max);
        if (o2 >= 0 && most > 0 && o2 < most) wr16(rec + kO2, u16(most));
    }
    if (s.infiniteAmmo)
        for (int w = 0; w < kWeapons; w++) {
            const s16 have = rd16s(ammo + 2 * w), most = rd16s(ammoMax + 2 * w);
            if (have >= 0 && most >= 2 && have < most) wr16(ammo + 2 * w, u16(most));
        }
    // Grip: the time left while hanging counts down from the grip level's (1800, 3600 or 5400
    // retraces); it is held where it was when it starts to fall.
    if (s.infiniteGrip && actorOk) {
        static u32 lastActor = 0;
        static s16 held = 0;
        const s16 g = rd16s(actor + kActorGrip);
        if (actor != lastActor || g <= 0 || g > 5400) held = 0;
        lastActor = actor;
        if (g > 0 && g <= 5400) {
            if (held > g) wr16(actor + kActorGrip, u16(held));
            else held = g;
        }
    }
    if (s.noReload) {
        static const u32 size = gameSym("MagazineSize"), rounds = gameSym("MagazineRounds");
        const s16 n = size ? rd16s(size) : 0, left = rounds ? rd16s(rounds) : 0;
        if (n > 0 && n <= 200 && left >= 0 && left < n) wr16(rounds, u16(n));
    }
    static const u32 itemsPtr = gameSym("ItemCountPtr");
    const u32 items = itemsPtr ? rd32(itemsPtr) : 0;
    if (isMem1(items) && items == rec + 0x364) {  // (the item array right after the weapons')
        if (s.stealthSuit && rd16s(items + 2 * kItemStealth) < 1) wr16(items + 2 * kItemStealth, 1);
        if (s.bandana && rd16s(items + 2 * kItemBandana) < 1) wr16(items + 2 * kItemBandana, 1);
        // Dolphin's codes (cheat_list.h): items kept at least at their count, the PAL key's form held
        for (size_t i = 0; i < std::size(cheats::kItems); i++)
            if (s.cheatItems >> i & 1) {
                const auto& g = cheats::kItems[i];
                if (rd16s(items + 2 * g.slot) < g.amount) wr16(items + 2 * g.slot, u16(g.amount));
            }
        if (s.palKey >= 0 && s.palKey <= 3 && rd16s(items + 2 * cheats::kItemPalKey) != s.palKey)
            wr16(items + 2 * cheats::kItemPalKey, u16(s.palKey));
    }
    // weapons given, their ammo kept at the most the game allows (the codes' own numbers where it has none)
    for (size_t i = 0; i < std::size(cheats::kWeapons); i++)
        if (s.cheatWeapons >> i & 1) {
            const auto& g = cheats::kWeapons[i];
            const s16 most = rd16s(ammoMax + 2 * g.slot), want = most > 1 ? most : s16(g.amount);
            if (rd16s(ammo + 2 * g.slot) < want) wr16(ammo + 2 * g.slot, u16(want));
        }
    // The grip level (the pull-ups, up to 300). (The radar in alert mode: hle_RadarUpdate.)
    if (s.maxGrip && rd16s(rec + kGripLevel) < 300) wr16(rec + kGripLevel, 300);
    // the end-of-game rank's figures (the codes' values): total time 160 retraces, saves 0,
    // continues 0, kills 999, rations used 0
    if (s.rankLowTime && rd32(rec + kGameTime) != 160) wr32(rec + kGameTime, 160);
    if (s.rankNoSaves && rd16(rec + kSaves) != 0) wr16(rec + kSaves, 0);
    if (s.rankNoContinues && rd16(rec + kContinues) != 0) wr16(rec + kContinues, 0);
    if (s.rank999Kills && rd16(rec + kKills) != 999) wr16(rec + kKills, 999);
    if (s.rankNoRations && rd16(rec + kRationsUsed) != 0) wr16(rec + kRationsUsed, 0);
}

// --- Ocelot's torture ----------------------------------------------------------------------------
// TortureUpdate (7F0A41E4; r3 the torture's object, every frame of it) copies the object's life
// (+0x5F2) into the status record's life (7F0A43C4), and the LIFE gauge and Snake's actor copy that:
// the cheats' writes to the record and the actor were undone every frame and the counter ran down
// to the end (100 -> 92 -> ... -> -45 with pass_torture on). With the
// cheat on, the field is filled before and after each update while Snake is alive: verified on the
// user's state with that field held full from outside - the rounds end ("Oh, we're not finished
// yet", then "You're a strong man ... that's enough for now") with no button pressed.
constexpr u32 kTortureLife = 0x5F2;
void hle_TortureUpdate(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("TortureUpdate"));
    if (!orig) fatal("hle_TortureUpdate: TortureUpdate is not hooked at its symbols.txt address");
    const u32 obj = c.r[3];
    const bool on = settings::get().passTorture && isMem1(obj) && isMem1(obj + kTortureLife + 2);
    const u32 rec = on ? statusRecord() : 0;
    const s16 most = rec ? rd16s(rec + kLifeMax) : 0;
    const auto fill = [&] {
        const s16 life = rd16s(obj + kTortureLife);
        if (life > 0 && life < most) wr16(obj + kTortureLife, u16(most));
    };
    static u32 s_logged = 0;
    if (most > 0 && obj != s_logged) {
        s_logged = obj;
        logf("cheat", "pass the torture: the torture's life (object %08X) kept at %d", obj, most);
    }
    if (most > 0) fill();
    orig(c);
    if (most > 0) fill();
}

}  // namespace rt
