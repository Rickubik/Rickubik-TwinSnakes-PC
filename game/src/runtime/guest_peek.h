// Guest memory as it is, the pager not asked (hle_controls.cpp).
#pragma once
#include "ctx.h"

namespace rt {
bool guestPeek(u32 a, void* to, u32 bytes);  // false: some of it is not in memory
}  // namespace rt
