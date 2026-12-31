// The GX bridge: the GX command handler.
#include "gx_bridge_internal.h"
#include "world_paint.h"

namespace rt {
int cinematicDrawOneIn();  // (hle_controls.cpp) while the scene library plays a part at x2 or x4: 1, 2 or 4; else 1
}

namespace rt::gfx {
namespace gx_impl {

SceneEnd s_sceneEnd;
// x2 and x4 (the scene library): the game makes its pictures twice or four times as fast, and only as many of
// them are drawn as at x1, the others left out whole. With all of them drawn the game's thread had
// no time left, and x4 came out at x2 (24/12). MGSTT_FF_DRAW_ALL=1: all, as before.
static bool s_leftOut = false;     // the picture being made is left out,
static bool s_leftOutTop = false;  // its upper half was copied already
static void pictureCounted() {
    static const bool all = envFlag("MGSTT_FF_DRAW_ALL");
    static int n = 0;
    const int k = all ? 1 : cinematicDrawOneIn();
    n = k > 1 ? (n + 1) % k : 0;
    s_leftOut = n != 0;
    s_leftOutTop = false;
}

namespace {
bool patchCardGlass(const u8*& p, u32 len, std::vector<unsigned char>& cardGlassPatched, bool glassOn, bool glassTrace,
                    bool glassAlpha, bool glassCover, bool glassPanel) {
    if (glassOn && len >= 3 && be16(p + 1) == 4 && s_xfProj[6] != 0 &&
        ((s_bp[0x40] == 0x0F && s_bp[0x41] == 0x4AD && s_vcdLo == 0x2200) ||
         (s_bp[0x40] == 0x1F && s_bp[0x41] == 0x11D && s_vcdLo == 0x200)) &&
        cardTitleLoadActive() && projectionKnown()) {
        const u32 order = s_bp[0x28], im = (order & 0x40) ? s_bp[texRegBase(order & 7) + 8] : 0;
        const u32 w = (im & 0x3FF) + 1, h = ((im >> 10) & 0x3FF) + 1, fmt = (im >> 20) & 15;
        if (w == 8 && h == 8 && fmt == 6) {
            float x0 = 0, x1 = 0, y0 = 0, y1 = 0;
            const bool extent = drawExtent(p, len, x0, x1, &y0, &y1, true);
            const u32 count = be16(p + 1), lo = s_vcdLo, A = s_vatA[p[0] & 7];
            const u32 vs = count ? (len - 3) / count : 0;
            const u32 off = unsigned(__builtin_popcount(lo & 0x1FFu)) +
                            (((lo >> 9) & 3) == 1   ? ((A & 1) ? 3u : 2u) * compSize((A >> 1) & 7)
                             : ((lo >> 9) & 3) >= 2 ? ((lo >> 9) & 3) - 1
                                                    : 0);
            const bool rgba = count && (len - 3) % count == 0 && ((lo >> 11) & 3) == 0 && ((lo >> 13) & 3) == 1 &&
                              ((A >> 14) & 7) == 5 && off + 4 <= vs;
            const u32 vcol = rgba ? be32(p + 3 + off) : 0;
            const u32 va = drawVertexAlpha(p, len);
            static unsigned samples = 0;
            static std::unordered_set<u64> seenGlass;
            const u64 key = (u64(im & 0xFFFFFF) << 40) ^ (u64(s_bp[0x41] & 0xFFFFFF) << 16) ^
                            u64(s_bp[0x40] & 0xFFFFFF) ^ u64(vcol) ^ u64(u32((x1 - x0) * 100.f)) << 32;
            if (glassTrace && extent && samples < 180 && seenGlass.insert(key).second) {
                ++samples;
                logf(
                    "card",
                    "solid trace: %ux%u fmt=%u tex=%d z=%06X blend=%06X verts=%u vcd=%05X vat=%08X rgba=%d col=%08X alpha=%u bounds %.3f %.3f %.3f %.3f",
                    w, h, fmt, !!(order & 0x40), s_bp[0x40] & 0xFFFFFF, s_bp[0x41] & 0xFFFFFF, count, lo, A, rgba, vcol,
                    va, x0, x1, y0, y1);
            }
            // Experimental alpha patch only for the exact load-menu solid quad,
            // using explicit geometry and direct RGBA8, never title strips or text.
            const bool panel = extent && x0 > -.85f && x0 < -.35f && x1 > .65f && x1 < 1.02f && y0 > -.70f &&
                               y0 < -.25f && y1 > .40f && y1 < .85f;
            const bool full = extent && x0 < -.95f && x1 > .95f && y0 < -.90f && y1 > .90f;
            // PAL trace: a second full-screen 8x8 uncolored draw overwrites the title scene.
            // Restrict the omission to the exact original state and extent, during title LOAD only.
            if (glassCover && full && count == 4 && w == 8 && h == 8 && fmt == 6 && lo == 0x200 && A == 0xD8F76607 &&
                s_bp[0x40] == 0x1F && s_bp[0x41] == 0x11D) {
                static unsigned skipped = 0;
                if ([] {
                        static const bool t = envFlag("MGSTT_CARD_GLASS_TRACE");
                        return t;
                    }() &&
                    skipped++ < 24)
                    logf("card", "glass: exact second full cover omitted VI=%u", viRetraceCount());
                return true;
            }
            if (glassAlpha && rgba && count == 4 && w == 8 && h == 8 && fmt == 6 && s_bp[0x40] == 0x0F &&
                s_bp[0x41] == 0x4AD && (panel || full)) {
                cardGlassPatched.assign(p, p + len);
                // The original black full-screen fade becomes a panel-sized quad with the same
                // native vertex attributes and 70% of the original animated opacity.
                bool narrowed = false;
                if (full && glassPanel && lo == 0x2200 && A == 0x58F77006 && off == 4 && (vcol >> 8) == 0) {
                    const float* m = &s_xfMtx[(s_cpMtxA & 0x3F) * 4];
                    const float sx = asFloat(s_xfProj[0]) * m[0], sy = asFloat(s_xfProj[2]) * m[5];
                    const float ox = asFloat(s_xfProj[0]) * m[3] + asFloat(s_xfProj[1]);
                    const float oy = asFloat(s_xfProj[2]) * m[7] + asFloat(s_xfProj[3]);
                    const bool axis = std::abs(m[1]) < 1e-5f && std::abs(m[4]) < 1e-5f && std::abs(sx) > 1e-6f &&
                                      std::abs(sy) > 1e-6f;
                    if (axis) {
                        const float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
                        bool ok = true;
                        for (u32 i = 0; i < count; i++) {
                            u8* d = cardGlassPatched.data() + 3 + i * vs;
                            const float vx = sx * float(s16(be16(d))) + ox, vy = sy * float(s16(be16(d + 2))) + oy;
                            const long nx = std::lround(((vx < cx ? -.619f : .865f) - ox) / sx);
                            static const bool oldExtent = envFlag("MGSTT_CARD_OLD_GLASS_EXTENT");
                            const float bottom = oldExtent ? -.452f : -.606f, top = oldExtent ? .607f : .806f;
                            const long ny = std::lround(((vy < cy ? bottom : top) - oy) / sy);
                            if (nx < -32768 || nx > 32767 || ny < -32768 || ny > 32767) {
                                ok = false;
                                break;
                            }
                            d[0] = u8(u16(nx) >> 8);
                            d[1] = u8(nx);
                            d[2] = u8(u16(ny) >> 8);
                            d[3] = u8(ny);
                        }
                        float bx0, bx1, by0, by1;
                        narrowed = ok && drawExtent(cardGlassPatched.data(), len, bx0, bx1, &by0, &by1, true) &&
                                   std::abs(bx0 + .619f) < .015f && std::abs(bx1 - .865f) < .015f &&
                                   std::abs(by0 + (envFlag("MGSTT_CARD_OLD_GLASS_EXTENT") ? .452f : .606f)) < .015f &&
                                   std::abs(by1 - (envFlag("MGSTT_CARD_OLD_GLASS_EXTENT") ? .607f : .806f)) < .015f;
                        if (!narrowed) cardGlassPatched.assign(p, p + len);
                    }
                }
                for (u32 i = 0; i < count; i++) {
                    u8& alpha = cardGlassPatched[3 + i * vs + off + 3];
                    static const bool transitionProbe = envFlag("MGSTT_SAVE_MENU_CONTINUOUS");
                    const bool ready = cardGlassShown() || (saveLoadingPhase() > 0 && cardTitleLoadActive());
                    alpha =
                        (panel || narrowed) && (!transitionProbe || ready) ? u8((u32(alpha) * 179u + 127u) / 255u) : 0;
                }
                if (narrowed) {
                    static unsigned n = 0;
                    if ([] {
                            static const bool t = envFlag("MGSTT_CARD_GLASS_TRACE");
                            return t;
                        }() &&
                        n++ < 24)
                        logf("card", "glass: native full cover narrowed to save window at 179/255 alpha, VI=%u",
                             viRetraceCount());
                }
                p = cardGlassPatched.data();
                static unsigned modified = 0;
                if ([] {
                        static const bool t = envFlag("MGSTT_CARD_GLASS_TRACE");
                        return t;
                    }() &&
                    modified++ < 24)
                    logf("card", "solid alpha: %s original=%u new=%u VI=%u", panel ? "panel" : "full cover", va,
                         drawVertexAlpha(p, len), viRetraceCount());
            }
        }
    }
    return false;
}

void patchGameSaveGlass(const u8*& p, u32 len, std::vector<unsigned char>& gameSavePatched) {
    if (len >= 3 && be16(p + 1) == 8 && s_xfProj[6] != 0 && s_bp[0x40] == 0x0F && s_bp[0x41] == 0x4AD &&
        s_vcdLo == 0x2200 && projectionKnown() && gameSaveGlassOn()) {
        const u32 order = s_bp[0x28], im = (order & 0x40) ? s_bp[texRegBase(order & 7) + 8] : 0;
        const u32 A = s_vatA[p[0] & 7], count = 8, vs = (len - 3) / count;
        const u32 off = unsigned(__builtin_popcount(s_vcdLo & 0x1FFu)) +
                        (((s_vcdLo >> 9) & 3) == 1 ? ((A & 1) ? 3u : 2u) * compSize((A >> 1) & 7) : 0);
        float x0 = 0, x1 = 0, y0 = 0, y1 = 0;
        if ((im & 0xFFFFFF) == (7u | (7u << 10) | (6u << 20)) && (len - 3) % count == 0 && ((A >> 14) & 7) == 5 &&
            off + 4 <= vs && drawExtent(p, len, x0, x1, &y0, &y1, true) && x0 > -1.1f && x1 < 1.1f && y0 > -1.1f &&
            y1 < 1.1f) {
            const u32 va = drawVertexAlpha(p, len);
            // the mark and the glass first (under the window's frame and its rows), faded with the frame (an
            // outline only: the line the window opens from is one too, kept without glass)
            if (x1 - x0 > .3f && y1 - y0 > .05f) gameSaveBackdrop(x0, x1, y0, y1, std::min(1.f, float(va) / 128.f));
            gameSavePatched.assign(p, p + len);
            for (u32 i = 0; i < count; i++) {
                u8* col = gameSavePatched.data() + 3 + i * vs + off;
                const u32 a = col[3];
                col[0] = 70, col[1] = 210, col[2] = 150, col[3] = u8(std::min(255u, a * 3u / 2u));
            }
            p = gameSavePatched.data();
        }
    }
}

// The title scene's 196-vertex picture grid (the 512x448 scene copy, opaque) stops at y -0.96: the bottom 9 of
// 448 lines keep the zoomed echo layers drawn under it, a darker band with the snakes offset. The game's black
// cover hides it; the memory card LOAD glass shows the scene, and at high resolutions the band reads as a
// horizontal line across the screen. The grid's lowest row is stretched to the screen's edge.
// MGSTT_TITLE_GRID_FILL=0: as it was (counter-proof).
void patchTitleGrid(const u8*& p, u32 len, std::vector<unsigned char>& titleGridPatched) {
    if (static const bool gridFill =
            !rt::envGet("MGSTT_TITLE_GRID_FILL") || atoi(rt::envGet("MGSTT_TITLE_GRID_FILL")) != 0;
        gridFill && len >= 3 && be16(p + 1) == 196 && s_xfProj[6] != 0 && (s_bp[0x41] & 0xFFFFFF) == 0x300E &&
        (s_bp[0x40] & 0xFFFFFF) == 0x17 && !(s_vcdLo & 1) && ((s_vcdLo >> 9) & 3) == 1 && gameInTitle() &&
        projectionKnown()) {
        const u32 order = s_bp[0x28], im = (order & 0x40) ? s_bp[texRegBase(order & 7) + 8] : 0;
        const u32 count = 196, vs = (len - 3) / count, A = s_vatA[p[0] & 7];
        const u32 off = u32(__builtin_popcount((s_vcdLo >> 1) & 0xFF));
        const float* m = &s_xfMtx[(s_cpMtxA & 0x3F) * 4];
        float x0 = 0, x1 = 0, y0 = 0, y1 = 0;
        if ((im & 0xFFFFFF) == (511u | (447u << 10) | (6u << 20)) && ((A >> 1) & 7) == 3 && vs >= off + 4 &&
            std::abs(m[4]) < 1e-5f && std::abs(m[6]) < 1e-5f && drawExtent(p, len, x0, x1, &y0, &y1) && x0 < -.98f &&
            x1 > .98f && y0 > -.975f && y0 < -.94f && y1 > .98f) {
            const float frac = float(1u << ((A >> 4) & 0x1F));
            const float sy = asFloat(s_xfProj[2]) * m[5] / frac;
            const float oy = asFloat(s_xfProj[2]) * m[7] + asFloat(s_xfProj[3]);
            if (std::abs(sy) > 1e-9f) {
                titleGridPatched.assign(p, p + len);
                bool moved = false;
                for (u32 i = 0; i < count; i++) {
                    u8* d = titleGridPatched.data() + 3 + i * vs + off + 2;  // (the position's y)
                    if (sy * float(s16(be16(d))) + oy > y0 + .005f) continue;  // (the lowest row only)
                    const long q = std::lround((-1.002f - oy) / sy);
                    if (q < -32768 || q > 32767) {
                        moved = false;
                        break;
                    }
                    d[0] = u8(u16(q) >> 8);
                    d[1] = u8(q);
                    moved = true;
                }
                if (moved) p = titleGridPatched.data();
            }
        }
    }
}

// The flat draws of the title, the memory card and the save list, some of them changed. True: the draw is left out.
bool patchFlatDraw(const u8*& p, u32 len, std::vector<u8>& cardGlass, std::vector<u8>& gameSave,
                   std::vector<u8>& titleGrid) {
    static const bool glassOn = cardGlassProbe();
    static const bool glassTrace = envFlag("MGSTT_CARD_GLASS_TRACE");
    static const bool glassAlpha = envFlag("MGSTT_SAVE_MENU_GLASS_ALPHA");
    static const bool glassCover = envFlag("MGSTT_SAVE_MENU_SECOND_COVER");
    static const bool glassPanel = envFlag("MGSTT_SAVE_MENU_PANEL");
    if (patchCardGlass(p, len, cardGlass, glassOn, glassTrace, glassAlpha, glassCover, glassPanel)) return true;
    if (glassTrace && cardTitleLoadActive()) {
        static std::unordered_set<u64> seen;
        const u32 order = s_bp[0x28];
        const u32 im = (order & 0x40) ? s_bp[texRegBase(order & 7) + 8] : 0;
        const u64 key = (u64(im & 0xFFFFFF) << 32) | ((u64(s_bp[0x41] & 0xFFFFFF) << 1)) | (order & 0x40 ? 1 : 0);
        if (seen.size() < 150 && seen.insert(key).second)
            logf("card", "glass draw: tex=%ux%u fmt=%u textured=%d depth=%06X blend=%06X len=%u verts=%u",
                 (im & 0x3FF) + 1, ((im >> 10) & 0x3FF) + 1, (im >> 20) & 15, !!(order & 0x40), s_bp[0x40] & 0xFFFFFF,
                 s_bp[0x41] & 0xFFFFFF, len, be16(p + 1));
    }
    // (see gameSaveGlassOn) the save list in play: its window in the codec's green glass, FOXHOUND under it
    patchGameSaveGlass(p, len, gameSave);
    patchTitleGrid(p, len, titleGrid);
    return false;
}

// a draw command: what the port changes in it, then Aurora's
// skipping a cinematic (hle_game.cpp): the game runs flat out and nothing is drawn
//
// A picture has some 6,000 draws and nearly all of them are the world's, in perspective. What concerns menus, words, the Codec
// and the title is looked for in the flat ones only; the diagnostics' switches are read once for all.
bool drawsWatched() {
    static const bool on = [] {
        for (const char* name :
             {"MGSTT_CODEC_LIVE_DRAWLOG", "MGSTT_PRE_FB_SKIP", "MGSTT_CAPTION_LAYOUT_TRACE", "MGSTT_OPT_DRAW_LOG"})
            if (envFlag(name)) return true;
        return false;
    }();
    return on;
}

// A draw of the texture's own colour, over what was there: one TEV stage that lets it through, no blending; the game's
// words back after it
struct PictureWhole {
    bool on;
    explicit PictureWhole(bool wanted) : on(wanted && s_bpMask == 0xFFFFFF) {
        if (!on) return;
        put(0x00, s_bp[0x00] & ~0x3C00u);  // (one stage)
        put(0xC0, 0x08FFF8);  // (colour: the texture's)
        put(0xC1, (s_bp[0xC1] & 0xFu) | 0x08FFC0);  // (alpha: the same; the swap tables stay)
        put(0x41, (s_bp[0x41] & ~0x7E0u) | 0x100u | 1u);  // (one, zero)
    }
    ~PictureWhole() {
        if (!on) return;
        for (const u8 reg : {u8(0x00), u8(0xC0), u8(0xC1), u8(0x41)}) put(reg, s_bp[reg]);
    }
    PictureWhole(const PictureWhole&) = delete;
    PictureWhole& operator=(const PictureWhole&) = delete;
    static void put(u8 reg, u32 value) {
        fifo::write_u8(0x61);
        fifo::write_u32(u32(reg) << 24 | (value & 0xFFFFFFu));
    }
};

void onDraw(const u8* p, u32 len, u8 op) {
    if (cinematicSkip() || s_leftOut) return;
    if (skipDraw(op)) [[unlikely]]
        return;
    const bool flat = projectionKnown() && s_xfProj[6] != 0;
    if (flat && nativeOptionsLayer()) return;
    // identify only the title-load scene's small solid-fill textures.
    // Trace geometry, vertex colors and blend. No global texture removal.
    std::vector<u8> cardGlassPatched;
    std::vector<u8> titleGridPatched;  // (below: the title scene's grid down to the screen's edge)
    std::vector<u8> gameSavePatched;
    if (flat && patchFlatDraw(p, len, cardGlassPatched, gameSavePatched, titleGridPatched)) return;
    const bool snapshot = s_codecSnapshotAddr && samplesCodecSnapshot();
    if (snapshot) codecNativeNote();  // (the Codec's screen this frame: codecCenterClip)
    if (snapshot && realtimeCodecOwnsCall()) {  // (the live Codec - the game's picture behind it)
        codecLayerStart();
        // (with the draw trigger let go the world is drawn and the codec's background texture is
        // copied from it each frame - its quad shows the live game; MGSTT_CODEC_LIVE_SKIP_BG=1 leaves it out)
        // (with the world's channel let go the whole scene is drawn under it, as in play - the quad, drawn
        // over it half transparent, dimmed and blurred the live game: live, it is left out; MGSTT_CODEC_LIVE_SKIP_BG=0
        // keeps it)
        static const bool skipBg =
            !(rt::envGet("MGSTT_CODEC_LIVE_SKIP_BG") && rt::envGet("MGSTT_CODEC_LIVE_SKIP_BG")[0] == '0');
        if (skipBg && realtimeCodecLive() && !realtimeCodecOverPicture()) return;
    }
    // (over a scene's last picture that quad is the picture: whole and as bright as the scene was, where the Codec's
    // screen has it at a third for a background)
    const PictureWhole whole(snapshot && flat && realtimeCodecOverPicture() && be16(p + 1) == 4);
    if (drawsWatched()) [[unlikely]] {
        codecLayerLog(p, len);
        openingCardTrace(p, len);
        optionsDrawLog(p, len);
        if (preIntroFeedbackSkip(p)) return;
    }
    codecFaceNote();
    if ((op & 0xF8) == 0x80 && preIntroFogBackdrop(p, len)) return;
    if (flat && tapeMark(p, len)) return;  // (the briefing without its tape)
    if (flat && nativeCaption(p, len)) return;
    const int ring = s_dropWindow || s_screenSpaceAllWindow ? ringKind(p, len) : 0;
    s_ringDraw = ring == 1;
    s_scopeDraw = ring >= 2;  // (kept at 4:3: a scope's and a mask's pieces)
    if (s_ringDraw) s_ringDraws++;
    if (ring == 2 || ring == 3) s_scopeDraws++;
    if (ring == 4 || ring == 5) s_maskDraws++;
    if (s_ringDraw && s_dropWindow) return;  // (hle_OverlayDraw: the crawl view's ring left out)
    if (s_seamPending && !isTileDraw()) seamBlend();  // the background is complete
    if (projectionKnown()) s_xfProj[6] == 0 ? s_sceneEnd.world() : s_sceneEnd.flat();
    aoBeforeDraw();  // (light and shadows, once the scene is complete)
    pictureBeforeDraw();  // (a cutscene made again: the same moment, over them)
    snowBeforeDraw();  // (the heliport's snow, the same moment)
    paintBeforeDraw();  // (light painted into the world)
    if (flat || s_screenSpaceSent) screenSpace2D();
    if (s_fillWindow || s_fillSent) fillScreen();
    prepareArrays(p);
    prepareTextures();
    // Aurora merges consecutive draws with unchanged state. That broke on this game's
    // empty/short strips until Aurora patch 0005; MGSTT_NO_MERGE=1 makes every draw stand alone
    // again (a TLUT load into slot 1023, none, is always handled and dirties the textures).
    static const bool allowMerge = !envFlag("MGSTT_NO_MERGE");
    if (!allowMerge && s_bpMask == 0xFFFFFF) {
        fifo::write_u8(0x61);
        fifo::write_u32(0x650003FFu);
    }
    OrthoAdjustment titleAdjustment;
    std::vector<u8> extrasPatched;
    if (titleScreenUp()) p = titleExtrasWatch(p, len, extrasPatched);
    const bool titleLabel =
        flat && (titleLabelProjection(p, len, titleAdjustment) || openingCardProjection(p, len, titleAdjustment) ||
                 optionsHiddenDraw(titleAdjustment) || optionsRowProjection(p, len, titleAdjustment));
    if (titleLabel) sendProjection(0.f, false, 0.f, &titleAdjustment);
    if (!titleLabel && codecLayerHidden()) return;  // (the live call frozen by a chase: its pieces not drawn)
    const bool codecClip = flat && !titleLabel && (codecLayerClip(p, len) || codecCenterClip(p, len));
    if (ring == 3 || ring == 5) {
        u8 q[3 + 4 * 12];
        memcpy(q, p, sizeof q);
        if (ring == 3) pushScopeOuter(q);
        else pushMaskSides(q);
        fifo::write_data(q, sizeof q);
    } else {
        fifo::write_data(p, len);
    }
    fifo::finish_draw();
    if (titleLabel) sendProjection();
    if (codecClip) {
        sendScissor();
        sendProjection();
    }
    if (flat) skyAfterDraw(p, len);  // (the heliport's night sky)
    tileDraw(p, len);
    if (flat) xwingDraw(p, len);
    else cardFill(p, len);
}

void holdPicture(u32 dest, bool& completes, bool& hiddenPicture, bool& splitCardPacket) {
    if (completes) {
        const u32 flips = viFlipCount();
        hiddenPicture = dest == s_lastPictureDest && flips == s_lastPictureFlips && dest != viFrontBuffer() &&
                        s_hiddenRun < 120 && s_frameDraws < 40000;
        s_lastPictureDest = dest;
        s_lastPictureFlips = flips;
        // the memory card list being set up as ten a page: its pictures stay
        // unpresented the same way (hle_game.cpp cardHoldPicture: the ready-page hold)
        const bool cardHold = !hiddenPicture && s_hiddenRun < 120 && s_frameDraws < 40000 && cardHoldPicture();
        // Leaving a stage the game renders on into the hidden
        // XFB (held above: area17a's last frames, 217 draws, then 67-draw ones), then flips to the next stage's
        // first frame - 69 draws, the disc change's logo still at no opacity over a background in the old
        // stage's colour (RGB 15, 22, 23): one flat grey picture between the black ones; the next frames of the
        // new stage are black (at "loading stage disk1"; the copies do
        // not clear: the grey is drawn). The first picture after a hidden run, with under 100 draws since the
        // copy before, is held once the same way: the next one, the new stage's own, replaces it.
        // OPT-IN (MGSTT_STAGE_GREY_HOLD=1): held and painted black, the grey still showed - the new
        // stage draws the old colour for more than one picture (below the burst's 0.1 s); not a fix yet.
        static const bool greyHoldOn =
            rt::envGet("MGSTT_STAGE_GREY_HOLD") && atoi(rt::envGet("MGSTT_STAGE_GREY_HOLD")) != 0;
        const bool stageEnd = !cardHold && !hiddenPicture && s_hiddenRun > 0 && s_hiddenRun < 120 && !s_greyHeld &&
                              s_hiddenRunInPlay && s_frameDraws - s_drawsAtLastCopy < 100;
        const bool greyFirst = greyHoldOn && stageEnd;
        // (diagnosis) MGSTT_GX_DUMP_STAGE=1: the 8 pictures from that one on, every GX command (build/gx_frame_<n>.txt)
        if (static const bool dumpStage = envFlag("MGSTT_GX_DUMP_STAGE");
            dumpStage && stageEnd && !s_dump && s_dumpFrame == ~0ull) {
            s_dumpFrame = s_frames;
            s_dumpCount = 8;
            logf("gfx", "stage end: dumping pictures %llu-%llu", (unsigned long long)s_frames,
                 (unsigned long long)(s_frames + 7));
        }
        if (cardHold) {
            if (s_hiddenRun == 0) s_hiddenRunInPlay = false;
            s_hiddenRun++;
            static const bool packetSplit = envFlag("MGSTT_SAVE_MENU_PACKET_SPLIT");
            splitCardPacket = packetSplit && s_xfb && gameInTitle() && (s_hiddenRun % 4 == 0 || s_frameDraws >= 2000);
            completes = false;
        } else if (hiddenPicture) {
            if (s_hiddenRun == 0) s_hiddenRunInPlay = gameInPlay();
            if (s_hiddenRun++ == 0 && (s_hiddenRuns++ == 0 || s_copyLog))
                logf(
                    "gfx",
                    "pictures copied into an XFB the VI does not show (%08X, no flip since the last one): not presented",
                    dest);
            // The game renders on like this for up to a second (a cutscene's end, the Dock's arrival before
            // its first call: dozens of pictures of ~1700 draws): in one Aurora frame they filled its vertex buffer
            // (10 MB) and ~1900 draws were dropped - the first picture shown after them came out with
            // pieces missing. Every second hidden picture (or 2000 draws) goes to the GPU as a packet of
            // its own, not presented, the EFB kept (the save list's split, below). MGSTT_HIDDEN_SPLIT=0: off.
            static const bool hiddenSplit =
                !(rt::envGet("MGSTT_HIDDEN_SPLIT") && rt::envGet("MGSTT_HIDDEN_SPLIT")[0] == '0');
            splitCardPacket = hiddenSplit && s_xfb && (s_hiddenRun % 2 == 0 || s_frameDraws >= 2000);
            if (splitCardPacket) {
                static unsigned told = 0;
                if (told++ < 6)
                    logf("gfx", "hidden pictures: %u draws sent unpresented after %u of them", s_frameDraws,
                         s_hiddenRun);
            }
            completes = false;
        } else if (greyFirst) {
            s_greyHeld = true;
            s_hiddenRun++;
            blackFill();  // (the held grey would stay in the EFB under the next picture: the copies do not clear)
            static int told = 0;
            if (told++ < 20)
                logf("gfx", "first picture after a stage's hidden frames (%u draws, after %u hidden): held",
                     s_frameDraws - s_drawsAtLastCopy, s_hiddenRun);
            completes = false;
        } else {
            s_hiddenRun = 0;
            s_greyHeld = false;
        }
    }
}

void logCopy(u32 v, bool disp, u32 dest, u32 stride, u32 h, u32& line, u32& lines, bool shown, bool clears,
             bool repeated, bool completes, bool hiddenPicture) {
    if (static const bool on = envFlag("MGSTT_SKY_FRAMES"); on && disp) {
        char b[64];
        snprintf(b, sizeof b, "copy@%u(line %u h %u%s%s) ", s_frameDraws, line, h, completes ? " ends" : "",
                 hiddenPicture ? " hidden"
                 : repeated    ? " repeat"
                               : "");
        s_skyFrameNote += b;
    }
    if (!disp && s_copyLog &&
        (gameInPlay() || s_hiddenRun > 0))  // (diagnosis: the screen grabs - EFB to texture - in play)
        logf(
            "gfx",
            "texture copy src %u,%u %ux%u -> %08X fmt %u, clear %d colour %02X%02X%02X (%u draws in the frame, %u since "
            "the last display copy)",
            s_bp[0x49] & 0x3FF, (s_bp[0x49] >> 10) & 0x3FF, (s_bp[0x4A] & 0x3FF) + 1, ((s_bp[0x4A] >> 10) & 0x3FF) + 1,
            dest, (v >> 4) & 0xF, int(clears), s_bp[0x4F] & 0xFF, (s_bp[0x50] >> 8) & 0xFF, s_bp[0x50] & 0xFF,
            s_frameDraws, s_frameDraws - s_drawsAtLastCopy);
    if (disp && s_copyLog)
        logf("gfx",
             "display copy src %u,%u %ux%u stride %u -> %08X: %s line %u of %u (%u draws in the frame, %u since the "
             "last copy; %s%s%s; clear %d colour %02X%02X%02X, the last %06X; front %08X, hidden run %u)",
             s_bp[0x49] & 0x3FF, (s_bp[0x49] >> 10) & 0x3FF, (s_bp[0x4A] & 0x3FF) + 1, h, stride, dest,
             shown ? "XFB" : "not in XFB", line, lines, s_frameDraws, s_frameDraws - s_drawsAtLastCopy,
             completes ? "completes" : "open", hiddenPicture ? " hidden" : "", repeated ? " repeat" : "", int(clears),
             s_bp[0x4F] & 0xFF, (s_bp[0x50] >> 8) & 0xFF, s_bp[0x50] & 0xFF, s_lastCopyClear & 0xFFFFFF,
             viFrontBuffer(), s_hiddenRun);
}

// the pictures around a stage load: how many draws,
// the copy's clear colour (BP 0x4F/0x50) and the VI's lines - what the grey is (first 60 thin pictures, and every
// one while MGSTT_THIN_LOG=1)
void logThinPicture(u32 dest, u32& line, bool clears, bool completes) {
    if (completes && s_frameDraws < 64) {
        static int told = 0;
        static const bool all = envFlag("MGSTT_THIN_LOG");
        // (the 60 were spent on the boot's black pictures, before any room change: in play only)
        if ((told < 60 && gameInPlay()) || all) {
            told++;
            logf(
                "gfx",
                "thin picture: %u draws, copy clear %02X%02X%02X%02X (rgba), clears %d, VI lines %u, dest %08X line %u",
                s_frameDraws, s_bp[0x4F] & 0xFF, (s_bp[0x50] >> 8) & 0xFF, s_bp[0x50] & 0xFF, (s_bp[0x4F] >> 8) & 0xFF,
                int(clears), viXfbLines(), dest, line);
        }
    }
}

void closePacket(bool splitCardPacket) {
    if (splitCardPacket && s_inFrame) {
        // Submit real GX work in a bounded packet, preserving guest EFB contents,
        // but do not present a partial/vanilla list or count an extra frame.
        const u32 draws = s_frameDraws;
        AuroraCardPacketNoPresent();
        mods::textureFrame(false);
        aurora_end_frame();
        mods::textureFrame(true);
        s_inFrame = false;
        s_frameDraws = 0;
        s_frameWorldDraws = 0;
        s_drawsAtLastCopy = 0;
        s_topCopied = false;
        s_hasDisplayCopy = false;
        static unsigned told = 0;
        if ([] {
                static const bool t = envFlag("MGSTT_CARD_GLASS_TRACE");
                return t;
            }() &&
            told++ < 40)
            logf("card", "bounded hidden packet: %u draws, %u held pictures; no present", draws, s_hiddenRun);
    }
}

void onCopy(const u8* p, u32 len, u32 v) {
    if (s_leftOut) {  // (neither its draws nor its copies: the next one finds all as the last one drawn left it)
        u32 line = 0, lines = 0;
        const u32 h = ((s_bp[0x4A] >> 10) & 0x3FF) + 1;
        if ((v & (1u << 14)) && viLocateCopy((s_bp[0x4B] & 0xFFFFFF) << 5, (s_bp[0x4D] & 0x3FF) * 32, line, lines)) {
            if (line + h >= lines || (line == 0 && s_leftOutTop)) pictureCounted();
            else if (line == 0) s_leftOutTop = true;
        }
        return;
    }
    if (s_seamPending) seamBlend();  // before the copy takes the background
    const bool disp = v & (1u << 14);
    // A display copy makes a picture only if it lands in the frame buffer the VI scans
    // out (front or back). The game builds each 640x450 XFB from two 640x226 copies
    // (top and bottom halves rendered in separate EFB passes), and also uses display
    // copies into a scratch buffer just to clear EFB bands: those go to Aurora as
    // texture copies, which keeps the clear without touching the picture.
    const u32 dest = (s_bp[0x4B] & 0xFFFFFF) << 5, stride = (s_bp[0x4D] & 0x3FF) * 32;
    const u32 h = ((s_bp[0x4A] >> 10) & 0x3FF) + 1;
    u32 line = 0, lines = 0;
    const bool shown = disp && viLocateCopy(dest, stride, line, lines);
    const bool clears = v & (1u << 11);
    // A repeat updates the other XFB for CPU reads without presenting another frame.
    const bool repeated = shown && s_efbFresh && s_frameDraws == 0;
    if (shown && !repeated) {  // (what is not in yet goes in before the copy takes the pass)
        aoAtCopy();
        snowAtCopy();
        paintAtCopy();
        pictureAtCopy(s_bp[0x49] & 0x3FF, (s_bp[0x49] >> 10) & 0x3FF, (s_bp[0x4A] & 0x3FF) + 1, h, line, lines);
        s_sceneEnd.copied();
    } else if (!disp) pictureBeforeGrab((s_bp[0x4A] & 0x3FF) + 1, h);
    if (repeated) {
        if (s_recopies++ == 0 || s_copyLog)
            logf("gfx", "display copy to %08X of the picture just shown (nothing drawn since): not shown again", dest);
    }
    // Reaching the bottom completes the frame. So does a second copy to the top (a
    // frame that never reached the bottom was a whole picture after all), which bounds
    // how many game frames can pile into one of Aurora's. A mode change can copy
    // its first 304-line frame while the VI still scans 450 lines (the new VI setup
    // lands at the next retrace), the second into an XFB the VI does not show yet, and
    // only the third completes: ~54,000 draws in one frame (Aurora patch 0018).
    bool completes = shown && !repeated && (line + h >= lines || (line == 0 && s_topCopied));
    if (shown && !repeated && line == 0) s_topCopied = true;
    // A complete picture copied into the XFB the last one went to, with the VI pointed
    // nowhere else since and not showing that XFB: the earlier one never reached the
    // screen, and this one does only if a flip follows. The Twin Snakes renders on through
    // a stage load without flipping (the VI held the logo's last frame for half a second):
    // the logo's fading frames and two frames of the new stage, drawn before its fade-in,
    // went to the hidden XFB, and presented, the stage's frames flashed on screen. Such
    // pictures stay in the Aurora frame unpresented (the next one shown replaces them), up
    // to a bound that keeps one Aurora frame from growing without end.
    bool hiddenPicture = false;
    bool splitCardPacket = false;
    holdPicture(dest, completes, hiddenPicture, splitCardPacket);
    // An unseen run (cinematicSkip: a cut, a scene looked for) draws nothing, so no picture is ever complete and
    // one Aurora frame stayed open for all of it, every command and texture load in it: 23 GB after minutes
    // (23/12, 115 s without a frame). Every 30th copy closes it as a packet, not presented, the EFB kept.
    if (disp && s_xfb && !splitCardPacket && cinematicSkip()) {
        static u32 unseen = 0;
        splitCardPacket = ++unseen % 30 == 0;
    }
    logCopy(v, disp, dest, stride, h, line, lines, shown, clears, repeated, completes, hiddenPicture);
    if (disp) {  // (the grey between rooms, above: what the next game frame starts from)
        if (clears) s_lastCopyClear = ((s_bp[0x4F] & 0xFFu) << 16) | (s_bp[0x50] & 0xFFFFu);
        s_drawsAtLastCopy = s_frameDraws;
    }
    static const bool presentAtTexCopy = rt::envGet("MGSTT_NO_XFB") && atoi(rt::envGet("MGSTT_NO_XFB")) == 2;
    if (!disp && presentAtTexCopy) {  // debugging: show the EFB as a texture copy sees it
        endFrame();
        ensureFrame();
    }
    if (disp && !shown) {
        const u32 tex = v & ~(1u << 14);
        prepareCopy(tex);
        fifo::write_u8(0x61);
        fifo::write_u32(0x52000000u | tex);
        fifo::publish();
        if (clears) s_efbFresh = false;
        return;
    }
    if (clears) s_efbFresh = false;
    else if (completes || hiddenPicture) s_efbFresh = true;
    logThinPicture(dest, line, clears, completes);
    if (completes && !s_xfb) {  // present the EFB as it is before the copy clears it
        endFrame();
        ensureFrame();
    }
    if (shown && lines != s_xfbLines) {
        s_xfbLines = lines;
        applyLetterboxFill();
    }
    if (shown) {
        s_hasDisplayCopy = true;
        aur(GX_AURORA_SET_XFB_ADDRESS);
        fifo::write_u32(dest - line * stride);
        fifo::write_u8(repeated);
        aur(GX_AURORA_LOAD_DISP_COPY_DST);
        fifo::write_u32(line);
        fifo::write_u32(lines);
    }
    prepareCopy(v);
    fifo::write_data(p, len);
    fifo::publish();
    closePacket(splitCardPacket);
    if (completes && shown) s_shownXfb.store(dest - line * stride);
    if (completes && s_xfb) endFrame();  // the XFB is complete
    if (completes) pictureCounted();
}

// A write to the unused register that this program's own code brackets a drawing with: not for the GPU (and a pending BP
// mask stays for the game's next write). True when it was one.
bool bridgeMark(u32 raw) {
    const u32 mark = raw & 0xFFFFFE;
    if (mark == kScreenSpaceMagic) {  // hle_TargetingPass
        s_screenSpaceWindow = raw & 1;
        return true;
    }
    if (mark == kCodecObjectMagic) {
        s_codecObject = raw & 1;
        s_codecObjectFrame = s_frames;
        return true;
    }
    if (mark == kFillMagic) {  // hle_CutsceneVideoDraw
        s_fillWindow = raw & 1;
        return true;
    }
    if (mark == kScreenSpaceAllMagic || mark == kDropMagic) {
        // hle_OverlayDraw's bracket (drop: the ring off)
        const bool drop = mark == kDropMagic;
        (drop ? s_dropWindow : s_screenSpaceAllWindow) = raw & 1;
        if (!(raw & 1)) {
            if (s_ringDraws && s_ringDraws < kRingQuadsMin) {
                static int odd = 0;
                if (odd < 3 && ++odd)
                    logf("gfx", "overlay pass: %u ring-like quads (not the crawl view's ring)", s_ringDraws);
            }
            if (s_ringDraws >= kRingQuadsMin) {
                static int logs = 0;
                if (logs < 3 && ++logs)
                    logf("gfx", "crawl view's ring: %u draws (%s)", s_ringDraws, drop ? "left out" : "one layer");
                s_ringSeenAt.store(std::max(viRetraceCount(), 1u), std::memory_order_relaxed);
            }
            if (s_scopeDraws) {
                static int logs = 0;
                if (logs < 3 && ++logs) logf("gfx", "scope mask: %u draws (kept round at 4:3)", s_scopeDraws);
            }
            if (s_scopeDraws) s_scopeSeenAt = std::max(viRetraceCount(), 1u);
            if (s_maskDraws) {
                static int logs = 0;
                if (logs < 3 && ++logs)
                    logf("gfx", "view mask: %u draws (kept at 4:3, its sides to the screen's edges)", s_maskDraws);
                s_maskSeenAt = std::max(viRetraceCount(), 1u);
            }
            s_ringDraws = s_scopeDraws = s_maskDraws = 0;
        }
        return true;
    }
    return false;
}

// (the night sky) the heliport's fog colour (BP 0xF2, the green-grey 0F4242 its
// background has too) becomes a night blue in the ColdNight sky's tones: what is far off
// fades into the night, not into green
void onBpRegister(const u8* p, u32 len) {
    u8 nightFog[5];
    if (p[1] == 0xF2 && len >= 5 && skyNightActive()) {
        memcpy(nightFog, p, 5);
        nightFog[2] = 0x0C, nightFog[3] = 0x16, nightFog[4] = 0x26;
        p = nightFog;
    }
    u8 adjustedFog[5];
    if (len == 5 && (p[1] == 0xEE || p[1] == 0xF1)) {
        const int strength = settings::get().fogStrength;
        if (strength != 100) {
            const u32 value = be32(p + 1);
            const u32 oldBits = (value & 0x000FFFFFu) << 12;
            float coefficient = 0.f;
            memcpy(&coefficient, &oldBits, sizeof coefficient);
            coefficient *= float(strength) * 0.01f;
            u32 newBits = 0;
            memcpy(&newBits, &coefficient, sizeof newBits);
            u32 next = (value & 0xFFF00000u) | (newBits >> 12);
            if (!strength && p[1] == 0xF1) next &= ~0x00F00000u;
            adjustedFog[0] = 0x61;
            adjustedFog[1] = p[1];
            adjustedFog[2] = u8(next >> 16);
            adjustedFog[3] = u8(next >> 8);
            adjustedFog[4] = u8(next);
            p = adjustedFog;
        }
    }
    const u32 raw = be32(p + 1);
    const u8 reg = u8(raw >> 24);
    if (reg == kScreenSpaceMarker && bridgeMark(raw)) return;
    if (reg == 0xFE) {
        s_bpMask = raw & 0xFFFFFF;
        fifo::write_data(p, len);
        return;
    }
    const u32 v = (s_bp[reg] & ~s_bpMask) | (raw & s_bpMask & 0xFFFFFF);
    s_bpMask = 0xFFFFFF;
    s_bp[reg] = v;
    // BP E2/E3 share their addresses with K1. Only the colour writes supply caption tint and fade.
    if (reg == 0xe2 && !(v & 0x800000)) s_captionColourRA = v;
    if (reg == 0xe3 && !(v & 0x800000)) s_captionColourBG = v;
    s_bpValid.set(reg);
    if ((reg >= 0x80 && reg <= 0x9B) || (reg >= 0xA0 && reg <= 0xBB)) {
        const u32 idx = reg & 0x1F;
        if (idx < 0x1C) s_texDirty |= u8(1u << ((idx & 3) + (reg >= 0xA0 ? 4 : 0)));
    } else if (reg == 0x59) {
        // Scissor box offset. Hardware: field = (offset + 340) / 2, and both the scissor
        // box and the primitives move by -offset in the EFB. Aurora only moves its scissor,
        // by 2 * a 9-bit signed field (its GXSetScissorBoxOffset writes (offset - 342) / 2),
        // which cannot hold this game's offsets (the bottom-half pass uses 238). So Aurora
        // always gets the fixed bias (-340) and the bridge applies the offset itself: to the
        // scissor box and viewport.
        const s32 offX = s32(2 * (v & 0x3FF)) - 340, offY = s32(2 * ((v >> 10) & 0x3FF)) - 340;
        if (offX != s_boxOffX || offY != s_boxOffY || !s_boxBiasSent) {
            s_boxOffX = offX;
            s_boxOffY = offY;
            s_boxBiasSent = true;
            const u32 f = (0u - 170u) & 0x3FF;
            bpFull(0x59000000u | (f << 10) | f);
            sendScissor();
            sendViewport();
            sendProjection();
        }
        return;
    } else if (reg == 0x20 || reg == 0x21) {  // scissor box: moved by the box offset
        sendScissor();
        return;
    } else if (reg == 0x65) {  // TLUT load into TMEM: remember it, bind at draw time
        s_tlutLoads[v & 0x3FF] = {(s_bp[0x64] & 0x1FFFFF) << 5, ((v >> 10) & 0x7FF) * 16};
        s_tlutEpoch++;
        return;
    } else if (reg == 0x52) {
        onCopy(p, len, v);
        return;
    }
    // Debugging: MGSTT_GX_OVERRIDE=nocull,zalways,aalways,nofog relaxes per-draw tests to find
    // what rejects missing geometry.
    if (reg == 0x00 || reg == 0x40 || reg == 0xF3 || reg == 0xF1) {
        static const char* const ovr = rt::envGet("MGSTT_GX_OVERRIDE");
        if (ovr) {
            u32 w = v;
            if (reg == 0x00 && strstr(ovr, "nocull") && ((w >> 14) & 3) != 3) w &= ~(3u << 14);  // not CULL_ALL
            if (reg == 0x40 && strstr(ovr, "zalways")) w |= 7u << 1;
            if (reg == 0xF3 && strstr(ovr, "aalways")) w = (w & ~(0xFFu << 16)) | (7u << 16) | (7u << 19);
            if (reg == 0xF1 && strstr(ovr, "nofog")) w &= ~(7u << 21);
            bpFull((u32(reg) << 24) | w);
            return;
        }
    }
    fifo::write_data(p, len);
    // Draw done / draw sync tokens: the game may reuse the memory behind earlier draws once
    // it sees them (Aurora's worker reads arrays and textures when it gets to a draw)
    if ((reg == 0x45 && (v & 2)) || reg == 0x47 || reg == 0x48) gpSync();
}
void setVertexRegister(u32& r, u32 v, u32 formats) {
    if (r == v) return;
    r = v;
    vertexFormatChanged(formats);
}
}  // namespace

// MGSTT_GX_DUMP and the like: the frame asked for, written down command by command
static void dumpTick(const u8* p, u32 len) {
    if (s_dumpAtTb && tbNow() >= s_dumpAtTb && !s_dump) [[unlikely]] {
        s_dumpAtTb = 0;
        if (!s_dumpTimes.empty()) {
            s_dumpAtTb = s_dumpTimes.front();
            s_dumpTimes.erase(s_dumpTimes.begin());
        }
        s_dumpFrame = s_frames + 1;
    }
    if (s_frames >= s_dumpFrame && s_frames < s_dumpFrame + s_dumpCount) [[unlikely]] {
        if (!s_dump) {
            char name[64];
            snprintf(name, sizeof name, "build/gx_frame_%llu.txt", (unsigned long long)s_frames);
            s_dump = fopen(name, "w");
        }
        if (s_dump && s_frames != s_dumpLast) {
            // the frame's starting state: every BP register and the vertex arrays
            fprintf(s_dump, "=== presented frame %llu\nBP state:", (unsigned long long)s_frames);
            for (int r = 0; r < 256; r++) fprintf(s_dump, "%s%02X=%06X", r % 16 ? " " : "\n  ", r, s_bp[r] & 0xFFFFFF);
            fprintf(s_dump, "\nCP arrays:");
            for (int r = 0; r < 16; r++) fprintf(s_dump, " %d:%08X/%u", r, s_arrays[r].base, s_arrays[r].stride);
            fputc('\n', s_dump);
            s_dumpLast = s_frames;
        }
        if (s_dump) dumpCommand(p, len);
    } else if (s_dump) {
        for (const auto& l : s_dumpLoads) {
            fprintf(s_dump, "LATER %08X:", l.addr);
            if (const u8* d = physPtr(l.addr, l.words * 4))
                for (u32 i = 0; i < l.words; i++) fprintf(s_dump, " %08X", be32(d + 4 * i));
            fputc('\n', s_dump);
        }
        s_dumpLoads.clear();
        fclose(s_dump);
        s_dump = nullptr;
        s_dumpFrame = ~0ull;
        logf("gfx", "frames dumped to build/gx_frame_*.txt");
    }
}

void onCommand(const u8* p, u32 len) {
    if (!s_inFrame) ensureFrame();
    if (s_dumpAtTb || s_dump || s_frames >= s_dumpFrame) [[unlikely]]
        dumpTick(p, len);
    const u8 op = p[0];
    if (op >= 0x80 && op < 0xC0) {
        onDraw(p, len, op);
        return;
    }
    switch (op) {
    case 0x08: {  // CP register
        const u8 reg = p[1];
        const u32 v = be32(p + 2);
        s_cp[reg] = v;
        s_cpValid.set(reg);
        if (reg >= 0xA0 && reg <= 0xAF) {  // array base: sent as a host pointer when used
            Array& a = s_arrays[reg - 0xA0];
            if (a.base != (v & 0x03FFFFFF)) {
                a.base = v & 0x03FFFFFF;
                a.sentSize = 0;
            }
            return;
        }
        if (reg >= 0xB0 && reg <= 0xBF) s_arrays[reg - 0xB0].stride = v & 0xFF;
        else if (reg == 0x50) setVertexRegister(s_vcdLo, v, 0xFF);
        else if (reg == 0x60) setVertexRegister(s_vcdHi, v, 0xFF);
        else if ((reg & 0xF8) == 0x70) setVertexRegister(s_vatA[reg & 7], v, 1u << (reg & 7));
        else if ((reg & 0xF8) == 0x80) setVertexRegister(s_vatB[reg & 7], v, 1u << (reg & 7));
        else if ((reg & 0xF8) == 0x90) setVertexRegister(s_vatC[reg & 7], v, 1u << (reg & 7));
        else if (reg == 0x30) s_cpMtxA = v;
        fifo::write_data(p, len);
        return;
    }
    case 0x20:
    case 0x28:
    case 0x30:
    case 0x38: {  // indexed XF load from arrays 12-15
        const u32 n = 12 + (op - 0x20) / 8;
        const u32 idx = be16(p + 1), cnt = (be16(p + 3) >> 12) + 1;
        const u32 stride = s_arrays[n].stride ? s_arrays[n].stride : 4;
        const u32 dst = be16(p + 3) & 0xFFF;
        if (const u8* d = physPtr(s_arrays[n].base + idx * stride, cnt * 4)) {
            for (u32 i = 0; i < cnt && dst + i < kXfShadow; i++) {
                const u32 w = be32(d + 4 * i);
                s_xfMem[dst + i] = w;
                if (n == 12 && dst + i < 256) memcpy(&s_xfMtx[dst + i], &w, 4);  // position matrices
            }
            if (dst < kXfShadow) s_xfBlock[dst] = std::max(s_xfBlock[dst], u16(cnt));
        }
        sendArray(n, idx * stride + cnt * 4);
        fifo::write_data(p, len);
        return;
    }
    case 0x61: {  // BP register
        onBpRegister(p, len);
        return;
    }
    case 0x10: {  // XF register load: shadow the viewport and projection (scissor box offset)
        const u32 hdr = be32(p + 1);
        const u32 addr = hdr & 0xFFFF, cnt = (len - 5) / 4;
        if (addr + cnt <= 0x100) {  // matrices, which is most of them
            for (u32 i = 0; i < cnt; i++) {
                const u32 w = be32(p + 5 + 4 * i);
                s_xfMem[addr + i] = w;
                memcpy(&s_xfMtx[addr + i], &w, 4);
            }
            s_xfBlock[addr] = std::max(s_xfBlock[addr], u16(cnt));  // (the longest: it covers most)
            fifo::write_data(p, len);
            return;
        }
        const bool viewport = addr < 0x1020 && addr + cnt > 0x101A;
        const bool projection = addr < 0x1027 && addr + cnt > 0x1020;
        if (addr < kXfShadow) s_xfBlock[addr] = std::max(s_xfBlock[addr], u16(cnt));  // (the longest: it covers most)
        for (u32 i = 0; i < cnt; i++) {
            const u32 a = addr + i, w = be32(p + 5 + 4 * i);
            if (a < kXfShadow) s_xfMem[a] = w;
            if (a < 0x100) {
                memcpy(&s_xfMtx[a], &w, 4);
            } else if (a >= 0x101A && a <= 0x101F) {
                s_xfVp[a - 0x101A] = w;
                s_viewportWords |= u8(1u << (a - 0x101A));
            } else if (a >= 0x1020 && a <= 0x1026) {
                s_xfProj[a - 0x1020] = w;
                s_projectionWords |= u8(1u << (a - 0x1020));
            }
        }
        const bool moveViewport = viewport && (s_boxOffX || s_boxOffY);
        if (!(moveViewport && addr == 0x101A && cnt == 6)) fifo::write_data(p, len);
        const float oldX = s_projShiftX, oldY = s_projShiftY;
        if (moveViewport) sendViewport();
        // Aurora consumes projection registers as a complete block.
        const bool partialProjection = projection && (addr > 0x1020 || addr + cnt < 0x1027);
        const bool resendProjection =
            projection && (s_projShiftX || s_projShiftY || (partialProjection && (s_boxOffX || s_boxOffY)));
        if (resendProjection || oldX != s_projShiftX || oldY != s_projShiftY) sendProjection();
        return;
    }
    case 0x40:  // CALL_DL: inlined by the CP model
    case 0x00:  // the filler between them
        return;
    default: fifo::write_data(p, len); return;
    }
}

void sendToBack(void* hwnd) {
#if !defined(_WIN32)
    (void)hwnd;  // (a test run there hides its window through SDL or has a display of its own)
#else
    constexpr unsigned SWP_NOSIZE = 0x1, SWP_NOMOVE = 0x2, SWP_NOACTIVATE = 0x10;
    SetWindowPos(hwnd, reinterpret_cast<void*>(1) /* HWND_BOTTOM */, 0, 0, 0, 0,
                 SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
    // Out of the way entirely: left of every monitor and without a taskbar button (a tool
    // window), so a test run cannot be clicked, closed or minimized by someone working at the
    // machine. DWM still renders it, and PrintWindow still captures it. MGSTT_ONSCREEN=1 keeps it
    // visible.
    if (envFlag("MGSTT_ONSCREEN")) return;
    constexpr int GWL_EXSTYLE = -20, SM_XVIRTUALSCREEN = 76, SW_HIDE = 0, SW_SHOWNOACTIVATE = 4;
    constexpr long long WS_EX_TOOLWINDOW = 0x80, WS_EX_APPWINDOW = 0x40000;
    ShowWindow(hwnd, SW_HIDE);  // (the taskbar only drops the button of a hidden window)
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) | WS_EX_TOOLWINDOW) & ~WS_EX_APPWINDOW);
    SetWindowPos(hwnd, reinterpret_cast<void*>(1), GetSystemMetrics(SM_XVIRTUALSCREEN) - 8000, 0, 0, 0,
                 SWP_NOSIZE | SWP_NOACTIVATE);
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
#endif
}

}  // namespace gx_impl
}  // namespace rt::gfx
