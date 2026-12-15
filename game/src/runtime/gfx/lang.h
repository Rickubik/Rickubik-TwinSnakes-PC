// The port's own texts in the chosen language. The menus, prompts and notices are
// written in English in the source; t gives the chosen language's text for one (an exact match of the whole
// English text), else the English itself. settings language: en fr de it es pt-br ja ko (settings.h kLanguages).
#pragma once
#include <string>

struct ImFontGlyphRangesBuilder;

namespace rt::lang {

const char* t(const char* en);
inline std::string t(const std::string& en) { return t(en.c_str()); }
// every character the Japanese and Korean texts use (the menu's font atlas merges a CJK font for them)
void cjkGlyphs(ImFontGlyphRangesBuilder& b);

}  // namespace rt::lang
