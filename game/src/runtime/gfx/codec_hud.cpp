#include "codec_hud.h"

#include <aurora/imgui.h>
#include <SDL3/SDL_timer.h>
#include <xxhash.h>
#include <algorithm>
#include <cstdlib>
#include <array>
#include <atomic>
#include <mutex>
#include <vector>

#include "../realtime_codec.h"
#include "../runtime.h"
#include "../settings.h"
#include "screen_area.h"
#include "tex_dump.h"

extern "C" {
#include "../realtime_codec_core.h"
}

namespace rt::gfx {

void subtitlesUpscaleMask(const std::vector<u8>& native, u32 width, u32 height, std::vector<u8>& result);
bool codecGamePicture(std::vector<u8>& out, u32& width, u32& height, u64& serial);  // (gx_bridge.cpp)
void subtitlesCaptionBox(ImDrawList* draw, const float (&x)[4], const float (&y)[4], u8 alpha);  // (subtitles_hd.cpp)

namespace {

constexpr u32 kPortraitW = 104, kPortraitH = 178;
constexpr u32 kCaptionW = 504, kCaptionH = 80;
constexpr u32 kPortraitScale = 4;
constexpr u8 kPortraitOpacity = 235;  // 92%

struct Layer {
    u32 address = 0;
    u64 hash = 0;
    u64 revision = 0;
    std::vector<u8> rgba;
};

struct Scene {
    std::mutex mutex;
    bool active = false;
    std::array<Layer, 2> portraits;
    Layer caption;
    Layer captionHd;
};

struct Texture {
    ImTextureID id = 0;
    u64 revision = 0;
};

Scene& scene() {
    static Scene current;
    return current;
}

// Four samples in the same native frame. The animation clock and frame order stay with the guest.
std::vector<u8> scalePortrait(const std::vector<u8>& source) {
    constexpr u32 w = kPortraitW * kPortraitScale, h = kPortraitH * kPortraitScale;
    std::vector<u8> out(size_t(w) * h * 4);
    for (u32 y = 0; y < h; ++y) {
        const u32 y0 = y / kPortraitScale, y1 = std::min(y0 + 1, kPortraitH - 1);
        const u32 dy = y % kPortraitScale;
        for (u32 x = 0; x < w; ++x) {
            const u32 x0 = x / kPortraitScale, x1 = std::min(x0 + 1, kPortraitW - 1);
            const u32 dx = x % kPortraitScale;
            for (u32 c = 0; c < 4; ++c) {
                const u32 top = source[(y0 * kPortraitW + x0) * 4 + c] * (kPortraitScale - dx) +
                                source[(y0 * kPortraitW + x1) * 4 + c] * dx;
                const u32 bottom = source[(y1 * kPortraitW + x0) * 4 + c] * (kPortraitScale - dx) +
                                   source[(y1 * kPortraitW + x1) * 4 + c] * dx;
                out[(y * w + x) * 4 + c] = u8((top * (kPortraitScale - dy) + bottom * dy + 8) / 16);
            }
        }
    }
    return out;
}

ImTextureID upload(Texture& gpu, const Layer& source, u32 width, u32 height) {
    if (source.rgba.empty()) return 0;
    if (gpu.revision != source.revision) {
        if (!gpu.id) gpu.id = aurora_imgui_add_texture(width, height, source.rgba.data());
        else aurora_imgui_update_texture(gpu.id, width, height, source.rgba.data());
        if (gpu.id) gpu.revision = source.revision;
    }
    return gpu.id;
}

void hide(Layer& layer) {
    layer.address = 0;
    layer.rgba.clear();
}


// --- the card and the words ---------------------------------------------------
// the call's words leave the codec's box: the 512x120 I4 picture
// the game writes them into is cut to its ink, enlarged as our HD subtitles are (Catmull-Rom 4x, settings subtitles 1;
// the game's own pixels with 0) and drawn at the bottom, between the item boxes, in the subtitles' colour (yellow or
// white), box (its opacity) and size (subtitle_scale). Every language: the words are the game's own pixels.
struct LiveWords {
    u64 hash = 0;
    bool hd = false;
    u64 seenAt = 0;  // SDL ticks
    u32 inkW = 0, inkH = 0;  // the ink's box, in the codec's texels (with a texel of margin)
    u32 texW = 0, texH = 0;  // the uploaded picture
    std::vector<u8> rgba;
    u64 revision = 0;
    // (the band between the card and the other
    // side's box) its words, found in the ink: lines by empty rows (an accent or a cedilla joins its line), words by
    // gaps wider than a letter's; drawn again in lines as wide as the band
    struct Word {
        u16 x0, x1, y0, y1;
        u16 line;
        u16 gapBefore;
        s16 drop;
    };  // (gapBefore: its gap in its own line; 0xFFFF first. drop: how far under its line's top the ink begins)
    std::vector<Word> words;
    float lineH = 0, pitch = 0, space = 0, letterGap = 1;
    bool spaced = true;  // (the picture has spaces between its words; Japanese has none)
};
struct LiveCard {
    u64 seenAt = 0;
    int side = 0;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0, stripY = 0, aspect = 16.f / 9.f, inner = 0.17f;
};
LiveWords s_liveWords;
LiveCard s_liveCard;
std::mutex s_liveMutex;
}  // namespace

namespace {
// (top: the picture's row the ink's first one is)
void findWords(const std::vector<u8>& ink, u32 cw, u32 ch, int top, LiveWords& w) {
    w.words.clear();
    const auto on = [&](u32 x, u32 y) { return ink[(size_t(y) * cw + x) * 4 + 3] > 24; };
    struct Run {
        u32 a, b;
    };
    std::vector<Run> rows;
    for (u32 y = 0; y < ch; ++y) {
        bool any = false;
        for (u32 x = 0; x < cw && !any; ++x) any = on(x, y);
        if (!any) continue;
        if (!rows.empty() && rows.back().b + 1 == y) rows.back().b = y;
        else rows.push_back({y, y});
    }
    if (rows.empty()) return;
    // (a run under 45% of the tallest is an accent over its line or a mark under it: joined to the nearer one)
    for (bool joined = true; joined && rows.size() > 1;) {
        joined = false;
        u32 tall = 0;
        for (const Run& r : rows) tall = std::max(tall, r.b - r.a + 1);
        for (size_t i = 0; i < rows.size(); ++i) {
            if ((rows[i].b - rows[i].a + 1) * 100 >= tall * 45) continue;
            const u32 up = i > 0 ? rows[i].a - rows[i - 1].b : ~0u,
                      down = i + 1 < rows.size() ? rows[i + 1].a - rows[i].b : ~0u;
            const size_t j = up <= down ? i - 1 : i + 1;
            rows[j] = {std::min(rows[j].a, rows[i].a), std::max(rows[j].b, rows[i].b)};
            rows.erase(rows.begin() + i);
            joined = true;
            break;
        }
    }
    u32 tall = 0;
    for (const Run& r : rows) tall = std::max(tall, r.b - r.a + 1);
    // every ink column run of every line, and the gaps between them; the words' spaces are the wider kind of gap: the
    // split between the two kinds found per picture (Otsu on the gaps - a fixed width glued the
    // words or cut them into letters: this font's letters stand up to a space's width apart)
    std::vector<std::vector<Run>> lineCols(rows.size());
    std::vector<u32> gaps;
    for (size_t li = 0; li < rows.size(); ++li) {
        const Run r = rows[li];
        auto& cols = lineCols[li];
        for (u32 x = 0; x < cw; ++x) {
            bool any = false;
            for (u32 y = r.a; y <= r.b && !any; ++y) any = on(x, y);
            if (!any) continue;
            if (!cols.empty() && cols.back().b + 1 == x) cols.back().b = x;
            else {
                if (!cols.empty()) gaps.push_back(x - cols.back().b - 1);
                cols.push_back({x, x});
            }
        }
    }
    u32 split = std::max(3u, tall / 4);
    if (gaps.size() >= 4) {
        std::vector<u32> g = gaps;
        std::sort(g.begin(), g.end());
        double best = -1.0;
        u32 at = split;
        for (u32 t = g.front() + 1; t <= g.back(); ++t) {
            double n0 = 0, s0 = 0, n1 = 0, s1 = 0;
            for (const u32 v : g) (v < t ? (n0 += 1, s0 += v) : (n1 += 1, s1 += v));
            if (!n0 || !n1) continue;
            const double m0 = s0 / n0, m1 = s1 / n1, between = n0 * n1 * (m1 - m0) * (m1 - m0);
            if (between > best) best = between, at = t;
        }
        split = std::max(at, std::max(2u, tall / 6));
    }
    std::vector<u32> spaces;
    for (size_t li = 0; li < rows.size(); ++li) {
        const Run r = rows[li];
        std::vector<Run> words;
        std::vector<u16> before;
        for (const Run& c : lineCols[li]) {
            if (!words.empty() && c.a - words.back().b - 1 < split) words.back().b = c.b;
            else {
                if (!words.empty()) spaces.push_back(c.a - words.back().b - 1);
                before.push_back(words.empty() ? u16(0xFFFF) : u16(c.a - words.back().b - 1));
                words.push_back(c);
            }
        }
        for (size_t i = 0; i < words.size(); ++i)
            w.words.push_back({u16(words[i].a), u16(words[i].b + 1), u16(r.a), u16(r.b + 1), u16(li), before[i], 0});
    }
    const auto median = [](std::vector<u32> v, float none) {
        if (v.empty()) return none;
        std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
        return float(v[v.size() / 2]);
    };
    // The size of the words and the place of a line are the font's, not the ink's: measured on the ink alone each caption
    // came in a size of its own, and one of nothing but dots ("...") as big as the band. The game writes its lines at rows
    // 6, 34, 62 of the picture with Latin letters (the ink 23 tall, accents above) and at 12, 48, 84 with Japanese and
    // Korean ones (22). A line of small letters alone does not say which: as the last one that did.
    static bool wide = false;
    const int first = top + int(rows.front().a), last = top + int(rows.back().b);
    if (first <= 9) wide = false;
    else if (rows.size() > 1) wide = top + int(rows[1].a) >= 44;
    else if (last >= 31) wide = true;
    const int begin = wide ? 12 : 6, step = wide ? 36 : 28;
    w.lineH = std::max(float(tall), 22.f);
    w.pitch = float(step);
    w.space = median(spaces, 12.f);
    for (auto& word : w.words) {
        const int y = top + int(word.y0), line = std::max(0, (y - begin + step / 3) / step);
        word.drop = s16(y - begin - line * step);
    }
    std::vector<u32> small;
    for (const u32 g : gaps)
        if (g < split) small.push_back(g);
    w.letterGap = median(small, 1.f);
    // (the language setting is not the words' language - JP's disc wrote English with language=ja; the
    // picture says it: under 6 in 100 of its gaps wide is a script without spaces, its wide gaps punctuation's)
    w.spaced = !(gaps.size() >= 8 && spaces.size() * 100 < gaps.size() * 6);
}
}  // namespace

float codecLiveTextReading() {  // (165 texels of ink a second: some 16 Latin letters, 8 Japanese ones)
    std::lock_guard lock(s_liveMutex);
    float ink = 0.f;
    for (const auto& word : s_liveWords.words) ink += float(word.x1 - word.x0);
    return std::clamp(0.8f + ink / 165.f, 2.f, 8.f);
}
void codecLiveText(const u8* i4, u32 width, u32 height) {
    const u64 hash = XXH64(i4, size_t(width) * height / 2, 0);
    const bool hd = settings::get().subtitles == 1;
    std::lock_guard lock(s_liveMutex);
    auto& w = s_liveWords;
    w.seenAt = SDL_GetTicks();
    if (hash == w.hash && hd == w.hd) return;
    w.hash = hash;
    w.hd = hd;
    std::vector<u8> rgba;
    if (!texdump::decodeRgba(0, width, height, i4, 0, nullptr, 0, rgba)) return;
    u32 minX = width, minY = height, maxX = 0, maxY = 0;
    for (u32 y = 0; y < height; ++y)
        for (u32 x = 0; x < width; ++x)
            if (rgba[(size_t(y) * width + x) * 4 + 3] > 24) {
                minX = std::min(minX, x), maxX = std::max(maxX, x);
                minY = std::min(minY, y), maxY = std::max(maxY, y);
            }
    w.rgba.clear();
    ++w.revision;
    if (minX > maxX) {
        w.inkW = w.inkH = 0;
        return;
    }  // (no words in it: an empty box between lines)
    const u32 cw = maxX - minX + 3, ch = maxY - minY + 3;  // (a transparent texel on each edge: the same filtering)
    std::vector<u8> ink(size_t(cw) * ch * 4, 255);
    for (u32 y = 0; y < ch; ++y)
        for (u32 x = 0; x < cw; ++x) {
            const bool edge = x == 0 || y == 0 || x == cw - 1 || y == ch - 1;
            ink[(size_t(y) * cw + x) * 4 + 3] = edge ? 0 : rgba[(size_t(minY + y - 1) * width + minX + x - 1) * 4 + 3];
        }
    w.inkW = cw, w.inkH = ch;
    findWords(ink, cw, ch, int(minY) - 1, w);
    if (realtimeCodecTracing()) {  // (the lab: where the lines of each language's font stand in the picture)
        std::string rows;
        int line = -1;
        for (const auto& word : w.words)
            if (int(word.line) != line) {
                line = word.line;
                char b[32];
                snprintf(b, sizeof b, " %u-%u", minY + word.y0 - 1, minY + word.y1 - 2);
                rows += b;
            }
        logf("codec", "words: rows%s, line %.0f pitch %.0f space %.0f", rows.c_str(), w.lineH, w.pitch, w.space);
    }
    if (hd) {
        subtitlesUpscaleMask(ink, cw, ch, w.rgba);
        for (size_t i = 0; i + 3 < w.rgba.size(); i += 4) w.rgba[i] = w.rgba[i + 1] = w.rgba[i + 2] = 255;
        w.texW = cw * 4, w.texH = ch * 4;
    } else {
        w.rgba = std::move(ink);
        w.texW = cw, w.texH = ch;
    }
}

struct CenteredBand {
    u64 seenAt = 0;
    float halfWidth = 0.f, top = 0.f, bottom = 0.f;
} s_centeredBand;
void codecCenteredWords(float halfWidth43, float top, float bottom) {
    std::lock_guard lock(s_liveMutex);
    s_centeredBand = {SDL_GetTicks(), halfWidth43, top, bottom};
}
bool codecCenteredWordsShown() {
    std::lock_guard lock(s_liveMutex);
    return SDL_GetTicks() - s_centeredBand.seenAt < 150;
}

void codecLiveCard(int side, float x0, float y0, float x1, float y1, float stripY, float aspect, float inner) {
    std::lock_guard lock(s_liveMutex);
    s_liveCard = {SDL_GetTicks(), side, x0, y0, x1, y1, stripY, aspect, inner};
}

namespace {
// the frame in the window, as our subtitles place it (subtitles_hd.cpp subtitlesDraw)
void liveFrame(const ImVec2 window, float& fx, float& fy, float& fw, float& fh) {
    const auto& settings = settings::get();
    const float aspect = settings::aspectValue(settings.aspect);
    const float displayAspect = std::min(aspect > 0 ? aspect : window.x / window.y, settings::kMaxAspect);
    fw = std::min(window.x, window.y * displayAspect);
    fh = std::min(window.y, window.x / displayAspect);
    fx = (window.x - fw) * 0.5f;
    fy = (window.y - fh) * 0.5f;
}

// (what the phone keeps at the picture's sides, of its width: codecLiveSide)
std::atomic<float> s_liveSide{0.f};

void liveDraw() {
    const ImVec2 window = ImGui::GetIO().DisplaySize;
    if (window.x <= 0 || window.y <= 0) return;
    float fx, fy, fw, fh;
    liveFrame(window, fx, fy, fw, fh);
    const ScreenEdges edges = screenEdges();
    s_liveSide.store(std::max(0.f, std::max(edges.left, edges.right) - fx) / fw);
    const auto& settings = settings::get();
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const u64 now = SDL_GetTicks();
    std::lock_guard lock(s_liveMutex);
    // the card's frame: a thin line of the codec's green around it, brackets on its corners, a line over the strip
    // (lines only: the face and the strip are the game's own draws, under the HUD)
    if (const auto& c = s_liveCard; now - c.seenAt < 150 && c.x1 > c.x0) {
        const float pad = fh * 0.006f;
        const ImVec2 a{fx + c.x0 * fw - pad, fy + c.y0 * fh - pad}, b{fx + c.x1 * fw + pad, fy + c.y1 * fh + pad};
        const ImU32 line = IM_COL32(104, 196, 164, 150), mark = IM_COL32(132, 232, 196, 235);
        const float t = std::max(1.f, fh / 720.f);
        draw->AddRect(a, b, line, 0.f, 0, t);
        const float m = (b.x - a.x) * 0.12f;
        for (const ImVec2 corner : {a, ImVec2{b.x, a.y}, ImVec2{a.x, b.y}, b}) {
            const float sx = corner.x == a.x ? 1.f : -1.f, sy = corner.y == a.y ? 1.f : -1.f;
            draw->AddLine(corner, {corner.x + sx * m, corner.y}, mark, 2.f * t);
            draw->AddLine(corner, {corner.x, corner.y + sy * m}, mark, 2.f * t);
        }
        const float sy = fy + c.stripY * fh;
        draw->AddLine({a.x + pad, sy}, {b.x - pad, sy}, line, t);
    }
    // the words (Show subtitles off: none)
    if (!settings.subtitlesVisible) return;
    static Texture tex;
    static u32 texW = 0, texH = 0;
    auto& w = s_liveWords;
    if (now - w.seenAt > 150 || w.rgba.empty() || !w.inkW) return;
    if (tex.revision != w.revision) {
        if (tex.id && (texW != w.texW || texH != w.texH)) tex = {};  // (another size: a new texture)
        Layer layer;
        layer.rgba = w.rgba;
        layer.revision = w.revision;
        upload(tex, layer, w.texW, w.texH);
        texW = w.texW, texH = w.texH;
    }
    if (!tex.id) return;
    const ImU32 inkColour = settings.subtitleColour ? IM_COL32(243, 215, 121, 255) : IM_COL32(245, 245, 240, 255);
    // Reflow subtitles across the HUD band between the lower card and the weapon box.
    // Use the full available width of that band,
    // as large as the band takes three lines (times subtitle_scale; smaller when more lines need it).
    // MGSTT_CODEC_LIVE_REFLOW=0: the game's own lines, centred at the bottom, as before
    static const bool reflow =
        !rt::envGet("MGSTT_CODEC_LIVE_REFLOW") || atoi(rt::envGet("MGSTT_CODEC_LIVE_REFLOW")) != 0;
    if (reflow && !w.words.empty() && w.lineH > 0) {
        const auto& c = s_liveCard;
        const bool card = c.x1 > c.x0;
        const float inner = !card ? 0.17f : c.inner;  // (the card's inner edge, on the left)
        float rx0 = fx + (inner + 0.012f) * fw, rx1 = fx + (1.f - inner - 0.012f) * fw;
        float ry0 = fy + ((card ? c.y1 : 0.68f) + 0.012f) * fh, ry1 = fy + 0.945f * fh;
        if (const auto& cb = s_centeredBand; now - cb.seenAt < 150) {  // (the centered Codec: under its panel)
            const float w43 = std::min(fw, fh * 4.f / 3.f), cx = fx + fw * 0.5f;
            rx0 = cx - cb.halfWidth * w43 * 0.5f, rx1 = cx + cb.halfWidth * w43 * 0.5f;
            ry0 = fy + cb.top * fh, ry1 = fy + cb.bottom * fh;
        }
        rx1 = std::min(rx1, window.x - edges.right), ry1 = std::min(ry1, window.y - edges.bottom);
        if (rx1 - rx0 > fw * 0.2f && ry1 - ry0 > fh * 0.08f) {
            const float mx = (ry1 - ry0) * 0.10f, my = (ry1 - ry0) * 0.10f;
            const float W = rx1 - rx0 - 2.f * mx, H = ry1 - ry0 - 2.f * my;
            float t =
                H / (2.f * w.pitch + w.lineH) * float(std::clamp(settings.subtitleScale, 50, 200)) / 100.f * uiBoost();
            struct Placed {
                const LiveWords::Word* word;
                float x;
                int line;
            };
            std::vector<Placed> placed;
            std::vector<float> lineW;
            for (int tries = 0; tries < 40; ++tries, t *= 0.95f) {
                placed.clear();
                lineW.assign(1, 0.f);
                bool fits = true;
                for (const auto& word : w.words) {
                    const float ww = float(word.x1 - word.x0) * t;
                    if (ww > W) fits = false;
                    // (inside one of the game's lines a word keeps its own gap - Japanese has no spaces, its
                    // "words" are runs of characters; where two of the game's lines join: a space, or in Japanese a
                    // character's gap: the picture without spaces)
                    const float gap = word.gapBefore != 0xFFFF ? float(word.gapBefore)
                                      : !w.spaced              ? w.letterGap
                                                               : w.space;
                    float x = lineW.back() > 0.f ? lineW.back() + gap * t : 0.f;
                    if (lineW.back() > 0.f && x + ww > W) {
                        lineW.push_back(0.f);
                        x = 0.f;
                    }
                    placed.push_back({&word, x, int(lineW.size()) - 1});
                    lineW.back() = x + ww;
                }
                const float hb = float(lineW.size() - 1) * w.pitch * t + w.lineH * t;
                if (fits && hb <= H) break;
            }
            const float hb = float(lineW.size() - 1) * w.pitch * t + w.lineH * t;
            float widest = 0.f;
            for (const float lw : lineW) widest = std::max(widest, lw);
            const float x0 = rx0 + mx + (W - widest) * 0.5f, y0 = ry0 + my + (H - hb) * 0.5f;
            const float e = (ry1 - ry0) * 0.06f;
            const float bx[] = {rx0, rx0 + e, rx1 - e, rx1}, by[] = {ry0, ry0 + e, ry1 - e, ry1};
            subtitlesCaptionBox(draw, bx, by, u8((255 * settings.subtitleBoxOpacity + 50) / 100));
            const float iw = float(w.inkW), ih = float(w.inkH), sh = std::max(1.f, t * 0.8f);
            for (const Placed& pl : placed) {
                const auto& word = *pl.word;
                // (a texel round each word: its edge's filtering; the gap to the next word is wider)
                const float wx0 = float(word.x0) - 1.f, wx1 = float(word.x1) + 1.f;
                const float wy0 = float(word.y0) - 1.f, wy1 = float(word.y1) + 1.f;
                const float px = x0 + pl.x - t, py = y0 + (float(pl.line) * w.pitch + float(word.drop)) * t - t;
                const ImVec2 a{px, py}, b{px + (wx1 - wx0) * t, py + (wy1 - wy0) * t};
                const ImVec2 uv0{wx0 / iw, wy0 / ih}, uv1{wx1 / iw, wy1 / ih};
                draw->AddImage(tex.id, {a.x + sh, a.y + sh}, {b.x + sh, b.y + sh}, uv0, uv1, IM_COL32(0, 0, 0, 179));
                draw->AddImage(tex.id, a, b, uv0, uv1, inkColour);
            }
            return;
        }
    }
    // a texel of the codec's words as one of our subtitles' (the game's 448 lines), at the subtitles' size
    float texel = fh / 448.f * float(std::clamp(settings.subtitleScale, 50, 200)) / 100.f * uiBoost();
    const float maxW = fw * 0.60f;
    if (w.inkW * texel > maxW) texel = maxW / float(w.inkW);
    const float tw = w.inkW * texel, th = w.inkH * texel;
    const float x0 = fx + (fw - tw) * 0.5f, y1 = fy + fh * 0.925f, y0 = y1 - th;
    const float u = texel;  // (the box's margins in the subtitles' native units: 12 and 7 across, 10 and 5 down)
    const float bx[] = {x0 - 12.f * u, x0 - 7.f * u, x0 + tw + 7.f * u, x0 + tw + 12.f * u};
    const float by[] = {y0 - 10.f * u, y0 - 5.f * u, y1 + 5.f * u, y1 + 10.f * u};
    subtitlesCaptionBox(draw, bx, by, u8((255 * settings.subtitleBoxOpacity + 50) / 100));
    const ImU32 ink = settings.subtitleColour ? IM_COL32(243, 215, 121, 255) : IM_COL32(245, 245, 240, 255);
    const ImVec2 uv0{0.f, 0.f}, uv1{1.f, 1.f};
    draw->AddImage(tex.id, {x0 + .8f * u, y0 + .8f * u}, {x0 + tw + .8f * u, y1 + .8f * u}, uv0, uv1,
                   IM_COL32(0, 0, 0, 179));
    draw->AddImage(tex.id, {x0, y0}, {x0 + tw, y1}, uv0, uv1, ink);
}
}  // namespace

float codecLiveSide() { return s_liveSide.load(); }

bool codecHudPreviewEnabled() {
    // every edition, the choice in the options read in the game (realtimeCodecEnabled)
    static const bool preview = envFlag("MGSTT_CODEC_HUD_PREVIEW");
    return preview || realtimeCodecEnabled();
}

bool& codecHudPreviewVisible() {
    static bool visible = true;
    return visible;
}

void codecHudBegin() {
    if (!codecHudPreviewEnabled()) return;
    auto& s = scene();
    std::lock_guard lock(s.mutex);
    for (auto& portrait : s.portraits) hide(portrait);
    hide(s.caption);
    hide(s.captionHd);
    s.active = true;
}

void codecHudEnd() {  // (also when it was switched off under the call)
    auto& s = scene();
    std::lock_guard lock(s.mutex);
    s.active = false;
}

void codecHudNoteTexture(u32 address, u32 format, u32 width, u32 height, const u8* pixels, u64 hash) {
    const bool portrait = format == 14 && width == kPortraitW && height == kPortraitH;
    const bool caption = format == 0 && width == kCaptionW && height == kCaptionH;
    if (!portrait && !caption) return;

    auto& s = scene();
    std::lock_guard lock(s.mutex);
    if (!s.active) return;
    Layer* layer = &s.caption;
    if (portrait) {
        const auto it = std::ranges::find(s.portraits, address, &Layer::address);
        if (it != s.portraits.end()) layer = &*it;
        else if (s.portraits[0].rgba.empty()) layer = &s.portraits[0];
        else if (s.portraits[1].rgba.empty()) layer = &s.portraits[1];
        else return;  // Preview only; the native speaker must pick the layer when the address changes.
    }
    if (hash == layer->hash && !layer->rgba.empty()) return;

    std::vector<u8> rgba;
    if (!texdump::decodeRgba(format, width, height, pixels, 0, nullptr, 0, rgba)) return;
    layer->rgba = portrait ? scalePortrait(rgba) : std::move(rgba);
    layer->address = address;
    layer->hash = hash;
    ++layer->revision;
    if (caption) {
        subtitlesUpscaleMask(layer->rgba, kCaptionW, kCaptionH, s.captionHd.rgba);
        ++s.captionHd.revision;
    }
}

void codecHudDraw(bool hdSubtitles) {
    if (realtimeCodecHidden()) return;  // (a chase froze the live call: off the screen until it ends)
    if (realtimeCodecHudLayout() ||
        codecCenteredWordsShown()) {  // (the live call's card and words; the native screen is laid out by gx_bridge)
        liveDraw();
        return;
    }
    auto& s = scene();
    std::lock_guard lock(s.mutex);
    if (!s.active) return;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    MgsRtCodecLayout layout{};
    if (!mgs_rtcodec_layout(display.x, display.y, &layout)) return;

    static std::array<Texture, 2> portraits;
    static Texture caption;
    static Texture captionHd;
    auto* draw = ImGui::GetForegroundDrawList();
    // the native codec screen went on under the HUD:
    // its two portraits and its caption, then these two and this caption - four faces, two texts. The HUD view now
    // covers it with the game's own picture from the moment of the call (the codec's background, captured before its
    // screen came), fitted as the game's picture is, so one set of faces and one caption are seen, over the place
    // where Snake stands. MGSTT_CODEC_HUD_COVER=0: as before.
    static const bool cover = !(rt::envGet("MGSTT_CODEC_HUD_COVER") && rt::envGet("MGSTT_CODEC_HUD_COVER")[0] == '0');
    // live: the game's own picture runs behind (gx_bridge codecLayerClip leaves only the native text box)
    const bool live = realtimeCodecHudLayout();
    if (cover && !live) {
        static std::vector<u8> picture;
        static u32 pw = 0, ph = 0;
        static u64 serial = ~0ull;
        static Texture back;
        static u32 backW = 0, backH = 0;
        const u64 before = serial;
        if (codecGamePicture(picture, pw, ph, serial) && pw && ph) {
            Layer layer;
            layer.revision = serial;
            if (serial != before || !back.id) layer.rgba = picture;
            if (!layer.rgba.empty() || back.id) {
                if (!layer.rgba.empty() && (pw != backW || ph != backH)) {
                    back = {};  // (another size: a new texture)
                    backW = pw;
                    backH = ph;
                }
                if (!layer.rgba.empty()) upload(back, layer, pw, ph);
                if (back.id) {
                    // (the guest's picture is shown at the frame's aspect, not its own: as the game's frame sits in
                    // the window - the setting's aspect, the window's own for Window, capped at 48:9)
                    using A = settings::Aspect;
                    const A as = settings::get().aspect;
                    float aspect = as == A::R4_3     ? 4.f / 3.f
                                   : as == A::R16_9  ? 16.f / 9.f
                                   : as == A::R16_10 ? 1.6f
                                   : as == A::R21_9  ? 21.f / 9.f
                                   : as == A::R32_9  ? 32.f / 9.f
                                   : as == A::R48_9  ? 48.f / 9.f
                                                     : display.x / display.y;
                    aspect = std::min(aspect, settings::kMaxAspect);
                    const float w = std::min(display.x, display.y * aspect), h = w / aspect;
                    const float x = (display.x - w) * 0.5f, y = (display.y - h) * 0.5f;
                    // Where no caption image came for the HUD (PT-BR and the other languages drawn with the game's
                    // font) the native text box shows through a hole: its words, in every language, as the game
                    // wrote them. The codec's screen is a 4:3 one centred in the frame; its box is at x 7-93 %,
                    // y 52-86 % of it (1280x720 frame: 229-1050 x 498-736).
                    const auto col = IM_COL32(196, 210, 206, 255);  // (a little dimmed, toward the codec's green)
                    const auto piece = [&](float x0, float y0, float x1, float y1) {
                        if (x1 <= x0 || y1 <= y0) return;
                        draw->AddImage(back.id, ImVec2(x0, y0), ImVec2(x1, y1), ImVec2((x0 - x) / w, (y0 - y) / h),
                                       ImVec2((x1 - x) / w, (y1 - y) / h), col);
                    };
                    if (!s.caption.rgba.empty()) {
                        piece(x, y, x + w, y + h);
                    } else {
                        const float cw = std::min(w, h * 4.f / 3.f), cx = x + (w - cw) * 0.5f;
                        const float hx0 = cx + cw * 0.068f, hx1 = cx + cw * 0.932f;
                        const float hy0 = y + h * 0.518f, hy1 = y + h * 0.862f;
                        piece(x, y, x + w, hy0);
                        piece(x, hy1, x + w, y + h);
                        piece(x, hy0, hx0, hy1);
                        piece(hx1, hy0, x + w, hy1);
                    }
                }
            }
        }
    }
    if (live) return;  // (live: the codec's own pieces, laid out by gx_bridge codecLayerClip - faces, words, meter)
    for (size_t i = 0; i < portraits.size(); ++i) {
        const auto id = upload(portraits[i], s.portraits[i], kPortraitW * kPortraitScale, kPortraitH * kPortraitScale);
        if (!id) continue;
        const auto& box = layout.portrait;
        const float x = i == 0 ? box.x : display.x - box.x - box.w;
        const ImVec2 min(x, box.y), max(x + box.w, box.y + box.h);
        draw->AddImage(id, min, max, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, kPortraitOpacity));
        draw->AddRect(min, max, IM_COL32(115, 176, 156, 178));
    }
    const auto captionId = hdSubtitles ? upload(captionHd, s.captionHd, kCaptionW * 4, kCaptionH * 4)
                                       : upload(caption, s.caption, kCaptionW, kCaptionH);
    if (captionId) {
        const auto& safe = layout.subtitle_safe;
        const float h = std::min(safe.h * (hdSubtitles ? 0.86f : 0.75f), safe.w * kCaptionH / kCaptionW);
        const float w = h * kCaptionW / kCaptionH;
        const float x = safe.x + (safe.w - w) * 0.5f, y = safe.y + (safe.h - h) * 0.5f;
        const ImVec2 min(x, y), max(x + w, y + h);
        if (!hdSubtitles)
            draw->AddRectFilled(ImVec2(x - 10, y - 4), ImVec2(max.x + 10, max.y + 4), IM_COL32(2, 20, 17, 214));
        const auto color = hdSubtitles ? IM_COL32_WHITE : IM_COL32(188, 228, 206, 255);
        draw->AddImage(captionId, min, max, ImVec2(0, 0), ImVec2(1, 1), color);
    }
}

}  // namespace rt::gfx
