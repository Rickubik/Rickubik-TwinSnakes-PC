// The runtime's reads of the environment (common/environment.h).
#include "../common/environment.h"

#include <algorithm>
#include <cstdint>
#include <iterator>

#include "runtime.h"

namespace rt {

const char* envGet(const char* name) { return environment::get(name); }

// Read on hot paths (a diagnostic asked it on every texture load, MGSTT_HUD_ATLAS_TRACE): getenv walks the whole
// environment, and a test's long one (many MGSTT_ keys) made the heliport 26 fps instead of 59 (profiled:
// strchr/strnicmp). Each thread keeps the answers by the name's address (literals); the names the program rewrites while
// it runs are still read each time. MGSTT_ENV_CACHE=0: every call reads the environment again.
bool envFlag(const char* name) {
    static const bool cacheOn = [] {
        const char* v = envGet("MGSTT_ENV_CACHE");
        return !v || atoi(v) != 0;
    }();
    if (!cacheOn) return environment::on(name);

    // Stable call-site addresses, bounded probing, and the original 512-entry limit.
    struct Entry {
        const char* name = nullptr;
        signed char value = 0;  // -1 means a live setting
    };
    struct Cache {
        Entry slots[1024]{};
        unsigned count = 0;
    };
    thread_local Cache cache;
    auto key = reinterpret_cast<std::uintptr_t>(name);
    key ^= key >> 10;
    key ^= key >> 20;
    unsigned slot = static_cast<unsigned>(key) & 1023u;
    while (const auto* stored = cache.slots[slot].name) {
        const auto& entry = cache.slots[slot];
        if (stored == name) return entry.value < 0 ? environment::on(name) : entry.value != 0;
        slot = (slot + 1u) & 1023u;
    }

    const bool value = environment::on(name);
    if (cache.count == 512) return value;
    static constexpr const char* live[] = {"MGSTT_LAUNCHER", "MGSTT_BOOT_TO_TITLE", "MGSTT_RELAUNCHED",
                                           "MGSTT_RESTART_TEST", "MGSTT_CPU_GOVERNOR_RESTORE"};
    const bool refresh =
        std::any_of(std::begin(live), std::end(live), [name](const char* flag) { return strcmp(name, flag) == 0; });
    cache.slots[slot] = {name, static_cast<signed char>(refresh ? -1 : value ? 1 : 0)};
    ++cache.count;
    return value;
}

}  // namespace rt
