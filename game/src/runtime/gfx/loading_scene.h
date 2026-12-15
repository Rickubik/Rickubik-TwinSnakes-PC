#pragma once
// the loading screen (loading_scene.cpp): the scene (or the sprite scene) at the start
namespace rt::gfx {
void loadingSceneBegin();                      // after Aurora is up: reads loading/*.bin next to the program
bool loadingSceneDraw(float fraction);         // in an ImGui frame; false: no art (reference implementation's bars)
bool loadingSceneActive();
void drawSaveLoadingBar();
void drawStageTransition();  // a loaded save's way into its stage
void loadingSceneFinale(void (*frame)());      // the hold-up and the logo (~2.2 s), frame draws one frame
void loadingSceneEnd();
// back to the main menu from the pause menu (MGSTT_BOOT_TO_TITLE=1; MGSTT_TITLE_RETURN_OLD=1: black)
bool loadingSceneTitleReturn();
void loadingSceneBackToTitle(bool skipping);  // menuDraw, each frame: up while skipping, then fades out and ends
void titleReturnPresent(bool hidden);          // (gx_bridge.cpp) a picture while the skip makes none
}  // namespace rt::gfx
