#ifndef AURORA_DISSOLVE_H
#define AURORA_DISSOLVE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// (our fork) Soft changes of the game's picture. With `keep` on, a copy of the last one sent to the display is kept;
// aurora_dissolve then goes on showing that one for hold_ms (or until aurora_dissolve_release) and lets the game's new
// pictures through over fade_ms. ImGui stays as it is, over both. The time runs with the pictures shown: a stall in the
// middle does not end it. Nothing happens without a kept picture. Any thread.
void aurora_dissolve_keep(bool keep);
void aurora_dissolve(uint32_t hold_ms, uint32_t fade_ms);
void aurora_dissolve_release(void);

#ifdef __cplusplus
}
#endif

#endif
