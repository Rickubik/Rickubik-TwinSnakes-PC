// Only for a build that tests the recompiler's register analysis (CMake MGSTT_REGCHECK).
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace rt {
// What a register holds once the analysis says nobody reads it
constexpr uint32_t kRegPoison = 0xDEAD0BADu;
constexpr double kFprPoison = -6.25e+77;

// A register the analysis leaves out of a write-back has to equal its place in the Ctx
template <typename T>
inline void regSame(const T& ctx, const T& local) {
    if (std::memcmp(&ctx, &local, sizeof(T)) != 0) [[unlikely]]
        std::abort();
}
}  // namespace rt
