// The port's own texts in the chosen language (see lang.h). Tables: lang_tables.inc, one row per English
// text with its French, German, Italian, Spanish, Brazilian Portuguese, Japanese and Korean (nullptr: the
// English is shown).
#include "lang.h"

#include <imgui.h>

#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include "../runtime.h"
#include "../settings.h"

namespace rt::lang {
namespace {

struct Row {
    const char* t[8];  // en fr de it es pt-br ja ko
};
#include "lang_tables.inc"
// Keep this object tied to the generated language table in the build recipe.

int column(const std::string& l) {
    for (int i = 0; i < 8; i++)
        if (l == settings::kLanguages[i]) return i;
    return 0;
}

}  // namespace

const char* t(const char* en) {
    if (!en || !*en) return en;
    const int c = column(settings::languageNow());
    if (c == 0) return en;
    static int built = -1;
    static std::unordered_map<std::string_view, const char*> map;
    if (c != built) {
        map.clear();
        for (const Row& r : kRows)
            if (r.t[c] && *r.t[c]) map.emplace(r.t[0], r.t[c]);
        built = c;
    }
    const auto it = map.find(en);
    if (it == map.end()) {  // (MGSTT_LOG_LANG, the lab's: the texts shown in English for want of a row)
        static const bool tell = rt::envGet("MGSTT_LOG_LANG") != nullptr;
        static std::unordered_set<std::string> told;
        if (tell && told.insert(en).second) {
            bool own = false;  // (a text that is already the language's)
            for (const auto& [k, v] : map) own |= !std::string_view(v).compare(en);
            if (!own) logf("lang", "no row: %s", en);
        }
        return en;
    }
    return it->second;
}

void cjkGlyphs(ImFontGlyphRangesBuilder& b) {
    for (const Row& r : kRows)
        for (int c = 6; c < 8; c++)
            if (r.t[c]) b.AddText(r.t[c]);
    // the language names in the Language row
    b.AddText("\346\227\245\346\234\254\350\252\236\355\225\234\352\265\255\354\226\264");
}

}  // namespace rt::lang
