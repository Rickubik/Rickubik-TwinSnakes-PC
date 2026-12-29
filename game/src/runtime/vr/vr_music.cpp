// VR Missions: the PlayStation game's music. The songs are this game's own kind of stream files, in the mod's folder and on
// the disc as the game sees it (file_mods.cpp). The sound library opens a song by its number (audio/stream/NNNNL and R) at
// the moment it is asked for, so for that moment one song's two entries of the disc's file table point at ours, and are put
// back at once. Which song, as in the disc's scripts: 2 with the briefing, 1 sneaking, 7 the weapon stages, 5 the advanced
// ones (6 while they look for him), 3 failed, 4 done, 8 in the menu.
#include "vr_core.h"

#include "../../../config/addresses.h"
#include "../hle_game_internal.h"

namespace rt::vr {
namespace {

constexpr u32 kHostSong = 54, kMenuSong = 8, kSlots = 64, kSlotSize = 212;
std::vector<Song> s_songs;

struct Slot {
    u32 at;
    u32 handle() const { return rd32(at); }
    u32 number() const { return rd32(at + 196) >> 16; }
    bool used() const { return rd32(at + 208) >> 24 == 1; }
    u32 volume() const { return rd32(at + 204) >> 24; }
};

u32 play(Guest& g, u32 song) {
    if (!song || song > s_songs.size() || !s_songs[song - 1].size[0]) return 0;
    const u32 fst = rd32(addr::kFileTable);
    if (!inRam(fst)) return 0;
    u32 e[2], was[4];
    for (u32 i = 0; i < 2; i++) {
        const s32 n = s32(g.call(A.muEntry, {g.text(i ? "audio/stream/0054R" : "audio/stream/0054L"), 0}));
        if (n < 0) return 0;
        e[i] = fst + 12 * u32(n);
    }
    const Song& s = s_songs[song - 1];
    for (u32 i = 0; i < 2; i++) {
        was[2 * i] = rd32(e[i] + 4), was[2 * i + 1] = rd32(e[i] + 8);
        wr32(e[i] + 4, s.at[i]);
        wr32(e[i] + 8, s.size[i]);
    }
    // number, volume, place, 0, 0, 0, group, 0; flags and flags off on the stack
    const u32 h = g.callWithStack(A.muPlay, {kHostSong, 100, 0, 0, 0, 0, 8, 0}, {0, 0});
    for (u32 i = 0; i < 2; i++) wr32(e[i] + 4, was[2 * i]), wr32(e[i] + 8, was[2 * i + 1]);
    return h;
}

template <class Fn>
void eachSlot(Fn&& fn) {
    for (u32 i = 0; i < kSlots; i++)
        if (const Slot s{A.muSlots + kSlotSize * i}; s.used()) fn(s);
}
// the soundtrack's numbers are below 200
bool isMusic(u32 number) { return number && number < 200; }

// the title's own music is let down to nothing while the VR menu is open, not stopped: it has to be there when he goes back
void titleQuiet(Guest& g, bool quiet) {
    eachSlot([&](const Slot& s) {
        if (isMusic(s.number()) && s.number() != kHostSong && s.handle() != now.songHandle)
            g.call(A.muVol, {s.handle(), quiet ? u32(-904) : g.call(A.muDb, {s.volume()}), 20});
    });
    now.titleHushed = quiet;
}

u32 wanted(int here) {
    if (!here)
        return menuOpen() && now.menuState >= 3 && now.menuState != 7 && now.menuState != 8 && now.menuState != 12
                   ? (now.jukebox && now.jukebox <= s_songs.size() ? now.jukebox : kMenuSong)
                   : 0;
    const Mission* q = mission();
    switch (now.phase) {
    case Phase::Brief: return 2;
    case Phase::Run: {
        const u32 r = record(), alert = r ? rd16(r + kAlertPhase) : 0;
        return q && q->music == 5 ? (alert == 1 || alert == 2 ? 6 : 5) : q ? u32(q->music) : 1;
    }
    case Phase::Failed: return 3;
    case Phase::Clear: return 4;
    default: return 0;
    }
}

}  // namespace

void songsAre(std::vector<Song> songs) { s_songs = std::move(songs); }
std::vector<std::pair<std::string, std::string>> songFiles() {
    std::vector<std::pair<std::string, std::string>> out;
    if (on())
        for (const auto& [l, r] : data()->songs) out.emplace_back(data()->folder + "/" + l, data()->folder + "/" + r);
    return out;
}

void musicFrame(Guest& g) {
    const int here = stageHere();
    const u32 song = wanted(here);
    if (now.songGap) now.songGap--;
    if (song != now.song) {
        if (now.songHandle) g.call(A.muStop, {now.songHandle, song ? 10u : 30u});
        now.songOld = now.songHandle;
        now.songHandle = 0, now.songGap = 0;
        now.song = song;
        if (song) now.songHandle = play(g, song), now.songGap = 60;
    } else if (song && (!here || song < 2 || song > 4) && !now.songGap &&
               (!now.songHandle || !g.call(A.muFind, {now.songHandle}))) {
        now.songHandle = play(g, song),
        now.songGap = 60;  // (stopped with the rest when a stage goes; a second between tries)
    }
    if (here) {
        now.titleHushed = false;
        // the heliport's own music, and whatever its alarm asks for, stays out
        eachSlot([&](const Slot& s) {
            if (isMusic(s.number()) && s.handle() != now.songHandle &&
                !(s.number() == kHostSong && s.handle() == now.songOld))
                g.call(A.muStop, {s.handle(), 0});
        });
    } else if (song && !now.titleHushed) titleQuiet(g, true);
    else if (now.titleHushed && (!menuOpen() || now.menuState == 8)) titleQuiet(g, false);  // (closing)
}

}  // namespace rt::vr
