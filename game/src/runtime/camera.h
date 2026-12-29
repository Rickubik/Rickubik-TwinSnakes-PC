// The camera the player is on, with the camera mod (camera_style.cpp): the game's own, the mod's in the style of the
// options, or over the shoulder. The one place for it: the camera button, the pause menu and the options choose here, and
// the mod's own switch in the game's memory follows (cameraWordTick).
#pragma once

namespace rt {

enum CameraPick : int { kCameraGame, kCameraMod, kCameraShoulder };
int cameraPicked();
// the one after it (step 1) or before it (-1), of those there are: in the style over the shoulder the mod's is that one
int cameraBeside(int camera, int step);
// the picture on the screen is seen from over his shoulder, on that camera or as he aims: as drawn, not as chosen
bool cameraOverShoulder();
const char* cameraPickName(int camera);  // as the pause menu says it, not translated
void cameraPick(int camera, const char* why);  // (why: for the log)

// hle_controls.cpp, every retrace before the controllers are read (hw/hw.cpp): which camera has the picture
void cameraRetrace();
// hle_controls.cpp, every retrace. standIn: the game's own camera has the picture for now (camera_native.h).
// foreign: what is in memory now was not put there from here (a state loaded)
void cameraWordTick(bool standIn, bool foreign);
// why it has it: CameraNative::Why, 0 when nothing does (hle_controls.cpp, whatever the player's camera)
unsigned cameraNativeWhy();
// the level of the camera the game has in use (camera_native.h), -1: none
int cameraLevelNow();
// Snake is in an area he was not in before: the player's camera starts behind him there
void cameraNewArea();
// the picture is on its way from the one camera to the other
bool cameraPassing();
// input.cpp, last of all: the stick held over a change of camera goes on pointing where it did, until it is let go or
// turned well away
void cameraKeepWay(signed char& stickX, signed char& stickY, bool lists);
// the player's camera is one of the mod's, and the game's own stands in for it
bool cameraModLent();
// crawling in third person (crawl_camera.h): the mod's camera goes low behind him, under what is over him: `room` over the
// floor at `ground`. And how far it is clear behind him down there, under 0: not measured
void cameraCrawls(bool on, float ground, float room);
// Snake hanging from an edge by his hands: the player's camera behind him as he takes hold of it, far enough back for the whole of
// him to be seen, and the player's to turn from there on
void cameraHangs(bool on);
float cameraRoomBehind();
// savestate.cpp: a state was loaded
void cameraStateLoaded();

}  // namespace rt
