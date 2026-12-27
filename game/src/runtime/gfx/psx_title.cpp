// The PSX title screen (the M2
// title compositor; the English texts, the ribbon by blocks, the copyright line).
//
// With the PSX title mod on (mods/ps1-title: tsn_m2.bin, the PlayStation title's art redrawn in HD, and
// locale_en.bin, its English texts), the title screen - from PRESS START to the menu - is the PlayStation one: the
// moving grid and its echoes, Snake's face and his eyes blinking, TWIN SNAKES drawn and its ribbon waving, the logo,
// the copyright and the PRESS START prompt, the halo when START is pressed and the zoom out; the return from the menu
// (B) zooms it back in. Only the art and its tables are read from the pack: its script (TSN2 bytecode) is never run.
// The game's own title runs underneath as it is - its clocks, input, sounds, menus - and is only covered while it is
// on screen: hle_game.cpp reads its actor (+0x34 initialized, +0x280 its state: 2-4 the PRESS START screen, 4 START
// pressed; +0x48C its state's ticks) at each update and when it is freed. Its art clock (50 Hz, from when the screen
// shows, 290 ticks in: after the game's own snakes and scan) is this port's. Drawn at 1920x1080, 16:9,
// in the middle of the window, over the game and under this port's windows, with the blend modes its art needs
// (premultiplied, additive, screen: aurora_imgui_blend_callback). Texts: PT-BR the pack's own, else English.
#include "../os.h"
#include "../file_mods.h"
#include "../runtime.h"
#include "../settings.h"

#include <aurora/imgui.h>
#include <imgui.h>

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace rt::gfx {
namespace {

enum {
    NT = 28,
    NQ = 19,
    NL = 11,
    PACK_BYTES = 21364608,
    BLOB = 53408,
    TEXTURE_BYTES = 8872704,
    STREAM_BYTES = 2985984,
    TEX_OFF = 37104,
    QUAD_OFF = 37664,
    LAY_OFF = 38424,
    PAR_OFF = 38600,
    TRANS_OFF = 2116,
    ROW_OFF = 8212
};
enum { LOGO, OUTLINE, SHADOW, TWIN, SNAKE, EYES, RIGHTS, PROMPT, HALO0, HALO1, HALO2 };
enum { PREMULT = AURORA_IMGUI_BLEND_PREMULTIPLIED, ADD = AURORA_IMGUI_BLEND_ADD, SCREEN = AURORA_IMGUI_BLEND_SCREEN };

u32 be32(const u8* p) { return (u32(p[0]) << 24) | (u32(p[1]) << 16) | (u32(p[2]) << 8) | p[3]; }
unsigned be16(const u8* p) { return (unsigned(p[0]) << 8) | p[1]; }
int bei32(const u8* p) { return int(be32(p)); }
float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
float smooth(float a, float b, float v) {
    const float x = clampf((v - a) / (b - a), 0, 1);
    return x * x * x * (x * (x * 6 - 15) + 10);
}
u8 byteOf(float x) { return u8(clampf(x, 0, 1) * 255 + 0.5f); }

struct Tex {
    int w = 0, h = 0, fmt = 0;
    u32 offset = 0, bytes = 0;
    std::vector<u8> rgba;
    ImTextureID gpu = 0, gray = 0;
};
struct Quad {
    int v[10];
};
struct Layer {
    int first, count, flags;
};
struct Box {
    int x = 0, y = 0, w = 0, h = 0;
};

// the art: read and decoded on a thread of its own, then the draw thread's
struct Pack {
    std::vector<u8> pack;
    Tex tex[NT];
    Quad q[NQ];
    Layer l[NL];
    int par[26];
    Tex en[5];  // the English texts (textures 23-27's)
    std::vector<u8> eyePixels;
    ImTextureID eye = 0;
    ImTextureID eyeGray = 0;  // the eyes' grey copy: Snake in the palette's hue
    std::vector<u8> eyeGrayPixels;
    float snakeBase[3] = {1, 0, 0};  // Snake's own colour (his art is one red): its chroma, red 1
    bool snakeGray = false;
    float blink = -1;
    ImTextureID rib[4] = {};
    std::vector<u8> ribPixels[4];
    u32 ribFrame = 0, ribLast = 0, ribAcc = 0;
    bool ribOn = false, haveRib = false, ribInc = false, uploaded = false;
    std::vector<u8> ribDirty[4], ribMark;  // the 4x4 blocks the stream rewrote, the base pixels they reach
    int ribXlo[1024], ribXhi[1024], ribYlo[1024], ribYhi[1024];
};
std::unique_ptr<Pack> s_pack;
std::atomic<int> s_load{0};  // 0 not yet, 1 reading, 2 ready, 3 failed

std::filesystem::path modDir() {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(filemods::modsDir().c_str()))) /
           "ps1-title";
}

bool readFile(const std::filesystem::path& file, std::vector<u8>& out) {
    FILE* fp = os::openFile(file, "rb");
    if (!fp) return false;
    fseek(fp, 0, SEEK_END);
    const long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    out.clear();
    if (size > 0) {
        out.resize(size_t(size));
        if (fread(out.data(), 1, out.size(), fp) != out.size()) out.clear();
    }
    fclose(fp);
    return !out.empty();
}

// --- the original's tiled GX art (and the ribbon's DXT1 blocks): a texture decoder, not the game's code ----------
void decodePx(Pack& p, Tex& t, int x, int y) {
    const u8* src = p.pack.data() + BLOB + t.offset;
    u8* o = t.rgba.data() + (size_t(y) * t.w + x) * 4;
    if (t.fmt == 1) {
        const unsigned off = ((y / 4) * (t.w / 8) + x / 8) * 32 + (y % 4) * 8 + x % 8;
        o[0] = o[1] = o[2] = o[3] = src[off];
    } else if (t.fmt == 3) {
        const unsigned off = (((y / 4) * (t.w / 4) + x / 4) * 16 + (y % 4) * 4 + x % 4) * 2;
        o[0] = o[1] = o[2] = src[off + 1];
        o[3] = src[off];
    } else if (t.fmt == 6) {
        const unsigned off = ((y / 4) * (t.w / 4) + x / 4) * 64 + ((y % 4) * 4 + x % 4) * 2;
        o[0] = src[off + 1];
        o[1] = src[off + 32];
        o[2] = src[off + 33];
        o[3] = src[off];
    } else {
        const unsigned off = ((y / 8) * (t.w / 8) + x / 8) * 32 + ((y % 8) / 4 * 2 + (x % 8) / 4) * 8;
        const unsigned a = be16(src + off), b = be16(src + off + 2),
                       k = (src[off + 4 + y % 4] >> (6 - 2 * (x % 4))) & 3;
        const unsigned ar = (a >> 11) & 31, ag = (a >> 5) & 63, ab = a & 31, br = (b >> 11) & 31, bg = (b >> 5) & 63,
                       bb = b & 31;
        const unsigned av[3] = {(ar << 3) | (ar >> 2), (ag << 2) | (ag >> 4), (ab << 3) | (ab >> 2)};
        const unsigned bv[3] = {(br << 3) | (br >> 2), (bg << 2) | (bg >> 4), (bb << 3) | (bb >> 2)};
        for (int j = 0; j < 3; j++)
            o[j] = u8(k == 0   ? av[j]
                      : k == 1 ? bv[j]
                      : a > b  ? (k == 2 ? (5 * av[j] + 3 * bv[j]) >> 3 : (3 * av[j] + 5 * bv[j]) >> 3)
                      : k == 2 ? (av[j] + bv[j]) / 2
                               : 0);
        o[3] = (a <= b && k == 3) ? 0 : 255;
    }
}
void decode(Pack& p, Tex& t) {
    for (int y = 0; y < t.h; y++)
        for (int x = 0; x < t.w; x++) decodePx(p, t, x, y);
}
void decodeBlock(Pack& p, Tex& t, int bx, int by) {
    for (int y = by; y < by + 4; y++)
        for (int x = bx; x < bx + 4; x++) decodePx(p, t, x, y);
}

// the base pixels each ribbon texel reaches through sampleRib
void ribAxis(int n, int w, int* lo, int* hi) {
    for (int k = 0; k < w; k++) lo[k] = n, hi[k] = -1;
    for (int x = 0; x < n; x++) {
        const float f = clampf((x + .5f) * .5f - .5f, 0, float(w) - 1);
        const int x0 = int(f), x1 = x0 + 1 < w ? x0 + 1 : x0;
        lo[x0] = std::min(lo[x0], x), hi[x0] = std::max(hi[x0], x);
        lo[x1] = std::min(lo[x1], x), hi[x1] = std::max(hi[x1], x);
    }
}
void ribMaps(Pack& p) {
    const Tex& t = p.tex[19];
    const Tex& base = p.tex[10];
    p.ribInc = false;
    for (int i = 19; i < 23; i++)
        if (p.tex[i].fmt != 14 || p.tex[i].w != t.w || p.tex[i].h != t.h) return;
    if (p.tex[11].w != base.w || p.tex[11].h != base.h || base.w > 1024 || base.h > 1024 || t.w > 1024 || t.h > 1024)
        return;
    for (auto& d : p.ribDirty) d.assign(size_t(t.w / 4) * (t.h / 4), 0);
    p.ribMark.assign(size_t(base.w) * base.h, 0);
    ribAxis(base.w, t.w, p.ribXlo, p.ribXhi);
    ribAxis(base.h, t.h, p.ribYlo, p.ribYhi);
    p.ribInc = true;
}

// the English copyright's last line ("(c) 2004 KONAMI COMPUTER ENTERTAINMENT JAPAN", at the left edge) moved
// under the middle of the line above it, as in PT-BR. Lines: rows with ink, split by at least 4 empty rows.
void rightsCenter(u8* px, int w, int h) {
    int start[4], end[4], n = 0, gap = 99, lo[2], hi[2];
    for (int y = 0; y < h; y++) {
        bool ink = false;
        for (int x = 0; x < w && !ink; x++) ink = px[(size_t(y) * w + x) * 4 + 3] > 16;
        if (ink) {
            if (gap >= 4) {
                if (n == 4) return;
                start[n] = y;
                n++;
            }
            end[n - 1] = y;
            gap = 0;
        } else {
            gap++;
        }
    }
    if (n < 2) return;
    start[0] = start[n - 2], end[0] = end[n - 2], start[1] = start[n - 1], end[1] = end[n - 1];
    for (int l = 0; l < 2; l++) {
        lo[l] = w, hi[l] = -1;
        for (int y = start[l]; y <= end[l]; y++)
            for (int x = 0; x < w; x++)
                if (px[(size_t(y) * w + x) * 4 + 3] > 16) lo[l] = std::min(lo[l], x), hi[l] = std::max(hi[l], x);
    }
    const int shift = ((lo[0] + hi[0]) - (lo[1] + hi[1])) / 2;
    if (shift <= 0 || hi[1] + shift >= w) return;
    for (int y = start[1]; y <= end[1]; y++) {
        u8* row = px + size_t(y) * w * 4;
        memmove(row + size_t(shift) * 4, row, size_t(w - shift) * 4);
        memset(row, 0, size_t(shift) * 4);
    }
}

// locale_en.bin: "PSXL", 5, then per text w, h, channels (1 grey, 2 grey+alpha, 4 RGBA), bytes, its runs
// (16-bit big-endian count, then the colour)
// locale_<language>.bin first (PRESS START in French, German, Italian,
// Spanish, Japanese, Korean; the copyright lines as the English), else the English one
bool loadEnglish(Pack& p) {
    std::vector<u8> b;
    const std::string lang = settings::languageNow();
    bool own = false;
    if (lang != "en" && lang != "pt-br" && !lang.empty() && !envFlag("MGSTT_PSX_TITLE_EN"))
        own = readFile(modDir() / ("locale_" + lang + ".bin"), b) && b.size() >= 8 && !memcmp(b.data(), "PSXL", 4);
    if (!own && (!readFile(modDir() / "locale_en.bin", b) || b.size() < 8 || memcmp(b.data(), "PSXL", 4))) return false;
    static int said = 0;
    if (own && !said++) logf("title", "PSX title: its texts in %s (locale_%s.bin)", lang.c_str(), lang.c_str());
    size_t at = 8;
    auto le = [&](size_t o) {
        return u32(b[o]) | (u32(b[o + 1]) << 8) | (u32(b[o + 2]) << 16) | (u32(b[o + 3]) << 24);
    };
    for (int i = 0; i < 5; i++) {
        if (at + 16 > b.size()) return false;
        const int w = int(le(at)), h = int(le(at + 4)), ch = int(le(at + 8));
        const size_t bytes = le(at + 12);
        at += 16;
        if (w != p.tex[23 + i].w || h != p.tex[23 + i].h || (ch != 1 && ch != 2 && ch != 4) || at + bytes > b.size())
            return false;
        Tex& t = p.en[i];
        t.w = w, t.h = h;
        const size_t n = size_t(w) * h;
        t.rgba.assign(n * 4, 0);
        const u8 *q = b.data() + at, *e = q + bytes;
        size_t done = 0;
        while (q < e && done < n) {
            if (size_t(e - q) < size_t(2 + ch)) return false;
            const unsigned count = be16(q);
            q += 2;
            if (!count || count > n - done) return false;
            u8 c[4];
            if (ch == 1) c[0] = c[1] = c[2] = c[3] = q[0];
            else if (ch == 2) c[0] = c[1] = c[2] = q[0], c[3] = q[1];
            else memcpy(c, q, 4);
            q += ch;
            for (unsigned j = 0; j < count; j++) memcpy(t.rgba.data() + 4 * (done + j), c, 4);
            done += count;
        }
        if (done != n || q != e) return false;
        if (i == 0) rightsCenter(t.rgba.data(), w, h);
        at += bytes;
    }
    return true;
}

void loader() {
    auto p = std::make_unique<Pack>();
    const char* why = nullptr;
    if (!readFile(modDir() / "tsn_m2.bin", p->pack)) why = "tsn_m2.bin cannot be read";
    const u8* k = p->pack.data();
    if (!why && (p->pack.size() != PACK_BYTES || memcmp(k, "TSN2", 4) || be32(k + 4) != 1 ||
                 be32(k + 36) != PACK_BYTES || be32(k + 37084) != NT || be32(k + 37088) != TEX_OFF ||
                 be32(k + 37092) != QUAD_OFF || be32(k + 37096) != LAY_OFF || be32(k + 37100) != PAR_OFF))
        why = "tsn_m2.bin is not the PSX title's pack";
    for (int i = 0; !why && i < NT; i++) {
        Tex& t = p->tex[i];
        const u8* e = k + TEX_OFF + i * 20;
        t.offset = be32(e), t.w = bei32(e + 4), t.h = bei32(e + 8), t.fmt = bei32(e + 12),
        t.bytes = be32(e + 16) - t.offset;
        if (t.w <= 0 || t.h <= 0 || t.w > 1024 || t.h > 1024 || t.w % 8 || t.h % 8 || t.offset > TEXTURE_BYTES ||
            t.bytes > TEXTURE_BYTES - t.offset || (t.fmt != 1 && t.fmt != 3 && t.fmt != 6 && t.fmt != 14)) {
            why = "a texture of tsn_m2.bin is malformed";
            break;
        }
        const size_t n = size_t(t.w) * t.h;
        if (t.bytes != n * (t.fmt == 1 ? 1 : t.fmt == 3 ? 2 : t.fmt == 6 ? 4 : 1) / (t.fmt == 14 ? 2 : 1)) {
            why = "a texture of tsn_m2.bin is malformed";
            break;
        }
        t.rgba.assign(n * 4, 0);
        decode(*p, t);
        if (i >= 12 && i <= 15)  // (P_AG: the panorama's intensity as RGB, the layer's alpha constant)
            for (size_t j = 0; j < n; j++) t.rgba[j * 4 + 3] = 255;
    }
    if (!why && !loadEnglish(*p)) why = "locale_en.bin cannot be read";
    for (int i = 0; !why && i < NQ; i++) {
        for (int j = 0; j < 10; j++) p->q[i].v[j] = bei32(k + QUAD_OFF + i * 40 + j * 4);
        if (p->q[i].v[8] < 0 || p->q[i].v[8] >= NT || p->q[i].v[9] < 0 || p->q[i].v[9] >= NT)
            why = "tsn_m2.bin's quads are malformed";
    }
    for (int i = 0; !why && i < NL; i++) {
        const u8* e = k + LAY_OFF + i * 16;
        p->l[i] = {bei32(e), bei32(e + 4), bei32(e + 12)};
        if (p->l[i].first < 0 || p->l[i].count < 0 || p->l[i].first + p->l[i].count > NQ)
            why = "tsn_m2.bin's layers are malformed";
    }
    if (!why) {
        for (int i = 0; i < 26; i++) p->par[i] = bei32(k + PAR_OFF + i * 4);
        if (p->par[22] != 19 || p->par[23] != 446 || p->par[24] != 5 || p->par[25] != 13824)
            why = "tsn_m2.bin's tables are malformed";
    }
    if (why) {
        logf("gfx", "PSX title: %s (mods/ps1-title): the game's own title", why);
        s_load = 3;
        return;
    }
    p->eyePixels = p->tex[17].rgba;
    for (int i = 0; i < 4; i++) p->ribPixels[i].assign(size_t(p->tex[10 + i % 2].w) * p->tex[10 + i % 2].h * 4, 0);
    ribMaps(*p);
    s_pack = std::move(p);
    s_load = 2;
    logf("gfx", "PSX title: art ready (tsn_m2.bin: 28 textures, the ribbon's 446 pictures; English texts)");
}

void upload(Pack& p) {
    for (int i = 0; i < NT; i++) {
        Tex& t = p.tex[i];
        t.gpu = aurora_imgui_add_texture(u32(t.w), u32(t.h), t.rgba.data());
        if (i < 4) {  // (the grid's grey copies: the wash)
            std::vector<u8> g(t.rgba.size());
            for (size_t j = 0; j < g.size(); j += 4) g[j] = g[j + 1] = g[j + 2] = t.rgba[j], g[j + 3] = 255;
            t.gray = aurora_imgui_add_texture(u32(t.w), u32(t.h), g.data());
        }
    }
    for (Tex& t : p.en) t.gpu = aurora_imgui_add_texture(u32(t.w), u32(t.h), t.rgba.data());
    p.eye = aurora_imgui_add_texture(u32(p.tex[17].w), u32(p.tex[17].h), p.tex[17].rgba.data());
    // the
    // background's grid cycles its colours through the pack's table (892 rows, ~18 s: gold, green, cyan, blue, magenta)
    // but Snake's row there stays white, so his red face never moved with it. His art is one red: drawn from its grey
    // copy (the red channel, premultiplied as the art) tinted with his own colour turned by the grid's hue
    // (snakeTint). MGSTT_PSX_TITLE_SNAKE_HUE=0: his own red.
    {
        static const bool on =
            !rt::envGet("MGSTT_PSX_TITLE_SNAKE_HUE") || atoi(rt::envGet("MGSTT_PSX_TITLE_SNAKE_HUE")) != 0;
        const Layer& L = p.l[SNAKE];
        double sr = 0, sg = 0, sb = 0;
        for (int i = 0; on && i < L.count; i++) {
            Tex& t = p.tex[p.q[L.first + i].v[8]];
            if (t.gray || t.rgba.empty()) continue;
            std::vector<u8> g(t.rgba.size());
            for (size_t j = 0; j < g.size(); j += 4) {
                g[j] = g[j + 1] = g[j + 2] = t.rgba[j], g[j + 3] = t.rgba[j + 3];
                sr += t.rgba[j], sg += t.rgba[j + 1], sb += t.rgba[j + 2];
            }
            t.gray = aurora_imgui_add_texture(u32(t.w), u32(t.h), g.data());
        }
        if (on && sr > 0) {
            p.snakeBase[0] = 1.f, p.snakeBase[1] = float(sg / sr), p.snakeBase[2] = float(sb / sr);
            p.eyeGrayPixels.resize(p.eyePixels.size());
            for (size_t j = 0; j + 3 < p.eyePixels.size(); j += 4)
                p.eyeGrayPixels[j] = p.eyeGrayPixels[j + 1] = p.eyeGrayPixels[j + 2] = p.eyePixels[j],
                p.eyeGrayPixels[j + 3] = p.eyePixels[j + 3];
            p.eyeGray = aurora_imgui_add_texture(u32(p.tex[17].w), u32(p.tex[17].h), p.eyeGrayPixels.data());
            p.snakeGray = true;
            logf("gfx", "PSX title: Snake in the palette's hue (his colour 1 / %.3f / %.3f)", p.snakeBase[1],
                 p.snakeBase[2]);
        }
    }
    for (int i = 0; i < 4; i++)
        p.rib[i] = aurora_imgui_add_texture(u32(p.tex[10 + i % 2].w), u32(p.tex[10 + i % 2].h), p.ribPixels[i].data());
    p.uploaded = true;
}

// --- the title's phases (the original's transition evaluator) --------------------------------------------------------
struct State {
    float foreground, scale, coverage, spectral;
    bool wash, leaving;
};
bool titleState(u32 phase, u32 pt, State& s) {
    const bool handoff = phase == 0xd3 && pt < 75;
    float t, fade = 0, ret = 1, zoom = 0;
    if (phase != 0xd2 && phase != 0xd3 && phase != 0xd4) return false;
    t = phase == 0xd4 ? float(pt < 50 ? pt : 50) : handoff ? 50 + float(pt < 25 ? pt : 25) : 0;
    if (phase == 0xd4 || handoff) fade = smooth(0, 75, t);
    if (phase == 0xd2) ret = 1 - smooth(0, 50, float(pt));
    s.spectral = phase == 0xd2 ? 1 - ret : fade;
    if (phase == 0xd4 || handoff) {
        zoom = clampf((6 * t - 50) / 400, 0, 1);
        s.foreground = 1 - smooth(.04f, .88f, fade);
    } else if (phase == 0xd2) {
        zoom = 1 - ret;
        s.foreground = smooth(.04f, .92f, ret);
    } else {
        s.foreground = 1;
    }
    s.scale = 1 - (63.0f / 64) * zoom;
    s.wash = phase != 0xd3 || handoff;
    s.leaving = phase == 0xd4 || handoff;
    s.coverage = handoff ? 1 - smooth(0, 25, float(pt)) : 1;
    return true;
}

// --- drawing: the original's art coordinates (1920x1080) into the canvas -------------------------------------------
struct Draw {
    ImDrawList* dl = nullptr;
    ImVec2 o;
    float k = 1;
    int blend = 0;
    bool ptbr = false;
    bool gray = false;  // the layer from the textures' grey copies (Snake in the palette's hue)
    float group = 1, fw = 1, scale = 1, mr = 1, mg = 1, mb = 1, lift = 1, clip = 1e8f;
} d;

ImTextureID localized(Pack& p, int index) {
    return !d.ptbr && index >= 23 && index < 28 ? p.en[index - 23].gpu : p.tex[index].gpu;
}

void rect(ImTextureID t, float x0, float y0, float x1, float y1, float s0, float t0, float s1, float t1, float r,
          float g, float b, float a, int blend) {
    if (x1 <= x0 || y1 <= y0 || a < 0) return;
    if (blend != d.blend) {
        d.dl->AddCallback(aurora_imgui_blend_callback(), reinterpret_cast<void*>(intptr_t(blend)));
        d.blend = blend;
    }
    ImVec2 uv0(s0, t0), uv1(s1, t1);
    if (!t) {  // (a plain colour: the font's white pixel)
        t = ImGui::GetIO().Fonts->TexID;
        uv0 = uv1 = ImGui::GetIO().Fonts->TexUvWhitePixel;
    }
    const ImU32 col = IM_COL32(byteOf(r), byteOf(g), byteOf(b), byteOf(a));
    d.dl->PushTextureID(t);
    d.dl->PrimReserve(6, 4);
    d.dl->PrimRectUV(ImVec2(d.o.x + x0 * d.k, d.o.y + y0 * d.k), ImVec2(d.o.x + x1 * d.k, d.o.y + y1 * d.k), uv0, uv1,
                     col);
    d.dl->PopTextureID();
}

void quad(Pack& p, const Quad& q, ImTextureID over, float scale, float pivotY, float anchorY) {
    float x0 = q.v[0] * (1920.0f / 8192), y0 = q.v[1] * (1080.0f / 7168), x1 = q.v[2] * (1920.0f / 8192),
          y1 = q.v[3] * (1080.0f / 7168);
    float t1 = q.v[7] / 4096.0f;
    if (y0 >= d.clip) return;
    if (y1 > d.clip) {
        t1 = q.v[5] / 4096.0f + (t1 - q.v[5] / 4096.0f) * (d.clip - y0) / (y1 - y0);
        y1 = d.clip;
    }
    x0 = 960 + (x0 - 960) * scale, x1 = 960 + (x1 - 960) * scale;
    y0 = anchorY + (y0 - pivotY) * scale, y1 = anchorY + (y1 - pivotY) * scale;
    rect(over                           ? over
         : d.gray && p.tex[q.v[8]].gray ? p.tex[q.v[8]].gray
                                        : localized(p, q.v[8]),
         x0, y0, x1, y1, q.v[4] / 4096.0f, q.v[5] / 4096.0f, q.v[6] / 4096.0f, t1, d.mr * d.group, d.mg * d.group,
         d.mb * d.group, d.lift * d.group, PREMULT);
}

void layer(Pack& p, int l, float k, float mr, float mg, float mb, float lift, float scale, float py, float ay,
           ImTextureID over) {
    const Layer& L = p.l[l];
    const float old = d.group;
    d.group *= k;
    d.mr = mr, d.mg = mg, d.mb = mb, d.lift = lift;
    for (int i = 0; i < L.count; i++) quad(p, p.q[L.first + i], over, scale, py, ay);
    d.group = old;
}

void grid(Pack& p, int at, float ax, float ay, float scale, float r, float g, float b, float a, int blend, bool gray) {
    const int nc = p.par[at], nr = p.par[at + 1];
    const float cw = p.par[at + 3] / 65536.0f * scale, rh = p.par[at + 4] / 65536.0f * scale, period = cw * nc;
    if (nc <= 0 || nr <= 0 || cw <= 0 || rh <= 0) return;
    float x = fmodf(ax, period);
    if (x > 0) x -= period;
    int gc = 0;
    for (; x < 8192; x += cw, gc++) {
        if (x + cw <= 0) continue;
        float y = ay;
        for (int gr = 0; gr < nr; gr++, y += rh) {
            const Tex& t = p.tex[p.par[at + 2] + gr * nc + gc % nc];
            rect(gray ? t.gray : t.gpu, x * 1920 / 8192, y * 1080 / 7168, (x + cw) * 1920 / 8192,
                 (y + rh) * 1080 / 7168, p.par[at + 5] / 4096.0f, p.par[at + 7] / 4096.0f, p.par[at + 6] / 4096.0f,
                 p.par[at + 8] / 4096.0f, r, g, b, a, blend);
        }
    }
}

void wash(float rgb[3], float wa, const float wv[3]) {
    const float lum = rgb[0] * .2126f + rgb[1] * .7152f + rgb[2] * .0722f;
    for (int j = 0; j < 3; j++) rgb[j] = rgb[j] * wa + lum * wv[j];
}
float row(Pack& p, int k, int j) { return float(be16(p.pack.data() + ROW_OFF + k * 32 + j * 2)) / 4096; }

// the ribbon: its stream rewrites DXT1 blocks of textures 19-22 (front, back), 446 pictures
bool patchRibbon(Pack& p, u32 frame) {
    u8* stream = p.pack.data() + BLOB + TEXTURE_BYTES;
    u32 pos = be32(stream + frame * 4);
    const u32 end = be32(stream + (frame + 1) * 4);
    if (pos > STREAM_BYTES - 2 || end < pos || end > STREAM_BYTES) return false;
    const unsigned nr = be16(stream + pos);
    pos += 2;
    for (unsigned i = 0; i < nr; i++) {
        if (pos > end || end - pos < 4) return false;
        const unsigned slot = be16(stream + pos), n = be16(stream + pos + 2) * 8;
        pos += 4;
        const unsigned ti = slot >> 12, at = (slot & 4095) * 8;
        if (ti >= 4 || n > end - pos || at > p.tex[19 + ti].bytes || n > p.tex[19 + ti].bytes - at) return false;
        Tex& t = p.tex[19 + ti];
        memcpy(p.pack.data() + BLOB + t.offset + at, stream + pos, n);
        if (p.ribInc) {  // GX DXT1 keeps four 8-byte 4x4 blocks per 8x8 tile
            const unsigned bw = unsigned(t.w) / 8;
            for (unsigned u = at / 8; u < (at + n) / 8; u++) {
                const unsigned m = u / 4, s = u % 4;
                p.ribDirty[ti][((m / bw) * 2 + s / 2) * (unsigned(t.w) / 4) + (m % bw) * 2 + s % 2] = 1;
            }
        }
        pos += n;
    }
    return true;
}
void sampleRib(const Tex& t, int x, int y, float out[4]) {
    float fx = (x + .5f) * .5f - .5f, fy = (y + .5f) * .5f - .5f;
    fx = clampf(fx, 0, float(t.w) - 1), fy = clampf(fy, 0, float(t.h) - 1);
    const int x0 = int(fx), y0 = int(fy);
    const float dx = fx - x0, dy = fy - y0;
    const u8* q = t.rgba.data() + (size_t(y0) * t.w + x0) * 4;
    const int xr = x0 + 1 < t.w ? 4 : 0, yd = y0 + 1 < t.h ? t.w * 4 : 0;
    for (int j = 0; j < 4; j++)
        out[j] =
            ((q[j] * (1 - dx) + q[j + xr] * dx) * (1 - dy) + (q[j + yd] * (1 - dx) + q[j + yd + xr] * dx) * dy) / 255;
}
// TEV swap1 = (R,B,B,G): P_RIBFRONT and P_RIBBACK
void ribFront(Pack& p, int i, int x, int y) {
    const Tex& base = p.tex[10 + i];
    const size_t at = (size_t(y) * base.w + x) * 4;
    float front[4];
    const float ba = base.rgba[at + 3] / 255.0f;
    sampleRib(p.tex[19 + i], x, y, front);
    const float fa = front[1] * ba;
    for (int j = 0; j < 3; j++)
        p.ribPixels[i][at + j] = byteOf(base.rgba[at + j] / 255.0f * (1 - fa) + front[j == 0 ? 0 : 2] * ba);
    p.ribPixels[i][at + 3] = byteOf(ba + fa * (1 - ba));
}
void ribBack(Pack& p, int i, int x, int y) {
    const Tex& base = p.tex[10 + i];
    const size_t at = (size_t(y) * base.w + x) * 4;
    float back[4];
    const float ba = base.rgba[at + 3] / 255.0f;
    sampleRib(p.tex[21 + i], x, y, back);
    for (int j = 0; j < 3; j++) p.ribPixels[i + 2][at + j] = byteOf(back[j == 0 ? 0 : 2] * (1 - ba));
    p.ribPixels[i + 2][at + 3] = byteOf(back[1] * (1 - ba));
}
void grow(Box& r, int x0, int y0, int x1, int y1) {
    if (!r.w) {
        r = {x0, y0, x1 - x0 + 1, y1 - y0 + 1};
        return;
    }
    if (x0 < r.x) r.w += r.x - x0, r.x = x0;
    if (y0 < r.y) r.h += r.y - y0, r.y = y0;
    if (x1 >= r.x + r.w) r.w = x1 - r.x + 1;
    if (y1 >= r.y + r.h) r.h = y1 - r.y + 1;
}
// only the blocks the stream rewrote are decoded again, only the base pixels they reach composited again
void ribPatchComposite(Pack& p, int i) {
    const Tex& base = p.tex[10 + i];
    const int w = base.w;
    Box r[2];
    for (int k = 0; k < 2; k++) {
        const int ti = i + k * 2;
        Tex& t = p.tex[19 + ti];
        const u8 bit = u8(1 << k);
        auto& dirty = p.ribDirty[ti];
        const int bw = t.w / 4;
        for (int y = 0; y < t.h / 4; y++)
            for (int x = 0; x < bw; x++) {
                if (!dirty[size_t(y) * bw + x]) continue;
                dirty[size_t(y) * bw + x] = 0;
                decodeBlock(p, t, x * 4, y * 4);
                int x0 = w, x1 = -1, y0 = base.h, y1 = -1;
                for (int j = 0; j < 4; j++) {
                    x0 = std::min(x0, p.ribXlo[x * 4 + j]), x1 = std::max(x1, p.ribXhi[x * 4 + j]);
                    y0 = std::min(y0, p.ribYlo[y * 4 + j]), y1 = std::max(y1, p.ribYhi[y * 4 + j]);
                }
                if (x1 < x0 || y1 < y0) continue;
                for (int py = y0; py <= y1; py++)
                    for (int px = x0; px <= x1; px++) p.ribMark[size_t(py) * w + px] |= bit;
                grow(r[k], x0, y0, x1, y1);
            }
    }
    if (!r[0].w && !r[1].w) return;
    Box u = r[0].w ? r[0] : r[1];
    if (r[0].w && r[1].w) grow(u, r[1].x, r[1].y, r[1].x + r[1].w - 1, r[1].y + r[1].h - 1);
    for (int y = u.y; y < u.y + u.h; y++)
        for (int x = u.x; x < u.x + u.w; x++) {
            u8& m = p.ribMark[size_t(y) * w + x];
            if (m & 1) ribFront(p, i, x, y);
            if (m & 2) ribBack(p, i, x, y);
            m = 0;
        }
    for (int k = 0; k < 2; k++)
        if (r[k].w)
            aurora_imgui_update_texture_rect(p.rib[i + k * 2], u32(r[k].x), u32(r[k].y), u32(r[k].w), u32(r[k].h),
                                             p.ribPixels[i + k * 2].data() + (size_t(r[k].y) * w + r[k].x) * 4,
                                             u32(w * 4));
}
bool updateRibbon(Pack& p, u32 tick) {
    if (!p.ribOn) p.ribOn = true, p.ribLast = tick;
    const u32 dt = tick >= p.ribLast ? tick - p.ribLast : 1;
    p.ribLast = tick;
    p.ribAcc += (dt < 4 ? dt : 4) * 3;
    int n = 0;
    while (p.ribAcc >= 5 && n < 2) {
        p.ribAcc -= 5;
        p.ribFrame = (p.ribFrame + 1) % 446;
        if (!patchRibbon(p, p.ribFrame)) return false;
        n++;
    }
    if (p.ribAcc > 5) p.ribAcc = 5;
    if (!n && p.haveRib) return true;
    if (p.ribInc && p.haveRib) {
        for (int i = 0; i < 2; i++) ribPatchComposite(p, i);
        return true;
    }
    for (int i = 19; i < 23; i++) decode(p, p.tex[i]);
    if (p.ribInc)
        for (auto& dirty : p.ribDirty) std::fill(dirty.begin(), dirty.end(), u8(0));
    for (int i = 0; i < 2; i++) {
        const Tex& base = p.tex[10 + i];
        for (int y = 0; y < base.h; y++)
            for (int x = 0; x < base.w; x++) ribFront(p, i, x, y), ribBack(p, i, x, y);
        aurora_imgui_update_texture(p.rib[i], u32(base.w), u32(base.h), p.ribPixels[i].data());
        aurora_imgui_update_texture(p.rib[i + 2], u32(base.w), u32(base.h), p.ribPixels[i + 2].data());
    }
    p.haveRib = true;
    return true;
}

void eyes(Pack& p, float blink) {
    if (fabsf(blink - p.blink) < .0001f) return;
    const auto &a = p.tex[17].rgba, &b = p.tex[18].rgba;
    if (b.size() != a.size()) return;
    for (size_t k = 0; k < a.size(); k++) p.eyePixels[k] = u8(a[k] * (1 - blink) + b[k] * blink + .5f);
    p.blink = blink;
    aurora_imgui_update_texture(p.eye, u32(p.tex[17].w), u32(p.tex[17].h), p.eyePixels.data());
    if (p.eyeGray && p.eyeGrayPixels.size() == p.eyePixels.size()) {
        for (size_t j = 0; j + 3 < p.eyePixels.size(); j += 4)
            p.eyeGrayPixels[j] = p.eyeGrayPixels[j + 1] = p.eyeGrayPixels[j + 2] = p.eyePixels[j],
            p.eyeGrayPixels[j + 3] = p.eyePixels[j + 3];
        aurora_imgui_update_texture(p.eyeGray, u32(p.tex[17].w), u32(p.tex[17].h), p.eyeGrayPixels.data());
    }
}

bool s_ribbonBroken = false;

float hueOf(const float c[3]) {  // degrees
    const float mx = std::max({c[0], c[1], c[2]}), mn = std::min({c[0], c[1], c[2]}), dlt = mx - mn;
    if (dlt <= 1e-6f) return 0;
    float h = mx == c[0]   ? fmodf((c[1] - c[2]) / dlt, 6.f)
              : mx == c[1] ? (c[2] - c[0]) / dlt + 2
                           : (c[0] - c[1]) / dlt + 4;
    h *= 60;
    return h < 0 ? h + 360 : h;
}
// Snake's colour turned by the grid's hue since the table's first row (the colour he has in the art)
void snakeTint(Pack& p, int k, float out[3]) {
    const float g0[3] = {row(p, 0, 0), row(p, 0, 1), row(p, 0, 2)}, gk[3] = {row(p, k, 0), row(p, k, 1), row(p, k, 2)};
    const float* c = p.snakeBase;
    const float mx = std::max({c[0], c[1], c[2]}), mn = std::min({c[0], c[1], c[2]});
    const float v = mx, sat = mx > 0 ? (mx - mn) / mx : 0;
    float h = fmodf(hueOf(c) + hueOf(gk) - hueOf(g0) + 720.f, 360.f) / 60.f;
    const int i = int(h) % 6;
    const float f = h - floorf(h), pp = v * (1 - sat), q = v * (1 - sat * f), t = v * (1 - sat * (1 - f));
    const float rgb[6][3] = {{v, t, pp}, {q, v, pp}, {pp, v, t}, {pp, q, v}, {t, pp, v}, {v, pp, q}};
    out[0] = rgb[i][0], out[1] = rgb[i][1], out[2] = rgb[i][2];
}

void compose(Pack& p, u32 phase, u32 tick, u32 pt, u32 conf, float opacity) {
    State st;
    if (!titleState(phase, pt, st)) return;
    const float ms = float(tick) * 20;
    float wa = 1, wv[3] = {0, 0, 0}, wb[3] = {0, 0, 0}, primary[3], twin[3], sn[3];
    const int rowid = phase == 0xd4   ? int(pt < 50 ? pt : 50)
                      : phase == 0xd2 ? 76 + int(pt < 50 ? pt : 50)
                      : pt < 75       ? 50 + int(pt < 25 ? pt : 25)
                                      : 0;
    const u8* tr = p.pack.data() + TRANS_OFF + rowid * 48;
    wa = bei32(tr + 16) / 65536.0f;
    for (int j = 0; j < 3; j++) wv[j] = bei32(tr + 20 + j * 4) / 65536.0f, wb[j] = bei32(tr + 32 + j * 4) / 65536.0f;
    const int k = tick >= 142 ? int((tick - 142) % 892) : 0;
    const float bw = smooth(4833, 5800, ms);
    const float global = clampf(opacity, 0, 1);
    d.group = global, d.fw = st.foreground, d.scale = st.scale, d.clip = 1e8f;
    const float pivot = 1080 * 116.0f / 448;
    // the background: the moving grid and its echoes, at the art's full resolution
    if (bw < 1) {
        const float a = global * st.coverage, mod = st.wash ? wa : 1;
        grid(p, 0, -float(tick % 800) * (671089.0f / 65536), 0, 1, mod * a, mod * a, mod * a, a, PREMULT, false);
        if (st.wash && (wv[0] + wv[1] + wv[2]) > 0)
            grid(p, 0, -float(tick % 800) * (671089.0f / 65536), 0, 1, wv[0] * (24065.0f / 65536) * a,
                 wv[1] * (24065.0f / 65536) * a, wv[2] * (24065.0f / 65536) * a, 1, ADD, true);
    }
    if (bw > 0) {
        const float a = global * st.coverage * (bw < 1 ? bw : 1);
        for (int j = 0; j < 3; j++) primary[j] = row(p, k, j);
        if (st.wash) wash(primary, wa, wv);
        grid(p, 10, -(979643.0f + k * 901556.0f) / 65536, 0, 1, primary[0] * a, primary[1] * a, primary[2] * a, a,
             PREMULT, false);
        for (int j = 0; j < 2; j++) {
            float col[3] = {row(p, k, 3 + j * 3), row(p, k, 4 + j * 3), row(p, k, 5 + j * 3)};
            const float base[2] = {55545.0f / 65536, 17517.0f / 65536},
                        dx[2] = {-158712463.0f / 65536, -105025372.0f / 65536},
                        yq[2] = {236331197.0f / 65536, 239819615.0f / 65536};
            const float scale = base[j] + k * (29649.0f / (65536 * 256)), aecho = global * bw * st.coverage;
            if (st.wash) wash(col, wa, wv);
            grid(p, 10, 4096 + dx[j] - 4096 * scale, yq[j] - (234195519.0f / 65536) * scale, scale, col[0] * aecho,
                 col[1] * aecho, col[2] * aecho, 1, ADD, false);
        }
    }
    if (st.wash)
        rect(0, 0, 0, 1920, 1080, 0, 0, 0, 0, wb[0] * global * st.coverage, wb[1] * global * st.coverage,
             wb[2] * global * st.coverage, 1, ADD);
    if (st.foreground < .003f) return;
    // the foreground (premultiplied; the alpha lift keeps the original's reflection)
    layer(p, SHADOW, smooth(2833, 5833, ms) * .85f * d.fw, 0, 0, 0, .988f, d.scale, pivot, pivot, 0);
    for (int j = 0; j < 3; j++) {
        sn[j] = row(p, k, 9 + j);
        twin[j] =
            (4177.0f * (j == 0) + 3953.0f * (j == 1) + 3955.0f * (j == 2)) / 4096 * (1 - bw) + row(p, k, 12 + j) * bw;
    }
    {
        const float fade = smooth(5833, 7033, ms) * .85f * d.fw;
        float blink = ms >= 7033 ? fmodf(ms - 7033, 8000) : 0;
        blink = smooth(7500, 7700, blink) * (1 - smooth(7900, 8000, blink));
        float tint[3] = {1, 1, 1};
        if (p.snakeGray) snakeTint(p, k, tint);
        d.gray = p.snakeGray;
        layer(p, SNAKE, fade, sn[0] * tint[0], sn[1] * tint[1], sn[2] * tint[2], .98f, d.scale, pivot, pivot, 0);
        d.gray = false;
        eyes(p, blink);
        layer(p, EYES, fade, sn[0] * tint[0], sn[1] * tint[1], sn[2] * tint[2], .98f, d.scale, pivot, pivot,
              p.snakeGray ? p.eyeGray : p.eye);
    }
    if (tick >= 40) {
        const u32 f5 = (tick - 40) * 3;
        if (f5 >= 80) {
            float yc = 11.96f;
            const float fade = .67f * d.fw;
            if (f5 > 150) yc += float((f5 < 400 ? f5 : 400) - 150) * 1.44f;
            if (f5 > 400) yc += float((f5 < 405 ? f5 : 405) - 400) * (3.54f / 5);
            if (f5 < 475) {
                d.clip = yc + 57;
                layer(p, OUTLINE, fade, twin[0], twin[1], twin[2], .992f, d.scale, pivot, pivot, 0);
                d.clip = 1e8f;
            } else if (f5 < 750 || s_ribbonBroken) {
                layer(p, TWIN, fade, twin[0], twin[1], twin[2], .992f, d.scale, pivot, pivot, 0);
            } else {
                if (!updateRibbon(p, tick)) {
                    s_ribbonBroken = true;
                    logf("gfx", "PSX title: the ribbon's stream is malformed: TWIN SNAKES drawn still");
                }
                d.mr = twin[0], d.mg = twin[1], d.mb = twin[2], d.lift = .992f, d.group = global * fade;
                for (int qi = 0; qi < 2; qi++) {
                    const Quad& q = p.q[p.l[TWIN].first + qi];
                    quad(p, q, p.rib[qi + 2], d.scale, pivot, pivot);
                    quad(p, q, p.rib[qi], d.scale, pivot, pivot);
                }
                d.group = global;
            }
            if (f5 < 515) {
                const float m = clampf((1035 - 2 * float(f5)) / 135, 0, 1), a = clampf((515 - float(f5)) / 30, 0, 1),
                            x0 = 390, x1 = 390 + fminf(84 + 78 * (float(f5) - 80) / 5, 1132), y0 = yc + 59,
                            y1 = yc + 75;
                rect(p.tex[p.par[20]].gpu, 960 + (x0 - 960) * d.scale, pivot + (y0 - pivot) * d.scale,
                     960 + (x1 - 960) * d.scale, pivot + (y1 - pivot) * d.scale, .5f, 0, .5f, 1,
                     twin[0] * m * fade * global, twin[1] * m * fade * global, twin[2] * m * fade * global,
                     .992f * a * fade * global, PREMULT);
            }
        }
    }
    {
        const float lf = smooth(800, 1800, ms), scale = (1.04f - .04f * lf) * d.scale,
                    anchor = pivot + 1080 * (1728.0f / 7168) * d.scale;
        layer(p, LOGO, lf * d.fw, 1, 1, 1, 1, scale, 540, anchor, 0);
        layer(p, RIGHTS, smooth(7600, 8400, ms) * .99f * d.fw, 1, 1, 1, 1, d.scale, pivot, pivot, 0);
    }
    if (ms >= 9000 || st.leaving) {
        const float pel = fmaxf(ms - 9000, 0);
        float br = 1, pa = 1;
        if (st.leaving) {
            if (conf > 0 && conf <= 15) {  // START: the halo, three pictures in turn
                const unsigned age = (conf - 1) % 3;
                const Layer& L = p.l[HALO0 + age];
                for (int qi = 0; qi < L.count; qi++) {
                    const Quad& q = p.q[L.first + qi];
                    const float x0 = q.v[0] * 1920.0f / 8192, x1 = q.v[2] * 1920.0f / 8192,
                                y0 = q.v[1] * 1080.0f / 7168, y1 = q.v[3] * 1080.0f / 7168,
                                c = d.fw * global * st.coverage;
                    rect(localized(p, q.v[8]), 960 + (x0 - 960) * d.scale, pivot + (y0 - pivot) * d.scale,
                         960 + (x1 - 960) * d.scale, pivot + (y1 - pivot) * d.scale, q.v[4] / 4096.0f, q.v[5] / 4096.0f,
                         q.v[6] / 4096.0f, q.v[7] / 4096.0f, c, c * (32.0f / 255), c * (13.0f / 255), 1, SCREEN);
                }
                if (age && conf < 13) br = .08f;
            }
        } else {
            pa = fminf((fminf(pel, 1000) * 3 + 100) / 2900, 1);
            if (pel >= 967) br = .70f + .30f * cosf(6.283185307f * fmodf(pel - 967, 5000) / 5000);
        }
        layer(p, PROMPT, pa * br * d.fw, 1, 1, 1, 1, d.scale, pivot, pivot, 0);
    }
}

// --- the game's side (game thread): the host ------------------------------------------------------------------------
struct Shown {
    u32 actor = 0;
    bool visible = false;
    u32 phase = 0, pt = 0, conf = 0, state = 0;
    u64 beginNs = 0;  // the art clock's start (50 Hz ticks from it, plus the bias)
    u32 bias = 0;
};
std::mutex s_m;
Shown s_shown;  // (s_m) what the draw thread draws

u32 g_actor = 0, g_lastState = 0;
u64 g_begin = 0, g_return = 0, g_seq = 0, g_confirmSeq = 0;
bool g_shown = false, g_returning = false;
u32 g_bias = 0;
u32 g_loggedState = ~0u;

u32 ticks50(u64 now, u64 start) {
    return now < start ? 0 : u32(std::min<u64>((now - start) / 20000000ull, 0xFFFFFFFFull));
}

bool modOn() {
    static int on = -1;
    if (on < 0) {
        on = 0;
        if (const char* e = rt::envGet("MGSTT_PSX_TITLE")) on = atoi(e) != 0;
        else
            for (const auto& m : filemods::list())
                if (m.name == "ps1-title") on = m.on;
    }
    return on != 0;
}

}  // namespace

// --- hle_game.cpp (game thread) -------------------------------------------------------------------------------------
std::atomic<bool> s_titleSeen{false};
static std::atomic<bool> s_awaitingStart{false};
bool psxTitleSeen() { return s_titleSeen.load(); }
bool titleAwaitingStart() { return s_awaitingStart.load(); }
u32 s_hueState = 0, s_hueInit = 0;  // (game thread) the title actor's last state, for HUE2 (states 5, 6, 8: the menus)
bool psxTitleHueOn() { return modOn() && s_hueInit != 0 && (s_hueState == 5 || s_hueState == 6 || s_hueState == 8); }

void psxTitleUpdate(u32 actor, u32 initialized, u32 state, u32 phaseTicks) {
    s_titleSeen = true;  // (intro4k.cpp: movies after it are not the boot intro)
    s_awaitingStart.store(initialized != 0 && (state == 2 || state == 3));
    s_hueState = state, s_hueInit = initialized;
    if (!modOn()) return;
    if (s_load.load() == 0) {
        s_load = 1;
        std::thread(loader).detach();
    }
    const u64 now = SDL_GetTicksNS();
    if (actor != g_actor) {
        g_actor = actor;
        g_lastState = 0;
        g_begin = g_return = now;
        g_seq = 0;
        g_confirmSeq = 0;
        g_shown = g_returning = false;
        g_bias = 0;
        logf("gfx", "PSX title: the title actor %08X", actor);
    }
    g_seq++;
    const bool visible = initialized != 0 && (state == 2 || state == 3 || state == 4);
    u32 phase = 0xd3, pt = 75, conf = 0;
    if (state == 2) {
        if (g_shown && g_lastState >= 5) g_returning = true, g_return = now;  // (B from the menu)
        if (g_returning) {
            const u32 age = ticks50(now, g_return);
            phase = 0xd2;
            pt = age >= 50 ? 0 : 50 - age;
        }
    } else if (state == 3 && g_lastState == 2 && g_returning) {
        g_returning = false;
    } else if (state == 4) {  // START pressed
        if (g_lastState != 4) g_confirmSeq = g_seq;
        const u64 count = g_seq >= g_confirmSeq ? g_seq - g_confirmSeq + 1 : 1;
        conf = count > 15 ? 0 : u32(count);
        phase = 0xd4;
        pt = conf ? 1 : (phaseTicks >= 49 ? 50 : phaseTicks + 1);
    }
    if (visible && !g_shown) {
        g_begin = now;
        g_bias = 290;  // (after the game's own snakes and scan)
    }
    if (visible) g_shown = true;
    g_lastState = state;
    if (state != g_loggedState) {
        logf("gfx", "PSX title: state %u (initialized %u, ticks %u)%s", state, initialized, phaseTicks,
             visible ? ": the PSX title" : "");
        g_loggedState = state;
    }
    std::lock_guard lk(s_m);
    s_shown = {actor, visible, phase, pt, conf, state, g_begin, g_bias};
}

void psxTitleFreed(u32 actor) {
    s_awaitingStart.store(false);
    s_hueState = s_hueInit = 0;
    if (actor != g_actor || !actor) return;
    g_actor = 0;
    g_shown = g_returning = false;
    std::lock_guard lk(s_m);
    s_shown = {};
}

// --- menu.cpp menuDraw (each frame, before this port's own windows) ----------------------------------------------------
void psxTitleDraw() {
    Shown sh;
    {
        std::lock_guard lk(s_m);
        sh = s_shown;
    }
    if (!sh.actor || !sh.visible || s_load.load() != 2) {
        // back on the title stage from a cutscene or a game, the game's own title is on screen until the title
        // actor reaches its PRESS START (state 2): black then, 3 s at most. Not after the boot (the game's logos are on
        // the title stage there). MGSTT_PSX_TITLE_COVER=0: shown.
        static const bool cover =
            !rt::envGet("MGSTT_PSX_TITLE_COVER") || atoi(rt::envGet("MGSTT_PSX_TITLE_COVER")) != 0;
        static std::string stage, from;
        static u64 entered = 0;
        const std::string now = currentStage();
        if (now != stage) {
            from = stage;
            stage = now;
            entered = SDL_GetTicks();
        }
        // (the "METAL GEAR SOLID" logo over the snakes at the end of the pre-CG with the
        // PSX menu on) back from demo50a the title actor is in state 0 for 4.0 s, 1 for 3.0 s, the PSX
        // title from its state 3 at 6.9 s - the 3 s cover left the game's logo on screen from 3 to 6.9 s. Now 12 s at
        // most (still only until the actor's state 2/3). MGSTT_PSX_TITLE_COVER_MS: that limit.
        static const u64 limit =
            rt::envGet("MGSTT_PSX_TITLE_COVER_MS") ? u64(atoi(rt::envGet("MGSTT_PSX_TITLE_COVER_MS"))) : 12000;
        // (a video, frame by frame: START in the pre-CG, then the game's own "METAL GEAR
        // SOLID / PRESS START" for 2 pictures before the PSX menu) the title actor came straight in state 3 while the
        // PSX art was still being read (its first title of the session: tsn_m2.bin ready 59 ms later) - the cover only
        // looked at the state. Now it stays until the art is ready too, and the art is read as soon as the mod is on (at
        // the first frame), not when the title first shows. MGSTT_PSX_TITLE_ART_COVER=0: off.
        static const bool artCover =
            !rt::envGet("MGSTT_PSX_TITLE_ART_COVER") || atoi(rt::envGet("MGSTT_PSX_TITLE_ART_COVER")) != 0;
        if (artCover && modOn() && s_load.load() == 0) {
            s_load = 1;
            std::thread(loader).detach();
        }
        if (cover && modOn() && now == "n_title" && !from.empty() && from != "init" &&
            SDL_GetTicks() - entered < limit && (!sh.actor || sh.state < 2 || (artCover && s_load.load() != 2)))
            ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), ImGui::GetIO().DisplaySize,
                                                          IM_COL32(0, 0, 0, 255));
        return;
    }
    Pack& p = *s_pack;
    if (!p.uploaded) upload(p);
    ImGuiIO& io = ImGui::GetIO();
    const float k = std::min(io.DisplaySize.x / 1920.f, io.DisplaySize.y / 1080.f);
    d = Draw{};
    d.dl = ImGui::GetBackgroundDrawList();
    d.k = k;
    d.o = ImVec2((io.DisplaySize.x - 1920.f * k) * 0.5f, (io.DisplaySize.y - 1080.f * k) * 0.5f);
    d.ptbr = settings::languageNow() == "pt-br";
    d.dl->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, 255));
    d.dl->PushClipRect(d.o, ImVec2(d.o.x + 1920.f * k, d.o.y + 1080.f * k), true);
    const u32 tick = ticks50(SDL_GetTicksNS(), sh.beginNs) + sh.bias;
    compose(p, sh.phase, tick, sh.pt, sh.conf, 1.f);
    if (d.blend) d.dl->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
    d.dl->PopClipRect();
}

}  // namespace rt::gfx
