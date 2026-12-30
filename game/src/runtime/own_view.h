// Whether the picture is Snake's own view, to be looked around in with the stick, the mouse or the gyro. Crawling under
// something the game shows that view by itself, inside a dark ring, and there the stick crawls; with the view's button held
// (Z / RB: bit 0 of his status) it looks around as it does on his feet. (hle_controls.cpp; pure: tests/own-view)
#pragma once

#include <cstdint>

namespace rt {

constexpr uint32_t kViewHeld = 1;  // his status: 06000001 on his feet, 06000023 crawling, 00000022 as he crawls

// first: FirstPersonFlag; status: the word at ViewMode; ring: the crawl view's ring was drawn just now
constexpr bool ownView(uint32_t first, uint32_t status, bool ring) {
    return first == 1 && (!ring || (status & kViewHeld));
}

}  // namespace rt
