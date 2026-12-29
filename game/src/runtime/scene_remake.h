// The remake's over-the-top cutscene moments with the PlayStation game's own direction (the setting exaggerated_scenes=2).
//
// A cutscene is a demo stream the game picks by its place in demo.dat (cut_trim.h). One made again is a whole stream of
// the same kind: The Twin Snakes' characters, places, faces and hands, with the PlayStation game's cameras, cuts and
// acting, and the sound and captions of what was kept, in their new order. The game's own player plays it, so what the
// scene sets is set as ever, and the switch is read as each scene is picked.
//
// The pack (scenes98.idx, the table; scenes98.bin, the streams: folder scenes-1998 in the mods folder) is made on the
// player's own computer from both games' discs. Its streams stand past the end of demo.dat, the disc's or a mod's
// (file_mods.cpp): no file of the disc is copied or written. The table says what each one stands for, by its place and
// by the checksum of what is there (one stream may stand for the American disc's scene and for the European one): with
// another demo.dat the disc's cutscene plays.
//
// A stream has its captions in the six languages of the discs. The Brazilian Portuguese and the Korean translations
// write theirs over the Spanish and the Japanese ones; so does scenes98.cap, over the bytes as they are read.
//
// What the PlayStation game does to the whole picture (no colour, a colour over it, a trail of the last picture) the
// remake has no effects for: scenes98.pic says when, and the port does it (gfx/gx_scene_picture.cpp).
#pragma once
#include <functional>
#include <string>

#include "ctx.h"

namespace rt {

constexpr const char* kSceneRemakeFolder = "scenes-1998";  // in the mods folder

void sceneRemakeFound(const std::string& folder);  // the pack's folder ("" none), as file_mods.cpp finds it
bool sceneRemakeInstalled();  // there, and good
// the drive's side: demo.dat as the game would have it on that disc (how many sectors, and its bytes). The pack's file
// that goes after it, or "" when nothing in the pack is for it
std::string sceneRemakeMount(int disc, u32 sectors, const std::function<bool(u64 at, u8* to, u32 n)>& read);
// that file's bytes as they were read, with the captions of the translation in use
void sceneRemakeCaptions(u64 at, u8* data, u32 n);

// What the PlayStation game does to the whole picture at one moment of a scene, as its program does it
struct ScenePicture {
    bool grey = false;  // each colour the mean of its three
    int tint = -1;  // a colour over it: 0 half and half, 1 added, 2 taken away, 3 a quarter of it added (-1: none)
    float colour[3] = {};  // (0 to 1)
    int trail =
        -1;  // the last picture over this one: 0 half and half, 1 the same, smaller, 2 larger, 3 a quarter added
    bool sways = false;  // its middle wanders
    bool waits = false;  // (the first four thirtieths of a second: it is kept, not shown yet)
};
bool sceneRemakePicture(u32 stream, u32 clock, ScenePicture& p);  // false: nothing at this moment
bool sceneRemakeHasPicture(u32 stream);  // the pack has any of it for this scene

// The scenes one by one (the setting exaggerated_scenes=3, each one's in scene_modes): their name in the settings file is
// the same whatever the disc, the region and the pack. A scene has up to four streams: its versions (armed or not, Meryl's
// story or Otacon's) or its parts, each at its place in the European demo.dat and in the American (and Japanese) one.
enum SceneMode : int { kSceneVanilla, kSceneReduced, kScenePs1, kSceneCustom };  // (the values of exaggerated_scenes)
struct SceneChoice {
    const char* key;
    const char* title;  // a key of lang.h
    int disc;  // 0 or 1
    const char* parts;  // the cards of the DEMO THEATER it is in (scene_parts.inc)
    struct Piece {
        const char* name;  // as the pack calls it
        u32 european, american;
    } pieces[4];
};
constexpr int kSceneChoices = 12;
extern const SceneChoice kSceneList[kSceneChoices];
bool sceneHas(int scene, int mode);  // there is that way of it here (reduced: a stretch to leave out; 1998: the pack's)
bool sceneFits(int scene);  // its disc has the scenes the pack was made for (true until that disc has been looked at)
std::string sceneSays(u32 stream);  // for the log: what was asked for this scene, what plays, and why if that is not it
int sceneModeOf(int scene);  // as the settings have it now, one of the first three
// The DEMO THEATER's own choice, made on its page: one way for all that is seen there until the game is closed, and the
// settings, the story's, are left as they are. -1: none made, the theater follows the settings
void sceneTheaterChoose(int mode);
int sceneTheaterChoice();
int sceneModeOfStream(u32 stream, const char** piece = nullptr);  // the same, by the stream the game picks

// the stream a scene is picked by, and the one that plays: the scene made again if the setting asks for it, or the same
u32 sceneRemakePick(u32 stream);
// (lab) MGSTT_LAB_DEMO_SWAP=<from>:<to>: what plays each time the game picks <from> - a scene has versions (armed or not,
// Meryl's chapter or Otacon's) that a theater's card alone does not reach
u32 labDemoSwap(u32 stream);

}  // namespace rt
