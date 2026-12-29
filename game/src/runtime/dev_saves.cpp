// The DEV saves (GAME > DEV SAVES): the card whose files Load Game shows instead of the player's own.
#include "dev_saves.h"

#include <SDL3/SDL_filesystem.h>
#include <zstd.h>

#include <cstdio>
#include <string>

#include "game_id.h"
#include "os.h"
#include "runtime.h"
#include "settings.h"
// A private build input (CMake MGSTT_DEV_SAVES_DIR): saves are not kept in the repository. They were a loose file of the
// program's folder, and the packages of 2.1.11 to 2.1.13 went out without it: built in, no package can miss them.
#if __has_include("dev_saves.inc")
#include "dev_saves.inc"
#define MGSTT_HAS_DEV_SAVES 1
#endif

namespace rt {

const std::vector<uint8_t>& devSavesCard() {
    static const std::vector<uint8_t> card = [] {
        constexpr size_t kMost = 16u << 20;  // (the largest card there was)
        std::vector<uint8_t> image;
        const char* base = SDL_GetBasePath();
        if (const std::string path = std::string(base ? base : "") + "test-saves/" MGSTT_CARD_FILE;
            FILE* f = fopen(path.c_str(), "rb")) {
            image.resize(kMost);
            image.resize(fread(image.data(), 1, image.size(), f));
            if (!feof(f)) image.clear();
            fclose(f);
        }
#if defined(MGSTT_HAS_DEV_SAVES)
        if (image.empty()) {
            const auto size = ZSTD_getFrameContentSize(kDevSaves, sizeof kDevSaves);
            if (size != ZSTD_CONTENTSIZE_ERROR && size != ZSTD_CONTENTSIZE_UNKNOWN && size <= kMost) {
                image.resize(size_t(size));
                if (ZSTD_decompress(image.data(), image.size(), kDevSaves, sizeof kDevSaves) != image.size())
                    image.clear();
            }
        }
#endif
        if (image.empty()) logf("card", "dev saves: this build has none");
        return image;
    }();
    return card;
}
bool devSavesOn() {
    static const bool off = envFlag("MGSTT_DEV_SAVES_OFF");
    return !off && settings::get().devSaves && devSavesHere();
}

}  // namespace rt
