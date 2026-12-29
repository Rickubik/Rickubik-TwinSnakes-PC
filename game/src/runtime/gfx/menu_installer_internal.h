// What the installer (menu_installer.cpp) and the pages for MODS, touch, the wheel, the directions (menu_page_mods.cpp) and
// CONTROLS (menu_page_controls.cpp) share.
#pragma once
#include "art_pack.h"
#include "menu_internal.h"
#include "../cover.h"
#include "../dpad_keys.h"
#include "../weapon_wheel.h"

namespace rt::gfx {
namespace menu_impl {
bool touchScreen();
void pageTouch();

}  // namespace menu_impl
}  // namespace rt::gfx
