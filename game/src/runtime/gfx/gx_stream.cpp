// The GX bridge: the command stream, scissor offsets, screen-space 2D and movies.
// ---------------------------------------------------------------------------------------
// the stream
// ---------------------------------------------------------------------------------------
// MGSTT_GX_DUMP=<frame>[,<count>]: write every command of those presented frames to
// build/gx_frame_<frame>.txt
#include "gx_bridge_internal.h"

namespace rt::gfx {
namespace gx_impl {

FILE* s_dump = nullptr;
u64 s_dumpFrame = ~0ull;
u64 s_dumpCount = 1;  // MGSTT_GX_DUMP=<first>[,<count>]
u64 s_dumpAtTb = 0;  // MGSTT_GX_DUMP=t<seconds>[;t<seconds>...][,<count>]: frames after those times
std::vector<u64> s_dumpTimes;
u64 s_dumpLast = ~0ull;
std::vector<DumpedLoad> s_dumpLoads;

void dumpCommand(const u8* p, u32 len) {
    const u8 op = p[0];
    if (op >= 0x80 && op < 0xC0) {
        const u32 n = be16(p + 1), vs = n ? (len - 3) / n : 0;
        fprintf(s_dump, "DRAW prim %02X fmt %u count %u vsize %u vcd %08X/%08X vat %08X %08X %08X:", op & 0xF8, op & 7,
                n, vs, s_vcdLo, s_vcdHi, s_vatA[op & 7], s_vatB[op & 7], s_vatC[op & 7]);
        for (u32 i = 3; i < len && i < 3 + 4 * vs && i < 67; i++) fprintf(s_dump, " %02X", p[i]);
        fputc('\n', s_dump);
        // Indexed positions: the array and the raw data behind the first indices (offline decoding).
        const u32 posType = (s_vcdLo >> 9) & 3;
        if (posType >= 2 && n && vs) {
            const u32 off = (s_vcdLo & 1) + u32(__builtin_popcount((s_vcdLo >> 1) & 0xFF));
            const Array& a = s_arrays[0];
            fprintf(s_dump, "  POS array %08X stride %u:", a.base, a.stride);
            for (u32 v = 0; v < n && v < 6; v++) {
                const u8* vp = p + 3 + v * vs + off;
                const u32 idx = posType == 2 ? vp[0] : be16(vp);
                fprintf(s_dump, " [%u]", idx);
                const u32 bytes = a.stride && a.stride < 12 ? a.stride : 12;
                if (const u8* d = physPtr(a.base + idx * a.stride, bytes))
                    for (u32 b = 0; b < bytes; b++) fprintf(s_dump, "%02X", d[b]);
            }
            fputc('\n', s_dump);
        }
    } else if (op == 0x61) {
        fprintf(s_dump, "BP %02X = %06X\n", p[1], be32(p + 1) & 0xFFFFFF);
    } else if (op == 0x08) {
        fprintf(s_dump, "CP %02X = %08X\n", p[1], be32(p + 2));
    } else if (op == 0x10) {
        const u32 h = be32(p + 1), cnt = (h >> 16) + 1, addr = h & 0xFFFF;
        fprintf(s_dump, "XF %04X x%u:", addr, cnt);
        for (u32 i = 0; i < cnt && i < 16; i++) {
            const u32 w = be32(p + 5 + 4 * i);
            float f;
            memcpy(&f, &w, 4);
            fprintf(s_dump, " %08X(%g)", w, f);
        }
        fputc('\n', s_dump);
    } else if (op == 0x20 || op == 0x28 || op == 0x30 || op == 0x38) {
        const u32 idx = be16(p + 1), cnt = (be16(p + 3) >> 12) + 1;
        const Array& a = s_arrays[12 + (op - 0x20) / 8];
        fprintf(s_dump, "LOAD_INDX %c idx %u len %u dst %03X from %08X:", 'A' + (op - 0x20) / 8, idx, cnt,
                be16(p + 3) & 0xFFF, a.base + idx * a.stride);
        if (const u8* d = physPtr(a.base + idx * a.stride, cnt * 4))
            for (u32 i = 0; i < cnt; i++) fprintf(s_dump, " %08X", be32(d + 4 * i));
        fputc('\n', s_dump);
        s_dumpLoads.push_back({a.base + idx * a.stride, cnt});
    } else {
        fprintf(s_dump, "OP %02X len %u\n", op, len);
    }
}

// --- scissor box offset ------------------------------------------------------------------
// The GX scissor box offset translates both the scissor and the viewport.
u32 s_xfVp[6] = {};  // XF 0x101A..0x101F: viewport scale x/y/z, origin x/y/z
u8 s_viewportWords = 0;
u32 s_xfProj[7] = {};  // XF 0x1020..0x1026: projection p0..p5, type
bool codecOverlayTexture(u32 addr) {
    static const bool any = rt::envGet("MGSTT_CODEC_OVERLAY_ANY") && rt::envGet("MGSTT_CODEC_OVERLAY_ANY")[0] == '1';
    if (any) return true;
    if (s_xfProj[6] == 0) return false;  // (a perspective draw: the world's)
    const u32 face = s_codecFaceTexAt;
    return face && (addr > face ? addr - face : face - addr) < 0x200000u;
}
u8 s_projectionWords = 0;
bool projectionKnown() { return s_projectionWords == 0x7F; }
s32 s_boxOffX = 0, s_boxOffY = 0;
float s_projShiftX = 0.f, s_projShiftY = 0.f;
float s_vpSent[6] = {};  // the viewport sent: center x/y, scale x/y, the frame buffer's size

float asFloat(u32 b) {
    float f;
    memcpy(&f, &b, 4);
    return f;
}
u32 asBits(float f) {
    u32 b;
    memcpy(&b, &f, 4);
    return b;
}

bool s_boxBiasSent = false;

// A BP write that is complete on its own (no pending mask from the game's stream).
void bpFull(u32 v) {
    fifo::write_u8(0x61);
    fifo::write_u32(0xFEFFFFFFu);
    fifo::write_u8(0x61);
    fifo::write_u32(v);
}

void sendScissor() {
    const u32 s0 = s_bp[0x20], s1 = s_bp[0x21];
    auto adj = [](u32 r, s32 off) { return u32(std::clamp(s32(r) - off, 0, 2047)); };
    const u32 tp = adj(s0 & 0x7FF, s_boxOffY), lf = adj((s0 >> 12) & 0x7FF, s_boxOffX);
    const u32 bm = adj(s1 & 0x7FF, s_boxOffY), rt = adj((s1 >> 12) & 0x7FF, s_boxOffX);
    bpFull(0x20000000u | (lf << 12) | tp);
    bpFull(0x21000000u | (rt << 12) | bm);
}

void sendViewport() {
    if (s_viewportWords != 0x3F) return;
    const auto [width, height] = aurora::vi::configured_fb_size();
    // Keep the viewport inside the target and carry any remaining translation in the projection.
    auto translate = [](u32 origin, float scale, s32 offset, u32 extent, bool mirrored, float& shift) {
        shift = 0.f;
        const float center = asFloat(origin) - 340.f;
        if (!offset || !std::isfinite(center) || !std::isfinite(scale) || scale == 0.f) return origin;
        const float half = std::abs(scale);
        if (mirrored || 2.f * half > float(extent)) {
            shift = -float(offset) / scale;
            return origin;
        }
        const float desired = center - float(offset);
        const float actual = std::clamp(desired, half, float(extent) - half);
        shift = (desired - actual) / scale;
        return asBits(actual + 340.f);
    };
    const float sx = asFloat(s_xfVp[0]), sy = asFloat(s_xfVp[1]);
    const u32 x = translate(s_xfVp[3], sx, s_boxOffX, width, sx < 0.f, s_projShiftX);
    const u32 y = translate(s_xfVp[4], sy, s_boxOffY, height, sy > 0.f, s_projShiftY);
    s_vpSent[0] = asFloat(x) - 340.f;  // (light and shadows - the viewport as sent, EFB pixels)
    s_vpSent[1] = asFloat(y) - 340.f;
    s_vpSent[2] = sx;
    s_vpSent[3] = sy;
    s_vpSent[4] = float(width);
    s_vpSent[5] = float(height);
    fifo::write_u8(0x10);
    fifo::write_u32((5u << 16) | 0x101A);
    for (u32 i = 0; i < 3; i++) fifo::write_u32(s_xfVp[i]);
    fifo::write_u32(x);
    fifo::write_u32(y);
    fifo::write_u32(s_xfVp[5]);
}

// shiftX: orthographic draws moved by that much (NDC); mirror: orthographic draws reflected
// about x = axis (NDC): x' = 2 axis - x.
void sendProjection(float shiftX, bool mirror, float axis, const OrthoAdjustment* adjustment) {
    if (!projectionKnown()) return;
    u32 pr[7];
    memcpy(pr, s_xfProj, sizeof pr);
    if (shiftX != 0.f && pr[6] != 0) pr[1] = asBits(asFloat(pr[1]) + shiftX);  // orthographic: NDC
    if (mirror && pr[6] != 0) {
        pr[0] = asBits(-asFloat(pr[0]));
        pr[1] = asBits(2.f * axis - asFloat(pr[1]));
    }
    if (adjustment && pr[6] != 0) {
        pr[0] = asBits(asFloat(pr[0]) * adjustment->scaleX);
        pr[1] = asBits(asFloat(pr[1]) * adjustment->scaleX + adjustment->shiftX);
        pr[2] = asBits(asFloat(pr[2]) * adjustment->scaleY);
        pr[3] = asBits(asFloat(pr[3]) * adjustment->scaleY + adjustment->shiftY);
    }
    if (s_projShiftX || s_projShiftY) {
        const bool ortho = pr[6] != 0;
        pr[1] = asBits(asFloat(pr[1]) + (ortho ? s_projShiftX : -s_projShiftX));
        pr[3] = asBits(asFloat(pr[3]) + (ortho ? s_projShiftY : -s_projShiftY));
    }
    fifo::write_u8(0x10);
    fifo::write_u32((6u << 16) | 0x1020);
    for (u32 w : pr) fifo::write_u32(w);
}

// --- screen-space 2D ---------------------------------------------------------------------
bool s_dropWindow = false;
bool s_ringDraw = false;  // the draw being sent is one of the crawl view's ring quads
bool s_scopeDraw = false;  // ... one of a sniper scope's mask quads (kept round: ringKind)
u32 s_scopeDraws = 0;
// The retrace an overlay pass last drew a scope's mask (0: never). The game runs the pass twice a
// frame and only the first draws the mask: "the last pass" was always the second.
u32 s_scopeSeenAt = 0;
bool scopeRecently() { return s_scopeSeenAt && viRetraceCount() - s_scopeSeenAt <= 6; }
// A mask over the view (the gas mask's goggles, ringKind 4 / 5): its pieces in the current pass, the
// retrace a pass last drew its fading edge, and the edge's alpha (its solid pieces have the same)
u32 s_maskDraws = 0, s_maskSeenAt = 0;
u8 s_maskAlpha = 0;
bool maskRecently() { return s_maskSeenAt && viRetraceCount() - s_maskSeenAt <= 6; }
// The ring is drawn only in the crawl view: the retrace a bracket last held ring quads
// (hle_game.cpp firstPersonAim: no Invert Y or gyro aiming while crawling)
u32 s_ringDraws = 0;
std::atomic<u32> s_ringSeenAt{0};
bool s_screenSpaceWindow = false, s_screenSpaceAllWindow = false;
u8 s_screenSpaceSent = 0;  // GX_AURORA_SET_SCREEN_SPACE_2D's mode last sent

// One of the crawl view's ring quads (in hle_OverlayDraw's bracket): a single GX quad of the
// overlay pass's format (s16 x y, RGBA8 color, s16 texture coordinates: VCD 0x2200 / 1), black at
// all four corners, its first two (the inner edge) at one alpha and its last two (the outer edge)
// at a higher one - the ring's two bands fade 0 -> 160 and 160 -> 255 (the vent's dump). The
// radar's box, the first-person tint and head shadow are not drawn like that.
// The PSG1's scope (and the like) masks its view in the same pass with the same kind of quads: a
// ring of 52 fading 0 -> 255 at the lens's edge and a ring of 52 solid black ones reaching far past
// the screen (NDC to 2.3) - kept at their 4:3 shape they stay round and still cover a wide screen;
// laid out as HUD pieces they fell apart into wedges and spikes.
// At 32:9 the solid ring's 2.3 falls short of the screen's edge (2.67 of the 4:3 frame's half
// width; 48:9: 4.0): its corners off the screen are moved three times as far out (6.9: pushScopeOuter;
// the lens's edge stays where it is, and the quads still share their corners).
// The scope's thick crosshair bars are solid black quads too (alpha 160), drawn before the mask and
// reaching past the screen: kept with it while a mask was drawn in the last 6 retraces - laid out as HUD pieces,
// the right one went to the screen's edge with the weapon window (the crosshair blinked
// while looking through the weapons in the scope).
// Its thin crosshair lines are four GX lines of two points in the same pass (black, alpha 160,
// inside the screen): kept too while a mask was drawn lately. The horizontal one lies within the
// weapon window's description panel in 4:3 terms, and went to the edge with it whenever the panel
// showed - on and off as the player went through the weapons.
// The gas mask's goggles in first person are drawn in the same pass too: a full-width
// tint (not black: laid out as usual, stretched), 73 black quads fading from alpha 170 at the
// outside to 0 at the edge of each eye hole, and 75 solid black ones of alpha 170 filling the rest
// of the 4:3 frame, those at the sides up to its left and right edges (x 0 / 8192). Laid out as HUD
// pieces the goggles came apart into blocks with the scene showing between them (the reporter's
// screenshot at 16:9; 21:9 here). Kept at their 4:3 shape like the scope's; the solid pieces'
// corners on the frame's sides go out past the widest screen (pushMaskSides), so the dark sides
// cover it as they cover the 4:3 frame.
// 1: the crawl view's ring, 2: a scope's fading edge (or its crosshair), 3: a scope's solid
// outside, 4: a mask's fading edge, 5: a mask's solid piece, 0: none.
int ringKind(const u8* p, u32 len) {
    if (s_vcdLo != 0x2200 || (s_vcdHi & 0xFFFF) != 1) return 0;
    if ((p[0] & 0xF8) == 0xA8 && be16(p + 1) == 2 && scopeRecently()) {
        const u32 A = s_vatA[p[0] & 7];
        if ((A & 1) || ((A >> 1) & 7) != 3 || ((A >> 14) & 7) != 5 || len != 3 + 2 * 12) return 0;
        const u8* c0 = p + 3 + 4;
        const u8* c1 = p + 3 + 12 + 4;
        return !c0[0] && !c0[1] && !c0[2] && !c1[0] && !c1[1] && !c1[2] && c0[3] == c1[3] ? 2 : 0;
    }
    if ((p[0] & 0xF8) != 0x80 || be16(p + 1) != 4) return 0;
    const u32 A = s_vatA[p[0] & 7];
    if ((A & 1) || ((A >> 1) & 7) != 3 || ((A >> 14) & 7) != 5 || len != 3 + 4 * 12) return 0;
    u8 a[4];
    for (u32 i = 0; i < 4; i++) {
        const u8* c = p + 3 + i * 12 + 4;
        if (c[0] || c[1] || c[2]) return 0;
        a[i] = c[3];
    }
    if (a[0] != a[1] || a[2] != a[3]) return 0;
    if ((a[0] == 0x00 && a[2] == 0xA0) || (a[0] == 0xA0 && a[2] == 0xFF)) return 1;
    if (a[0] == 0x00 && a[2] == 0xFF) return 2;
    if (a[0] == a[2] && (a[0] == 0xFF || scopeRecently()) && ((A >> 4) & 0x1F) == 0) {
        // solid black: only a quad reaching past the 512x448 frame (GS units, 1/16 pixel) - not
        // the radar's box or a panel
        for (u32 i = 0; i < 4; i++) {
            const s16 x = s16(be16(p + 3 + i * 12)), y = s16(be16(p + 3 + i * 12 + 2));
            if (x < -256 || x > 8192 + 256 || y < -256 || y > 7168 + 256) return a[0] == 0xFF ? 3 : 2;
        }
    }
    // a mask: its edge dark outside (the first two corners) and clear inside (the crawl view's ring is
    // drawn the other way round), then solid pieces of the edge's alpha while one was drawn lately
    if (a[2] == 0 && a[0] != 0) {
        s_maskAlpha = a[0];
        return 4;
    }
    if (a[0] == a[2] && a[0] == s_maskAlpha && maskRecently() && ((A >> 4) & 0x1F) == 0) return 5;
    return 0;
}

// A mask's solid piece (ringKind 5): its corners on the 4:3 frame's left or right edge moved out past
// the widest screen (48:9: 4 times the frame's half width) - the dark sides reach the screen's edges;
// the corners along the eye holes stay where they are.
void pushMaskSides(u8* q) {
    for (u32 i = 0; i < 4; i++) {
        u8* v = q + 3 + i * 12;
        const int x = s16(be16(v));
        if (x > 16 && x < 8192 - 16) continue;
        const int nx = x <= 16 ? -5 * 4096 : 7 * 4096;  // NDC -6 / +6
        v[0] = u8(nx >> 8);
        v[1] = u8(nx);
    }
}

// A scope's solid quad (ringKind 3) with its corners past 1.5 of the frame (the lens's own edge
// reaches 1.14 at the top and bottom) moved three times as far from the frame's center.
void pushScopeOuter(u8* q) {
    constexpr int cx = 4096, cy = 3584;  // the 512x448 frame's center in GS units
    for (u32 i = 0; i < 4; i++) {
        u8* v = q + 3 + i * 12;
        const int x = s16(be16(v)), y = s16(be16(v + 2));
        if (std::abs(x - cx) <= 6144 && std::abs(y - cy) <= 5376) continue;  // within 1.5: the lens's edge
        const int nx = std::clamp(cx + (x - cx) * 3, -32768, 32767), ny = std::clamp(cy + (y - cy) * 3, -32768, 32767);
        v[0] = u8(nx >> 8);
        v[1] = u8(nx);
        v[2] = u8(ny >> 8);
        v[3] = u8(ny);
    }
}

u32 s_codecSnapshotAddr = 0, s_codecSnapshotImage = 0;
u32 s_codecTextureId = 0, s_codecTextureVersion = 0;

// (diagnosis) MGSTT_PRE_FB_SKIP=<mask>: on the pre-intro (demo50a) leave out the draws that read the
// game's own 512x448 EFB copies - 1: the 4-vertex trail quad, 2: the 196-vertex warp strips, 4: the 8-vertex one -
// to see the scene without its feedback (the submarine's first takes: black, the water in one corner)
bool preIntroFeedbackSkip(const u8* p) {
    static const int mask = rt::envGet("MGSTT_PRE_FB_SKIP") ? atoi(rt::envGet("MGSTT_PRE_FB_SKIP")) : 0;
    if (!mask) return false;
    const u32 order = s_bp[0x28];
    if (!(order & 0x40)) return false;
    const u32 im = s_bp[texRegBase(order & 7) + 8];
    if ((im & 0x3ff) + 1 != 512 || ((im >> 10) & 0x3ff) + 1 != 448) return false;
    const u32 count = (u32(p[1]) << 8) | p[2];
    const int bit = count == 4 ? 1 : count == 196 ? 2 : count == 8 ? 4 : 0;
    if (!(mask & bit)) return false;
    static u32 lines = 0;
    if (lines < 6) {
        lines++;
        logf("gfx", "pre-intro feedback draw left out (MGSTT_PRE_FB_SKIP=%d: %u vertices)", mask, count);
    }
    return currentStage() == "demo50a";
}

// The pre-intro's underwater shots start
// every picture with a full-screen quad at the far plane, opaque (ONE/ZERO, z written), coloured by perspective fog:
// on the GameCube its depth (~1.0) puts the fog at full, so the quad is the water's colour (BP F2, 01 1E 27) across the
// whole frame and the submarine, the particles and the warp go over it. In Aurora the same quad came out with no fog,
// the bare TEV colour (black): the water was missing but for what the warp dragged in - black with the water in one
// corner, or with the EFB kept, the caption and the logos smeared to the right (Aurora
// sees it full-screen, full viewport). On demo50a that quad is now what the GameCube makes of it: a clear of the
// whole picture to the fog colour, with the far depth. MGSTT_PRE_FOGCLEAR=0: the quad as before.
bool preIntroFogBackdrop(const u8* p, u32 len) {
    static const bool off = rt::envGet("MGSTT_PRE_FOGCLEAR") && rt::envGet("MGSTT_PRE_FOGCLEAR")[0] == '0';
    if (off || (p[0] & 0xF8) != 0x80 || ((u32(p[1]) << 8) | p[2]) != 4 || len < 3 + 4 * 6)
        return false;  // (quads, any VAT)
    if (((s_bp[0xF1] >> 21) & 7) == 0) return false;  // fog on
    const u32 blend = s_bp[0x41], z = s_bp[0x40];
    if (!(blend & 1) || ((blend >> 8) & 7) != 1 || ((blend >> 5) & 7) != 0) return false;  // ONE / ZERO
    if (!(z & 1) || ((z >> 1) & 7) != 7 || !(z & 0x10)) return false;  // z always, written
    if (asFloat(s_xfVp[0]) < 200.f) return false;  // the full viewport, not the 64x64 scratch one
    const u32 vsize = (len - 3) / 4;
    if (vsize < 6) return false;
    const u8* v = p + 3;
    const auto at = [&](u32 i, u32 c) { return s16((v[i * vsize + c * 2] << 8) | v[i * vsize + c * 2 + 1]); };
    if (at(0, 0) != 0 || at(0, 1) != 0 || at(2, 0) != 0x2000 || at(2, 1) != 0x1C00) return false;  // the whole frame
    if (currentStage() != "demo50a") return false;  // (a few quads a picture get this far)
    const u32 c = s_bp[0xF2];
    aur(GX_AURORA_CLEAR);
    fifo::write_u8(0x0F);  // the whole target: colour, alpha, depth
    for (int i = 0; i < 4; i++) fifo::write_u32(0);
    fifo::write_u8(u8(c >> 16));
    fifo::write_u8(u8(c >> 8));
    fifo::write_u8(u8(c));
    fifo::write_u8(255);
    fifo::write_u32(0xFFFFFF);
    static u32 lines = 0;
    if (lines < 3) {
        lines++;
        logf("gfx", "pre-intro: the backdrop quad drawn as a clear to the fog colour %06X", c & 0xFFFFFF);
    }
    return true;
}

// The game's own draws are never the codec's background: the map, drawn right after it, sets no picture of its own and
// keeps the background's, so its lines were taken for the quad and left out for the whole live call.
bool samplesCodecSnapshot() {
    if (gamesOwnDraw()) return false;
    const u32 order = s_bp[0x28];  // texture used by TEV stage zero
    if (!s_codecSnapshotAddr || !(order & 0x40) || !(s_bp[0] & 0xf)) return false;
    const u32 base = texRegBase(order & 7);
    const u32 addr = (s_bp[base + 0x14] & 0x1fffff) << 5;
    if (addr != s_codecSnapshotAddr || s_bp[base + 8] != s_codecSnapshotImage || !s_codecTextureId) return false;
    u32 id, version;
    textureIdentity(addr, s_codecSnapshotImage, false, 1, physPtr(addr, 1), id, version);
    return id == s_codecTextureId && version == s_codecTextureVersion;
}

// the call drawn over the running game: the codec's frozen background quad (its first
// draw) is left out and marks the codec's screen for the rest of the frame (codecLayerClip lays its pieces out as a HUD).
// MGSTT_CODEC_LIVE_CLIP=0: the whole native screen over the game (diagnosis).
u64 s_codecLayerFrame = ~0ull;
bool s_codecObject = false;
u64 s_codecObjectFrame = ~0ull;
// A draw of the game's own (its HUD: the life, the item boxes, the map) between the codec's pieces: never the call's to
// lay out or to leave out. Without the marks (a list the game draws another way) the pieces are told by their pictures.
bool gamesOwnDraw() { return s_codecObjectFrame == s_frames && !s_codecObject; }
u32 s_codecBox0 = 0, s_codecBox1 = 0;
void codecLayerStart() {
    if (s_codecLayerFrame != s_frames) {
        s_codecLayerFrame = s_frames;
        s_codecBox0 = s_bp[0x20];
        s_codecBox1 = s_bp[0x21];
        static unsigned n = 0;
        if (n++ < 4)
            logf("codec", "live: codec screen over the game, frame %llu, scissor %06X %06X",
                 (unsigned long long)s_frames, s_codecBox0 & 0xFFFFFF, s_codecBox1 & 0xFFFFFF);
    }
}
u64 s_playLogFrame = ~0ull;  // (the frame START + A came in: logged whole, to set the live call's frames against)
u64 s_codecFaceFrame = 0;  // the last frame the codec's screen drew a face (104x178), in either view
void codecFaceNote() {
    if (s_codecLayerFrame != s_frames || !(s_bp[0x28] & 0x40)) return;
    const u32 image = s_bp[texRegBase(s_bp[0x28] & 7) + 0x08];
    if (((image >> 20) & 0xF) == 14 && (image & 0x3FF) + 1 == 104 && ((image >> 10) & 0x3FF) + 1 == 178)
        s_codecFaceFrame = s_frames;
}
}  // namespace gx_impl
void codecPlayFrameLogArm() {
    if (s_playLogFrame == ~0ull) s_playLogFrame = s_frames + 1;
}
u64 codecLivePortraitAge() {
    return s_codecFaceFrame ? s_frames - s_codecFaceFrame : 0;  // (none yet: not over)
}
namespace gx_impl {
// MGSTT_CODEC_LIVE_DRAWLOG=<n>: the codec screen's draws of n frames (texture, place in NDC) - its layout, measured
void codecLayerLog(const u8* p, u32 len) {
    static const int frames = rt::envGet("MGSTT_CODEC_LIVE_DRAWLOG") ? atoi(rt::envGet("MGSTT_CODEC_LIVE_DRAWLOG")) : 0;
    static int done = 0;
    static u64 last = ~0ull;
    static int index = 0;
    // (every draw of the frame once the call is live: what lies over the world)
    static const int skip =
        rt::envGet("MGSTT_CODEC_LIVE_DRAWLOG_SKIP") ? atoi(rt::envGet("MGSTT_CODEC_LIVE_DRAWLOG_SKIP")) : 120;
    static int liveFrames = 0;
    static u64 seenFrame = ~0ull;
    if (realtimeCodecLive() && seenFrame != s_frames) {
        seenFrame = s_frames;
        ++liveFrames;
    }
    const bool playFrame = frames && s_frames == s_playLogFrame;
    if (!playFrame && (!frames || done > frames || !realtimeCodecLive() || liveFrames < skip)) return;
    if (last != s_frames) {
        last = s_frames;
        index = 0;
        if (!playFrame && ++done > frames) return;
    }
    float x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    const bool ext = projectionKnown() && drawExtent(p, len, x0, x1, &y0, &y1, true);
    const u32 order = s_bp[0x28];
    u32 tw = 0, th = 0, tf = 0, ta = 0;
    if (order & 0x40) {
        const u32 base = texRegBase(order & 7), image = s_bp[base + 0x08];
        tw = (image & 0x3FF) + 1, th = ((image >> 10) & 0x3FF) + 1, tf = (image >> 20) & 0xF;
        ta = (s_bp[base + 0x14] & 0x1FFFFF) << 5;
    }
    logf(
        "codec",
        "frame %llu draw %d: tex %ux%u fmt %u at %08X, ortho %d, x %.3f..%.3f y %.3f..%.3f%s, verts %u, layer %d, blend %06X, z %06X, konst %06X",
        (unsigned long long)s_frames, index++, tw, th, tf, ta, int(s_xfProj[6] != 0), x0, x1, y0, y1,
        ext ? "" : " (no extent)", be16(p + 1), int(s_codecLayerFrame == s_frames), s_bp[0x41] & 0xFFFFFF,
        s_bp[0x40] & 0xFFFFFF, s_bp[0xE0] & 0xFFFFFF);
}
// Render native Codec draws as an animated HUD over the running game.
// Show the active speaker on the corresponding side, switching when Snake replies.
// Each draw is positioned by its center on the original screen,
// in 4:3 normalized device coordinates. Use a lateral speaker card;
// the active speaker appears above the corresponding item box:
// face with its own frame on top, the frequency strip (the meter, CODEC PTT, the digits) under it; the caller on the
// left, Snake on the right, at the same height. The words are not drawn here: the text box goes, its words come to the
// HUD (codecLiveText) and are drawn as our subtitles are (codec_hud.cpp). The pieces keep their own animation (the
// mouth and eye overlays, the meter, the digits). The one who speaks is the side whose mouth overlay (a 68x68 picture)
// changed last. Measured (the native screen): the faces and their frames x +-0.35..0.88, y 0..0.90; the strip
// x -0.29..0.32, y 0.21..0.71 (its panel behind, 0.70 wide, and two labels above and below it are left out); the words
// a 512x120 I4 picture at y -0.66..-0.12.
// MGSTT_CODEC_LIVE_SRC="L:x0,y0,x1,y1;R:...;F:...;T:..." the regions, MGSTT_CODEC_LIVE_CARD="face height,margin,bottom"
// (frame heights, frame widths, frame heights), MGSTT_CODEC_LIVE_TEXT=0 the native words (beside the card) instead.
struct CodecRect {
    float x0, y0, x1, y1;
};
struct CodecLayout {
    CodecRect src[4] = {{-0.775f, 0.066f, -0.428f, 0.830f},
                        {0.428f, 0.066f, 0.775f, 0.830f},
                        {-0.31f, 0.19f, 0.35f, 0.73f},
                        {-0.92f, -0.86f, 0.94f, -0.03f}};  // L, R (the faces in their frames), F (the strip), T
    float faceH = 0.34f;  // the face's picture, in frame heights (0.37: the card reached over the map's lower edge)
    float margin = 0.021f;  // from the side of the frame, in frame widths (the item boxes')
    float bottom = 0.760f;  // the card's lower edge (above the item boxes: 0.775 touched them), in frame heights
};
const CodecLayout& codecLayout() {
    static const CodecLayout layout = [] {
        CodecLayout l;
        if (const char* v = rt::envGet("MGSTT_CODEC_LIVE_SRC"); v && *v) {
            std::string s = v;
            for (size_t at = 0; at < s.size();) {
                const size_t end = std::min(s.find(';', at), s.size());
                const std::string item = s.substr(at, end - at);
                const int k = item.empty()     ? -1
                              : item[0] == 'L' ? 0
                              : item[0] == 'R' ? 1
                              : item[0] == 'F' ? 2
                              : item[0] == 'T' ? 3
                                               : -1;
                CodecRect r{};
                if (k >= 0 && sscanf(item.c_str() + 2, "%f,%f,%f,%f", &r.x0, &r.y0, &r.x1, &r.y1) == 4) l.src[k] = r;
                at = end + 1;
            }
        }
        if (const char* v = rt::envGet("MGSTT_CODEC_LIVE_CARD"); v && *v)
            sscanf(v, "%f,%f,%f", &l.faceH, &l.margin, &l.bottom);
        return l;
    }();
    return layout;
}
struct CodecSpeaker {
    u64 frame = ~0ull;
    u32 mouth[2] = {};  // this frame's mouth overlay texture on each side
    u32 lastMouth[2] = {};  // the previous frame's
    u64 changedAt[2] = {};  // the frame its mouth last changed
    u64 changes[2][8] = {};  // the frames of its last 8 changes (how fast it moves: a mouth talking, not a blink)
    int side = -1;  // -1 not known yet (no card), 0 the caller, 1 Snake
    u64 faceAt = 0;  // the frame the call's first face came, while no one has spoken
    u64 wordsAt = 0;  // the last frame the words (the 512x120 picture) went to the HUD
    u64 switchedAt = 0;  // the frame the card came to its side (it slides in from that edge)
    float away = 0.f;  // (0..1) out over that edge again, the item or the weapon window being open there
} s_codecSpeaker;
int codecRegionOf(float cx, float cy, float w, float h) {
    const auto& l = codecLayout();
    if (w > 1.9f || h > 1.3f) return -1;  // (the whole screen: its frame, the scanlines, a fade)
    for (int k = 0; k < 4; ++k) {
        const auto& r = l.src[k];
        if (cx >= r.x0 && cx <= r.x1 && cy >= r.y0 && cy <= r.y1)
            return k == 2 && w > 0.6f ? -1 : k;  // (the strip's panel)
    }
    return -1;
}
// the codec's pieces this frame while the live call is frozen by a chase (realtimeCodecHidden): left out
// (only the codec's: the game's life bar, item boxes and map went with it, for as long as the chase lasted)
// Some of the HUD comes among the codec's objects, though the codec's screen has none of it: its letters (one 320x42
// picture: LIFE under the bar, the names in the item boxes; with them left out the bar stood over an empty box), and what
// takes the map's place, 120 wide: ALERT, EVASION and the like with the bar under them, in three pictures.
bool hudPiece() {
    if (!(s_bp[0x28] & 0x40)) return false;
    const u32 image = s_bp[texRegBase(s_bp[0x28] & 7) + 0x08], w = (image & 0x3FF) + 1, h = ((image >> 10) & 0x3FF) + 1,
              format = (image >> 20) & 0xF;
    return (format == 8 && w == 320 && h == 42) ||
           ((format == 8 || format == 9) && w == 120 && (h == 104 || h == 14 || h == 12));
}
bool codecLayerHidden() {
    return s_codecLayerFrame == s_frames && realtimeCodecHidden() && !gamesOwnDraw() && !hudPiece();
}
// the strip's pieces on the codec's own screen: the meter, the frequency, PTT
constexpr CodecRect kMeter{-0.293f, 0.208f, -0.105f, 0.604f}, kDigits{-0.074f, 0.375f, 0.324f, 0.448f},
    kPtt{-0.277f, 0.729f, -0.027f, 0.771f};

// the live call's card, where the call is this frame (codecCard): the face, the strip under it and its pieces, in NDC
struct CodecCard {
    bool fill;
    float aspect, K;  // the frame's width over its height, and over the 4:3 screen's
    int side;
    CodecRect face, pic;  // on the codec's screen: the face with its frame, what is shown of it
    float s, pad, padY, cardW, stripH, boxCentre, left, bottom, stripY0, stripY1, faceY0, top;
    float m, d, dY, digitsX, digitsY, pt, pttX, pttY;  // the strip's pieces: their scales and places
};

CodecCard codecCard(const CodecSpeaker& sp) {
    const auto& l = codecLayout();
    // (laid out in the 4:3 screen's units, the card met Aurora's HUD anchoring - pieces near the 4:3 edges
    // pushed out to the screen's, a whole-screen quad stretched - and its ground came out half again as wide as the
    // card, the face narrower than its frame) the card's pieces go to Aurora as screen space (the frame's whole width
    // is NDC -1..1, no 4:3 layout, no anchoring), placed in frame fractions; across, a piece is scaled 1/K of down so
    // it keeps its own aspect (K: the frame's width over the 4:3 screen's)
    const float aspect = [] {
        const float a = settings::aspectValue(settings::get().aspect);
        if (a > 0) return std::min(a, settings::kMaxAspect);
        const auto [w, h] = aurora::vi::configured_fb_size();
        return h ? std::min(float(w) / float(h), settings::kMaxAspect) : 16.f / 9.f;
    }();
    const float K = aspect / (4.f / 3.f);
    const auto X = [](float fx) { return 2.f * fx - 1.f; };  // frame fraction -> NDC (the whole frame)
    const auto Y = [](float fy) { return 1.f - 2.f * fy; };
    // Preserve the original face aspect ratio and use the available card area efficiently.
    // The card is measured on the native Codec screen (draw order):
    // order): the face 104x178 with its own frame around it (x -0.773..-0.430, y 0.068..0.828; Snake's mirrored), its
    // dark band; the strip's pieces - the meter 48x77, PTT (64x8), the digits (180x12) and their point - each placed
    // in a low strip under the face (the meter on the left, PTT over the frequency on the right); the codec's dark veil
    // (its first 8x8 over the whole screen) is the card's ground; the rest - its outer lines, MEM. / TUNE, the panel's
    // glow, the fades - stays out. Every piece keeps its own aspect.
    // MGSTT_CODEC_LIVE_FORCE_SIDE=0|1: the card on that side whoever speaks (Snake's card without a line of his)
    static const int forceSide =
        rt::envGet("MGSTT_CODEC_LIVE_FORCE_SIDE") ? atoi(rt::envGet("MGSTT_CODEC_LIVE_FORCE_SIDE")) : -1;
    const int side = forceSide == 0 || forceSide == 1 ? forceSide : sp.side < 0 ? 0 : sp.side;
    const CodecRect& face = side ? l.src[1] : l.src[0];
    // Fill the card interior with the native face texture while preserving its proportions.
    // The face (104x178, native frame: x -0.758..-0.445, y 0.089..0.802; Snake's
    // mirrored) fills the card's inside; the codec's frame around it (its 8x8 pieces) stays out - the card's line is
    // its frame. MGSTT_CODEC_LIVE_FILL=0: the face in the codec's frame, as before
    static const bool fill = !rt::envGet("MGSTT_CODEC_LIVE_FILL") || atoi(rt::envGet("MGSTT_CODEC_LIVE_FILL")) != 0;
    const CodecRect pic = !fill  ? face
                          : side ? CodecRect{0.445f, 0.089f, 0.758f, 0.802f}
                                 : CodecRect{-0.758f, 0.089f, -0.445f, 0.802f};
    const float faceHeight = fill ? l.faceH : 0.33f;
    const float s = 2.f * faceHeight / (pic.y1 - pic.y0);  // the face's scale (down; across s / K)
    const float faceW = s / K * (pic.x1 - pic.x0);  // NDC across
    const float pad = faceW * (fill ? 0.025f : 0.07f), padY = pad * aspect;  // (the same on the screen across and down)
    const float cardW = faceW + 2.f * pad;
    // the strip as tall as 0.44 of
    // the card's width on the screen, its pieces filling it
    const float stripH = cardW * aspect * (fill ? 0.44f : 0.38f);
    // (the card slides in from its edge over 10 frames when it comes - the call's start, the other side speaking)
    const float slideT = std::min(1.f, float(s_frames - sp.switchedAt) / 10.f);
    const float slide =
        sp.side < 0 && forceSide < 0
            ? 1.f  // (no one has spoken yet)
            : std::max(1.f - (1.f - (1.f - slideT) * (1.f - slideT) * (1.f - slideT)),  // (1 .. 0, eased)
                       sp.away * sp.away * (3.f - 2.f * sp.away));
    const float out = cardW + 2.f * l.margin + 0.05f;  // (far enough to be off the frame)
    // the card centred over the
    // item box on its side (the weapon's on Snake's): measured at 16:9 with the HUD at the edges, the box is
    // 0.244 of the frame's height wide and starts 0.0203 of its width in; without the HUD at the edges it sits in the
    // 4:3 screen, 2.7% of its width in
    const float boxW = 0.244f / aspect;
    const float boxLeft = settings::get().hudEdges ? 0.0203f : (1.f - 1.f / K) * 0.5f + 0.027f / K;
    const float boxCentre = boxLeft + boxW * 0.5f;
    const float left =
        side ? X(1.f - boxCentre) - cardW * 0.5f + slide * out : X(boxCentre) - cardW * 0.5f - slide * out;
    const float bottom = Y(l.bottom);
    const float stripY0 = bottom + padY, stripY1 = stripY0 + stripH;
    const float faceY0 = stripY1 + padY;
    const float top = faceY0 + s * (pic.y1 - pic.y0) + padY;
    // Scale PTT and frequency digits to the available strip area: the meter
    // on the left, the frequency as wide as the rest along the bottom, PTT large in the top of the rest
    const float m = stripH * (fill ? 0.88f : 0.80f) / (kMeter.y1 - kMeter.y0);
    const float meterW = m / K * (kMeter.x1 - kMeter.x0);
    const float avail = cardW - 2.5f * pad - meterW;
    float d = std::min(avail * K / (kDigits.x1 - kDigits.x0), stripH * 0.50f / (kDigits.y1 - kDigits.y0));
    float digitsX = left + cardW - pad - d / K * (kDigits.x1 - kDigits.x0);
    float digitsY = stripY0 + stripH * 0.12f;
    float dY = d;  // (the digits' scale down: taller than across only when filling)
    float pt = std::min(d * 1.6f, avail * 0.62f * K / (kPtt.x1 - kPtt.x0));
    float pttX = left + 1.5f * pad + meterW, pttY = stripY1 - stripH * 0.12f - pt * (kPtt.y1 - kPtt.y0);
    if (fill) {
        // PTT across the whole rest at the top (at most 0.28 of the strip tall), the frequency across the whole rest
        // under it, as tall as the space left (its 7-segment digits drawn up to 1.8 times their width's scale, as the
        // codec itself draws them taller than its texels)
        const float ax0 = left + 2.f * pad + meterW, aw = left + cardW - pad - ax0;
        pt = std::min(aw * K / (kPtt.x1 - kPtt.x0), stripH * 0.28f / (kPtt.y1 - kPtt.y0));
        pttX = ax0;
        pttY = stripY1 - stripH * 0.08f - pt * (kPtt.y1 - kPtt.y0);
        d = aw * K / (kDigits.x1 - kDigits.x0);
        const float b0 = stripY0 + stripH * 0.08f, b1 = pttY - stripH * 0.06f;
        dY = std::min((b1 - b0) / (kDigits.y1 - kDigits.y0), d * 1.8f);
        digitsX = ax0;
        digitsY = b0 + (b1 - b0 - dY * (kDigits.y1 - kDigits.y0)) * 0.5f;
    }
    return {fill,   aspect,  K,       side,   face, pic, s, pad, padY,    cardW,   stripH, boxCentre, left,
            bottom, stripY0, stripY1, faceY0, top,  m,   d, dY,  digitsX, digitsY, pt,     pttX,      pttY};
}

namespace {
void speakerOfTheFrame(CodecSpeaker& sp) {
    if (sp.frame != s_frames) {  // (a new frame of the codec's screen: who spoke in the last one)
        for (int i = 0; i < 2; ++i) {
            if (sp.mouth[i] && sp.mouth[i] != sp.lastMouth[i]) {
                sp.changedAt[i] = s_frames;
                for (int j = 7; j > 0; --j) sp.changes[i][j] = sp.changes[i][j - 1];
                sp.changes[i][0] = s_frames;
            }
            sp.lastMouth[i] = sp.mouth[i];
            sp.mouth[i] = 0;
        }
        // the card changes side only when
        // the other mouth moves (within the last 6 frames) and the one on the card has been still for 24 (0.4 s): a
        // pause between words, a blink, one frame's overlay do not move it
        // (one change on Snake's face at the call's start - a blink, a glance - gave him the card while the
        // colonel spoke) a side talks when its picture changed 3 times in the last 30 frames (a mouth moving; a blink
        // is one change); the card starts on the caller's side and goes over only to a talking side while the one on
        // it has not moved for 24 frames
        const auto talking = [&](int i) {
            int n = 0;
            for (u64 f : sp.changes[i]) n += f && s_frames - f <= 30;
            return n >= 3;
        };
        const int before = sp.side;
        // (the caption on the screen says whose it is: the mouths only until the first one, or where it does not)
        const int who = codecSpeaker();
        if (sp.side < 0) {
            // the call's start: the card waits off the screen until it is known whose it is. It came on the caller's side
            // at once and went over a moment later when Snake was the first to speak: a flash. 45 frames at the most
            if (!sp.faceAt && s_codecFaceFrame && s_frames - s_codecFaceFrame <= 1) sp.faceAt = s_frames;
            if (who >= 0) sp.side = who;
            else if (talking(0) || talking(1)) sp.side = talking(0) ? 0 : 1;
            else if (sp.faceAt && s_frames - sp.faceAt >= 45) sp.side = 0;
        } else if (who >= 0) {
            sp.side = who;
        } else if (talking(1 - sp.side) && !talking(sp.side) && s_frames - sp.changedAt[sp.side] >= 24) {
            sp.side = 1 - sp.side;
        }
        if (sp.side != before) {
            sp.switchedAt = s_frames;  // (the call's first card slides in too)
            logf("codec", "live: %s speaks (frame %llu)", sp.side ? "Snake" : "the caller",
                 (unsigned long long)s_frames);
        }
        sp.away = std::clamp(sp.away + (hudWindowSide() == (sp.side ? 1 : -1) ? 0.125f : -0.125f), 0.f, 1.f);
        sp.frame = s_frames;
    }
}
}  // namespace

bool codecLayerClip(const u8* p, u32 len) {
    static const bool clip = !(rt::envGet("MGSTT_CODEC_LIVE_CLIP") && rt::envGet("MGSTT_CODEC_LIVE_CLIP")[0] == '0');
    static const bool hudWords =
        !(rt::envGet("MGSTT_CODEC_LIVE_TEXT") && rt::envGet("MGSTT_CODEC_LIVE_TEXT")[0] == '0');
    if (!clip || s_codecLayerFrame != s_frames || !realtimeCodecHudLayout() || !projectionKnown() || s_xfProj[6] == 0 ||
        samplesCodecSnapshot() || gamesOwnDraw())
        return false;  // (the frozen picture itself, before the first voice: as it is)
    auto& sp = s_codecSpeaker;
    if (sp.frame != ~0ull && s_frames - sp.frame > 30) sp = CodecSpeaker{};  // (another call: no one has spoken yet)
    speakerOfTheFrame(sp);
    float x0, x1, y0, y1;
    OrthoAdjustment a;
    int k = -1;
    x0 = x1 = y0 = y1 = 0.f;
    const bool hasExtent = drawExtent(p, len, x0, x1, &y0, &y1, true);
    if (hasExtent) k = codecRegionOf((x0 + x1) * 0.5f, (y0 + y1) * 0.5f, x1 - x0, y1 - y0);
    u32 tw = 0, th = 0, tf = 0, ta = 0;
    if (const u32 order = s_bp[0x28]; order & 0x40) {
        const u32 base = texRegBase(order & 7), image = s_bp[base + 0x08];
        tw = (image & 0x3FF) + 1, th = ((image >> 10) & 0x3FF) + 1, tf = (image >> 20) & 0xF;
        ta = (s_bp[base + 0x14] & 0x1FFFFF) << 5;
    }
    // (the game's HUD - the item boxes 78x46 and 72x48, the digits 6x10, the life bar 320x42 - comes in the
    // same 2D list as the codec's pieces, between them: only the codec's own pictures are laid out here, by their
    // size and format; anything else is the game's and drawn where the game puts it. MGSTT_CODEC_LIVE_PIECES=0: all.)
    static const bool piecesOnly =
        !(rt::envGet("MGSTT_CODEC_LIVE_PIECES") && rt::envGet("MGSTT_CODEC_LIVE_PIECES")[0] == '0');
    const auto codecPiece = [&] {
        if (!(s_bp[0x28] & 0x40)) return false;
        const u32 sz = (tw << 16) | th;
        switch (tf) {
        case 6: return sz == (8u << 16 | 8);  // its frames, the boxes
        case 14:
            return sz == (104u << 16 | 178) || sz == (68u << 16 | 68) || sz == (64u << 16 | 8) ||
                   sz == (330u << 16 | 14);  // faces, eyes, mouths
        case 8:
        case 9:
            return sz == (8u << 16 | 8) || sz == (64u << 16 | 8) || sz == (152u << 16 | 22) ||
                   sz == (180u << 16 | 12) || sz == (48u << 16 | 77) || sz == (222u << 16 | 14) ||
                   sz == (88u << 16 | 22);  // the strip, the prompt
        case 0: return sz == (512u << 16 | 120);  // the words
        default: return false;
        }
    };
    // (Otacon: her mouth is a 62x36 picture, not 68x68 - the overlays' sizes go with the face) any picture
    // drawn inside one of the two faces' boxes (their frames included) is that face's: laid out with it, and its
    // changing pictures on the face's lower half are the mouth that says who speaks
    const auto& lay = codecLayout();
    int faceSide = -1;
    if (hasExtent && x1 > x0 && x1 - x0 < 0.5f) {
        for (int i = 0; i < 2; ++i) {
            const auto& r = lay.src[i];
            if (x0 >= r.x0 - 0.012f && x1 <= r.x1 + 0.012f && y0 >= r.y0 - 0.012f && y1 <= r.y1 + 0.012f) faceSide = i;
        }
    }
    if (piecesOnly && faceSide < 0 && !codecPiece()) return false;
    // (the mouth: a 68x68 overlay on the lower half of a face - the eyes' overlays, on its upper half, blink on the one
    // who listens too)
    if (faceSide >= 0 && (s_bp[0x28] & 0x40) && !(tw == 104 && th == 178) && tw < 104 && th < 120 &&
        (y0 + y1) * 0.5f < 0.45f)
        sp.mouth[faceSide] = ta ^ (tw << 20) ^ th;
    if (k == 3 && hudWords && tf == 0 && tw == 512 && th == 120) {
        if (const u8* d = physPtr(ta, 512 * 120 / 2)) {
            codecLiveText(d, tw, th);
            sp.wordsAt = s_frames;
        }
    }
    const auto& l = codecLayout();
    const CodecCard card = codecCard(sp);
    const auto& [fill, aspect, K, side, face, pic, s, pad, padY, cardW, stripH, boxCentre, left, bottom, stripY0,
                 stripY1, faceY0, top, m, d, dY, digitsX, digitsY, pt, pttX, pttY] = card;
    const auto X = [](float fx) { return 2.f * fx - 1.f; };  // frame fraction -> NDC (the whole frame)
    const auto Y = [](float fy) { return 1.f - 2.f * fy; };
    const auto inside = [&](const CodecRect& r, float t) {
        return x0 >= r.x0 - t && x1 <= r.x1 + t && y0 >= r.y0 - t && y1 <= r.y1 + t;
    };
    const auto place = [&](const CodecRect& r, float scale, float x, float y) {
        a.scaleX = scale / K;
        a.scaleY = scale;
        a.shiftX = x - a.scaleX * r.x0;
        a.shiftY = y - a.scaleY * r.y0;
    };
    const bool extent = hasExtent && x1 > x0;
    const u32 blend = s_bp[0x41] & 0xFFFF;
    static u64 groundFrame = ~0ull;
    bool shown = true, faceHere = false;
    // (between the call's last face and its end - 46 frames - the strip and the ground stood as an empty
    // card) the card's other pieces only while a face is on it: they come and go with it. MGSTT_CODEC_LIVE_WITH_FACE=0: as before
    static const bool withFace =
        !rt::envGet("MGSTT_CODEC_LIVE_WITH_FACE") || atoi(rt::envGet("MGSTT_CODEC_LIVE_WITH_FACE")) != 0;
    const bool faceGone = withFace && (!s_codecFaceFrame || s_frames - s_codecFaceFrame > 8);
    if (faceGone && !(extent && inside(face, 0.012f) && x1 - x0 < 0.5f)) {
        shown = false;
    } else if (extent && tf == 6 && tw == 8 && th == 8 && blend == 0x04AD && x1 - x0 > 1.9f && y1 - y0 > 1.9f &&
               groundFrame != s_frames) {
        groundFrame = s_frames;  // (the veil, stretched under the card: its ground)
        a.scaleX = cardW / (x1 - x0);
        a.scaleY = (top - bottom) / (y1 - y0);
        a.shiftX = left - a.scaleX * x0;
        a.shiftY = bottom - a.scaleY * y0;
    } else if (fill && extent && tf == 6 && tw == 8 && th == 8 && inside(face, 0.012f) && x1 - x0 < 0.5f) {
        shown = false;  // (the codec's frame round the face: the card's line is its frame now)
    } else if (extent && inside(face, 0.012f) && x1 - x0 < 0.5f) {
        place(pic, s, left + pad, faceY0);
        faceHere = true;
    } else if (extent && (k == 0 || k == 1) && !inside(face, 0.012f)) {
        shown = false;  // (the other side's face and frame)
    } else if (tw == 48 && th == 77 && tf == 8) {
        place(kMeter, m, left + pad, stripY0 + (stripH - m * (kMeter.y1 - kMeter.y0)) * 0.5f);
    } else if ((tw == 180 && th == 12) ||
               (extent && tf == 6 && tw == 8 && th == 8 && inside(kDigits, 0.01f) && x1 - x0 < 0.05f)) {
        place(kDigits, d, digitsX, digitsY);
        a.scaleY = dY;
        a.shiftY = digitsY - a.scaleY * kDigits.y0;
    } else if (tw == 64 && th == 8 && tf == 14) {
        place(kPtt, pt, pttX, pttY);
    } else if (k == 3 && !hudWords) {
        // (no words picture in any call yet: the native box, at the bottom on the card's side)
        const auto& T = l.src[3];
        const float st = 0.46f;
        place(T, st, side ? left + cardW - st / K * (T.x1 - T.x0) : left, Y(0.925f));
    } else {
        shown = false;
    }
    if (!shown) {
        a.scaleX = a.scaleY = 0.f;  // (left out: off the screen)
        a.shiftX = a.shiftY = 4.f;
    } else if (s_screenSpaceSent != 1) {
        s_screenSpaceSent = 1;  // (the next draw's screenSpace2D puts the game's mode back)
        aur(GX_AURORA_SET_SCREEN_SPACE_2D);
        fifo::write_u8(1);
    }
    // the card's place for the HUD's frame (frame fractions); only with a face on it: between the lines' end and the
    // original screen no empty frame stays on the HUD
    const auto fx = [](float ndc) { return (ndc + 1.f) * 0.5f; };
    const auto fy = [](float ndc) { return (1.f - ndc) * 0.5f; };
    if (faceHere)
        codecLiveCard(side, fx(left), fy(top), fx(left + cardW), fy(bottom), fy(stripY1 + padY * 0.5f), aspect,
                      fx(X(boxCentre) + cardW * 0.5f));
    sendProjection(0.f, false, 0.f, &a);
    return true;
}

// Codec centered (setting codec_center: 1 centered, 2 centered and larger): on the game's own Codec screen the
// text box goes and the panel - the two faces in their frames, the frequency strip between them, MEM. and TUNE -
// moves down from the upper half to the middle of the screen (its measured span y 0.066..0.830, centre 0.45),
// larger by 15% with 2 (the frame's sides, x +-0.855, still on the screen); whole-screen pieces (the frozen
// picture, the veil, the scan lines) stay. The box
// (CodecLayout T) loses its words (the 512x120 picture) and its 8x8 frame pieces; anything else drawn in it is a
// choice the call asks for (Mei Ling's save prompt, the memory list): that frame and the next 30 keep the game's
// whole screen, so a choice is never hidden. With the live Codec on too, whenever a call is on the Codec's own screen (the
// tuner, the call before it goes to the game, L3 + R3): every call was taken for one on the HUD, which lays the pieces out
// itself, and the setting did nothing.
// MGSTT_CODEC_CENTER=<0-2> overrides the setting.
u64 s_codecNativeFrame = ~0ull;  // the last frame the game's Codec screen drew its frozen picture
u64 s_codecChoiceUntil = 0;  // the game's whole screen up to this frame (a choice in the box)
void codecNativeNote() { s_codecNativeFrame = s_frames; }
bool codecCenterClip(const u8* p, u32 len) {
    static const char* env = rt::envGet("MGSTT_CODEC_CENTER");
    const int mode = env && *env ? std::clamp(atoi(env), 0, 2) : std::clamp(settings::get().codecCenter, 0, 2);
    // (Show subtitles off: the words left out of the box, centered or not; its choices stay)
    const bool noWords = !settings::get().subtitlesVisible;
    if ((!mode && !noWords) || s_codecNativeFrame != s_frames || realtimeCodecHudLayout() || gamesOwnDraw() ||
        !projectionKnown() || s_xfProj[6] == 0 || samplesCodecSnapshot())
        return false;
    float x0 = 0.f, x1 = 0.f, y0 = 0.f, y1 = 0.f;
    // (x1 == x0: a vertical line - the frame's sides - moves with the panel too)
    if (!drawExtent(p, len, x0, x1, &y0, &y1, true) || x1 < x0) return false;
    if (x1 - x0 > 1.9f && y1 - y0 > 1.3f) return false;  // (the whole screen)
    u32 tw = 0, th = 0, tf = 0, ta = 0;
    if (const u32 order = s_bp[0x28]; order & 0x40) {
        const u32 base = texRegBase(order & 7);
        const u32 image = s_bp[base + 0x08];
        tw = (image & 0x3FF) + 1, th = ((image >> 10) & 0x3FF) + 1, tf = (image >> 20) & 0xF;
        ta = (s_bp[base + 0x14] & 0x1FFFFF) << 5;
    }
    const float s = mode == 2 ? 1.15f : 1.f;
    const auto& box = codecLayout().src[3];
    const float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
    OrthoAdjustment a;
    if (cx >= box.x0 && cx <= box.x1 && cy >= box.y0 && cy <= box.y1) {
        const bool words = tf == 0 && tw == 512 && th == 120;
        const bool frame = tf == 6 && tw == 8 && th == 8;
        // "PRESS START + A BUTTON TO EXIT" (prompt_text.cpp), there in every frame of every call, seen only while no one
        // speaks: taken for a choice, it kept the whole original screen for good and the setting never showed
        if (tf == 8 && tw == 222 && th == 14) {
            if (!mode || s_frames <= s_codecChoiceUntil) return false;
            a.shiftY = std::min(0.f, -0.70f - cy);  // (under the panel)
            sendProjection(0.f, false, 0.f, &a);
            return true;
        }
        if (!words && !frame) {
            if (s_frames > s_codecChoiceUntil)
                logf("codec", "centered: a choice in the box (tex %ux%u fmt %u, y %.2f), the whole screen kept", tw, th,
                     tf, cy);
            s_codecChoiceUntil = s_frames + 30;
        }
        if (s_frames <= s_codecChoiceUntil && (mode || !words)) return false;
        if (words && mode && !noWords) {
            // the words go under the centered panel (its lower edge at -0.45 s), reflowed by the HUD as the live call's
            if (const u8* d = physPtr(ta, 512 * 120 / 2)) {
                codecLiveText(d, tw, th);
                codecCenteredWords(0.84f * s, (1.f + 0.45f * s) * 0.5f + 0.015f, 0.975f);
            }
        } else if (!words && !mode) {
            return false;  // (not centered: only the words leave)
        }
        a.scaleX = a.scaleY = 0.f;  // (left out: off the screen)
        a.shiftX = a.shiftY = 4.f;
    } else {
        if (!mode || s_frames <= s_codecChoiceUntil) return false;
        constexpr float kPanelCentre = 0.45f;
        a.scaleX = a.scaleY = s;
        a.shiftY = -kPanelCentre * s;
    }
    sendProjection(0.f, false, 0.f, &a);
    return true;
}

void screenSpace2D() {
    const bool ortho = projectionKnown() && s_xfProj[6] != 0;
    const bool wideMenus = settings::get().aspect != settings::Aspect::R4_3 && (gameInTitle() || cardListShown());
    const u8 want = !ortho                                                                 ? 0
                    : wideMenus                                                            ? 1
                    : samplesCodecSnapshot()                                               ? 1
                    : s_scopeDraw                                                          ? 2
                    : ((s_screenSpaceWindow && asFloat(s_xfProj[0]) != 1.f) || s_ringDraw) ? 1
                                                                                           : 0;
    if (want == s_screenSpaceSent) return;
    s_screenSpaceSent = want;
    static int logs = 0;
    if (s_copyLog && logs < 20) {
        logs++;
        logf("gfx", "screen-space 2D %s (projection p0 %g)",
             want == 2 ? "kept"
             : want    ? "on"
                       : "off",
             asFloat(s_xfProj[0]));
    }
    aur(GX_AURORA_SET_SCREEN_SPACE_2D);
    fifo::write_u8(want);
}

// --- movies filling the screen -------------------------------------------------------------
bool s_fillWindow = false, s_fillSent = false;
float s_fillShiftX = 0.f, s_fillShiftY = 0.f;

void fillScreen() {
    const float dx = s_fillWindow ? s_projShiftX : 0.f;
    const float dy = s_fillWindow ? s_projShiftY : 0.f;
    if (s_fillWindow == s_fillSent && dx == s_fillShiftX && dy == s_fillShiftY) return;
    s_fillSent = s_fillWindow;
    s_fillShiftX = dx;
    s_fillShiftY = dy;
    aur(GX_AURORA_SET_FILL_SCREEN);
    fifo::write_u8(s_fillWindow ? 1 : 0);
    fifo::write_f32(dx);
    fifo::write_f32(dy);
}

// Debugging: MGSTT_GX_SKIP=<first>-<last>:<filter>[;...] drops the draws matching <filter> while
// the retrace count is in [first, last] (s<first>-<last>: seconds since the start instead; the
// retrace count runs ahead while a cinematic is skipped, and with the frame rate). Filters: v<VCD low hex> (e.g. v1E00),
// p<primitive hex> (e.g. pB8), t<map 0 image address hex> (BP 0x94 value, e.g. t47F9B),
// b<BP 0x41 blend mode hex>, z<BP 0x40 z mode hex>, i<first>-<last> (draw index within the
// frame, decimal), or * (everything). One rule per window: screenshots taken
// meanwhile show what each group of draws is.
struct SkipRule {
    u64 first, last;
    bool seconds;
    char kind;
    u32 value, value2;
};
std::vector<SkipRule> parseSkipRules() {
    std::vector<SkipRule> rules;
    const char* s = rt::envGet("MGSTT_GX_SKIP");
    while (s && *s) {
        char* end;
        SkipRule r{};
        r.seconds = *s == 's';
        if (r.seconds) s++;
        r.first = strtoull(s, &end, 10);
        r.last = *end == '-' ? strtoull(end + 1, &end, 10) : r.first;
        if (*end != ':') break;
        r.kind = end[1];
        if (r.kind == '*') {
            end += 2;
        } else if (r.kind == 'i') {
            r.value = u32(strtoul(end + 2, &end, 10));
            r.value2 = *end == '-' ? u32(strtoul(end + 1, &end, 10)) : r.value;
        } else {
            r.value = u32(strtoul(end + 2, &end, 16));
        }
        rules.push_back(r);
        logf("gfx", "skip rule: vblanks %llu-%llu drop %c%X", (unsigned long long)r.first, (unsigned long long)r.last,
             r.kind, r.value);
        s = *end == ';' ? end + 1 : end;
    }
    return rules;
}
bool skipDraw(u8 op) {
    static const std::vector<SkipRule> rules = parseSkipRules();
    const u32 draw = s_frameDraws++;
    s_efbFresh = false;
    if (projectionKnown() && s_xfProj[6] == 0) s_frameWorldDraws++;
    static u64 announced = ~0ull;
    for (size_t i = 0; i < rules.size(); i++) {
        const SkipRule& r = rules[i];
        static const u64 startTb = tbNow();
        const u64 now = r.seconds ? (tbNow() - startTb) / kTbClock : s_vblanks;
        if (now < r.first || now > r.last) continue;
        if (announced != i) {
            announced = i;
            logf("gfx", "skip rule %zu active (vblank %llu, frame %llu)", i, (unsigned long long)s_vblanks,
                 (unsigned long long)s_frames);
        }
        if (r.kind == '*' || (r.kind == 'v' && s_vcdLo == r.value) || (r.kind == 'p' && (op & 0xF8) == r.value) ||
            (r.kind == 't' && (s_bp[0x94] & 0xFFFFFF) == r.value) ||
            (r.kind == 'i' && draw >= r.value && draw <= r.value2) ||
            (r.kind == 'b' && (s_bp[0x41] & 0xFFFF) == r.value) || (r.kind == 'z' && (s_bp[0x40] & 0x1F) == r.value))
            return true;
    }
    return false;
}

}  // namespace gx_impl
}  // namespace rt::gfx
