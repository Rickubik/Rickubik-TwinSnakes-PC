// The GX bridge: textures and palettes.
// ---------------------------------------------------------------------------------------
// textures and palettes
// ---------------------------------------------------------------------------------------
#include "gx_bridge_internal.h"

namespace rt::gfx {
namespace gx_impl {

// Which maps' registers were written since the map was last sent, and how many times a palette was loaded or took a slot:
// a draw that finds neither has nothing to send (most have: a model's parts share their textures).
u8 s_texDirty = 0xFF;
u32 s_tlutEpoch = 1;
static u8 s_texPalettes = 0;  // the maps whose format has a palette
static u32 s_tlutSeen = 0;
static u64 s_texFrame = ~0ull;

u32 texRegBase(u32 map) { return map < 4 ? 0x80 + map : 0xA0 + (map - 4); }
bool isPalette(u32 fmt) { return fmt == 8 || fmt == 9 || fmt == 10; }

// Bind the palette the texture names (TX_SETTLUT: TMEM offset + format) to an Aurora slot.
u32 bindTlut(u32 tlutReg) {
    const u32 tmem = tlutReg & 0x3FF, fmt = (tlutReg >> 10) & 3;
    auto it = s_tlutLoads.find(tmem);
    if (it == s_tlutLoads.end()) return 0;
    TlutLoad& ld = it->second;
    const u32 bytes = ld.entries * 2;
    const u8* src = physPtr(ld.addr, bytes);
    if (!src) return 0;
    if (!ld.hashed) {  // (once a load; see TlutLoad)
        ld.hash = XXH3_64bits(src, bytes);
        ld.hashed = true;
    }
    const u64 key = ld.hash ^ (u64(fmt) << 60) ^ (u64(ld.entries) << 40);
    u32& id = s_tlutIds[key];
    if (!id) id = s_nextTlutId++;
    u32 slot = 0;
    for (; slot < 16; slot++)
        if (s_tlutSlots[slot].tmem == tmem && s_tlutSlots[slot].fmt == fmt) break;
    if (slot == 16) slot = (s_tlutNext++) % 16;
    TlutSlot& s = s_tlutSlots[slot];
    if (s.tmem != tmem || s.fmt != fmt || s.id != id || s.addr != ld.addr || s.entries != ld.entries) {
        s = {tmem, fmt, ld.addr, ld.entries, id};
        s_tlutEpoch++;
        aur(GX_AURORA_LOAD_TLUT);
        fifo::write_u8(u8(slot));
        fifo::write_u64(reinterpret_cast<u64>(src));
        fifo::write_u32(fmt);
        fifo::write_u16(u16(ld.entries));
        fifo::write_u32(id);
        fifo::write_u32(0);
    }
    return slot;
}

std::unordered_map<u64, TexInfo> s_texInfo;
u32 s_nextTexId = 1;
// bits a texel takes in memory: texture formats (GX_TF_*) and EFB copy formats (copyFormat)
u32 texelBits(u32 fmt) {
    switch (fmt) {
    case 0x00:
    case 0x08:
    case 0x0E:
    case 0x20:
    case 0x30: return 4;  // I4 C4 CMPR, R4 Z4
    case 0x01:
    case 0x02:
    case 0x09:
    case 0x11:
    case 0x22:
    case 0x27:
    case 0x28:
    case 0x29:
    case 0x2A:
    case 0x39:
    case 0x3A: return 8;  // I8 IA4 C8, Z8 RA4 A8 R8 G8 B8 Z8M Z8L
    case 0x06:
    case 0x16:
    case 0x26: return 32;  // RGBA8, Z24X8 YUVA8
    default: return 16;
    }
}

std::unordered_map<u32, CopyDest> s_copyDests;
std::unordered_set<u32> s_dispDests;  // display copy (XFB) destinations: their memory says nothing

u32 textureBytes(u32 fmt, u32 w, u32 h, u32 levels) {
    u32 bw = 4, bh = 4, bytes = 32;
    switch (fmt) {
    case 0:
    case 8:
    case 14:
        bw = 8;
        bh = 8;
        break;  // I4 C4 CMPR
    case 1:
    case 2:
    case 9:
        bw = 8;
        bh = 4;
        break;  // I8 IA4 C8
    case 6: bytes = 64; break;  // RGBA8
    default: break;  // 4x4 blocks of 32 bytes
    }
    u32 total = 0;
    for (u32 l = 0; l < levels; l++) {
        total += ((w + bw - 1) / bw) * ((h + bh - 1) / bh) * bytes;
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    return total;
}

bool menuTexLive() {
    static const bool on = !rt::envGet("MGSTT_MENU_TEX_LIVE") || atoi(rt::envGet("MGSTT_MENU_TEX_LIVE")) != 0;
    return on;
}
bool menuTexTrace() {
    static const bool on = envFlag("MGSTT_MENU_TEX_TRACE");
    return on;
}
bool menuLabelTexture(u32 image0) {
    const u32 fmt = (image0 >> 20) & 0xF, w = (image0 & 0x3FF) + 1, h = ((image0 >> 10) & 0x3FF) + 1;
    return (fmt == 8 || fmt == 9 || fmt == 14) && w >= 8 && w <= 640 && h % 14 == 0 && h <= 84 &&
           (titleScreenUp() || optionsScreenUp());
}

void textureIdentity(u32 addr, u32 image0, bool mips, u32 levels, const u8* host, u32& id, u32& version) {
    id = version = 0;
    if (s_copyDests.count(addr)) return;  // render target: let Aurora resolve it every time
    const u32 fmt = (image0 >> 20) & 0xF, w = (image0 & 0x3FF) + 1, h = ((image0 >> 10) & 0x3FF) + 1;
    const u32 bytes = textureBytes(fmt, w, h, levels);
    if (!physPtr(addr, bytes)) return;
    const u64 key = (u64(addr) << 32) ^ (u64(image0) << 1) ^ (mips ? 1 : 0) ^ (u64(levels) << 56);
    TexInfo& t = s_texInfo[key];
    if (!t.id) t.id = s_nextTexId++;
    // Rehashed once a frame, but no more than 60 times a second: at 144 fps hashing every frame
    // was ~9% of the time. Small title/options labels need immediate invalidation when memory is reused.
    const u64 now = tbNow();
    const bool oldRefresh = t.frame != s_frames && (!t.hashTb || now - t.hashTb >= kTbClock / 60);
    const bool label = (menuTexLive() || menuTexTrace()) && menuLabelTexture(image0);
    if (oldRefresh || label) {
        const u64 hsh = XXH3_64bits(host, bytes);
        if (hsh != t.hash && t.version && !oldRefresh && menuTexTrace()) {
            static u32 logs = 0;
            static std::unordered_map<u64, u64> lastChange;
            auto it = lastChange.find(key);
            if (logs < 64 && (it == lastChange.end() || it->second != hsh)) {
                lastChange[key] = hsh;
                ++logs;
                logf("gfx",
                     "menu texture reused: addr %08X %ux%u fmt %u hash %016llX -> %016llX "
                     "frame %llu vi %u skipped-by %s live %u",
                     addr, w, h, fmt, (unsigned long long)t.hash, (unsigned long long)hsh, (unsigned long long)s_frames,
                     viRetraceCount(), t.frame == s_frames ? "same-frame" : "60Hz-throttle", unsigned(menuTexLive()));
            }
        }
        if (oldRefresh || (label && menuTexLive())) {
            t.hashTb = now;
            if (hsh != t.hash) {
                t.hash = hsh;
                t.version++;
            }
            t.frame = s_frames;
        }
    }
    id = t.id;
    version = t.version;
}

namespace {
void bakedPrompts(u32 tlutReg, u32 fmt, u32 addr, u32 w, u32 h) {
    {  // prompts baked into textures (button_icons.cpp, prompt_text.cpp; they only look at a few sizes)
        const u32 bytes0 = textureBytes(fmt, w, h, 1);
        buttonIconsNoteTexture(fmt, w, h, physPtr(addr, bytes0), bytes0);
        const bool codecPanel =
            (fmt == 8 || fmt == 9 || fmt == 14) && codecShown() &&
            ((w == 48 && h == 77) || (w == 180 && h == 12) || (w == 64 && h == 8) || (w == 152 && h == 22));
        if (codecPanel) {  // the strip's pieces: 4x with the texture packs (subtitles_hd.cpp)
            const auto it = isPalette(fmt) ? s_tlutLoads.find(tlutReg & 0x3FF) : s_tlutLoads.end();
            const bool pal = it != s_tlutLoads.end();
            codecPanelNoteTexture(fmt, w, h, physPtr(addr, bytes0), (tlutReg >> 10) & 3,
                                  pal ? physPtr(it->second.addr, it->second.entries * 2) : nullptr,
                                  pal ? it->second.entries : 0);
        }
        if ((fmt == 8 && w == 222 && h == 14) || (fmt == 9 && w == 224 && h == 12)) {
            const auto it = s_tlutLoads.find(tlutReg & 0x3FF);
            if (it != s_tlutLoads.end())
                promptTextNoteTexture(fmt, w, h, physPtr(addr, bytes0), bytes0, (tlutReg >> 10) & 3,
                                      physPtr(it->second.addr, it->second.entries * 2), it->second.entries);
        } else if (fmt == 14 && ((w == 330 && h == 14) || (w == 170 && h == 42))) {  // the call, the torture
            promptTextNoteTexture(fmt, w, h, physPtr(addr, bytes0), bytes0, 0, nullptr, 0);
            if (w == 330) realtimeCodecIncomingPrompt();  // (a mission call rings - it goes live)
        } else if ((fmt == 8 || fmt == 9) && h % 14 == 0 && h <= 84 &&
                   w <= 640) {  // menu labels (menu_labels.cpp; C8 too)
            const auto it = s_tlutLoads.find(tlutReg & 0x3FF);
            if (it != s_tlutLoads.end()) {
                const u8* tlutAt = physPtr(it->second.addr, it->second.entries * 2);
                if (fmt == 8 && w == 342 && h == 14)  // the call as a translation of the discs has it
                    promptTextNoteTexture(fmt, w, h, physPtr(addr, bytes0), bytes0, (tlutReg >> 10) & 3, tlutAt,
                                          it->second.entries);
                menuLabelsNoteTexture(fmt, w, h, physPtr(addr, bytes0), bytes0, (tlutReg >> 10) & 3, tlutAt,
                                      it->second.entries);
            }
        } else if (fmt == 14 && h % 14 == 0 && h <= 84 && w >= 8 &&
                   w <= 640) {  // the European disc's labels (menu_labels.cpp; all of them, for their translation)
            menuLabelsNoteTexture(fmt, w, h, physPtr(addr, bytes0), bytes0, 0, nullptr, 0);
        } else if (fmt == 1 && w == 512 && h == 320) {  // the boot intro movie's luma: its 4K remake (intro4k.cpp)
            intro4kNoteTexture(physPtr(addr, bytes0), bytes0);
        } else if (fmt == 14 && w == 512 && h == 448) {  // a boot logo: covered when the PSX boot shows it
            bootLogoNoteTexture(physPtr(addr, bytes0), bytes0);
        } else if (fmt == 9 && w == 402 && h == 104) {  // the disc change screen's logo: covered around our animation
            discScreenNoteTexture(physPtr(addr, bytes0), bytes0);
        } else if (fmt == 14 && ((w == 104 && h == 178) || (codecShown() && w >= 16 && w < 104 && h >= 16 && h < 120 &&
                                                            codecOverlayTexture(addr)))) {
            // the codec's faces and their overlays: 4x with the texture packs (subtitles_hd.cpp)
            if (w == 104 && h == 178) s_codecFaceTexAt = addr;
            codecFaceNoteTexture(fmt, w, h, physPtr(addr, bytes0), bytes0);
        } else if ((fmt == 0 && ((w == 504 && h == 80) || (w == 576 && h == 64))) ||
                   (fmt == 3 && w == 536 && h == 168)) {
            // a subtitle line, an area name: HD; the PT-BR translation's area name cards: their size (subtitles_hd.cpp)
            subtitlesNoteTexture(fmt, w, h, physPtr(addr, bytes0), bytes0);
        }
    }
}
}  // namespace

void prepareTextures() {
    // the title's and the options' labels are looked at in every draw: their memory is used again within a picture
    const bool labels = (titleScreenUp() || optionsScreenUp()) && (menuTexLive() || menuTexTrace());
    u32 look = s_texDirty | (s_tlutSeen != s_tlutEpoch ? s_texPalettes : 0u);
    if (labels || s_texFrame != s_frames) look = 0xFF;
    if (!look) return;
    s_texFrame = s_frames;
    s_tlutSeen = s_tlutEpoch;  // (a slot taken below is seen by the next draw: it may have been an earlier map's)
    for (; look; look &= look - 1) {
        const u32 m = u32(__builtin_ctz(look));
        const u8 bit = u8(1u << m);
        const bool dirty = s_texDirty & bit;
        TexMap& t = s_tex[m];
        const u32 base = texRegBase(m);
        const u32 image3 = s_bp[base + 0x14];
        const u32 tlutReg = s_bp[base + 0x18];
        const u32 image0 = s_bp[base + 0x08];
        const u32 fmt = (image0 >> 20) & 0xF;
        // re-sent when the registers change, once a frame (contents may change behind
        // unchanged registers: movies, render targets), and for palettes when the palette bound
        // to them changed (a new load, or its Aurora slot taken by another's)
        const bool pal = isPalette(fmt);
        s_texPalettes = u8(pal ? s_texPalettes | bit : s_texPalettes & ~bit);
        const bool watchLabel = labels && menuLabelTexture(image0);
        if (!watchLabel && !dirty && t.frame == s_frames && !pal) continue;
        const u32 addr = (image3 & 0x1FFFFF) << 5;
        u8* host = addr ? physPtr(addr, 32) : nullptr;
        // (bound only for a texture there: binding takes one of Aurora's 16 palette slots)
        const u32 tlut = pal && host ? bindTlut(tlutReg) : 0;
        if (!watchLabel && !dirty && t.frame == s_frames && tlut == t.tlutSlot && s_tlutSlots[tlut].id == t.tlutId)
            continue;
        s_texDirty &= u8(~bit);
        t.frame = s_frames;
        t.tlutSlot = tlut;
        t.tlutId = pal && host ? s_tlutSlots[tlut].id : 0;
        if (!addr) continue;
        const u32 w = (image0 & 0x3FF) + 1, h = ((image0 >> 10) & 0x3FF) + 1;
        if (!host) continue;
        if (const auto it = s_copyDests.find(addr); it != s_copyDests.end() && it->second.checked != s_frames) {
            it->second.checked = s_frames;
            const u8* mem = physPtr(addr, it->second.bytes);
            const u64 hsh = mem ? XXH3_64bits(mem, it->second.bytes) : it->second.hash;
            if (hsh != it->second.hash) {  // see CopyDest
                CopyDest& c = it->second;
                const bool same = (w == c.w && h == c.h && texelBits(fmt) == c.bits) || s_dispDests.count(addr);
                static u32 logs = 0;
                if (logs < 50 && ++logs)
                    logf(
                        "gfx",
                        "texture at %08X (%ux%u, %u bits): memory changed since an EFB copy (%ux%u, %u bits) went there: %s",
                        addr, w, h, texelBits(fmt), c.w, c.h, c.bits, same ? "still the copy" : "copy dropped");
                if (same) {
                    c.hash = hsh;
                } else {
                    s_copyDests.erase(it);
                    aur(GX_AURORA_DESTROY_COPY_TEX);
                    fifo::write_u64(reinterpret_cast<u64>(host));
                }
            }
        }
        const u32 mode0 = s_bp[base + 0x00], mode1 = s_bp[base + 0x04];
        const u32 minFilter = (mode0 >> 5) & 7;
        const bool mips =
            (minFilter == 1 || minFilter == 2 || minFilter == 5 || minFilter == 6) && ((mode1 >> 8) & 0xFF) > 0;
        if (((w == 104 && h == 178) || (w == 504 && h == 80) || (w == 330 && h == 14)) &&
            (realtimeCodecTracing() || codecHudPreviewEnabled())) {
            const u32 bytes = textureBytes(fmt, w, h, 1);
            const u8* texels = bytes ? physPtr(addr, bytes) : nullptr;
            if (texels) {
                const u64 hash = XXH64(texels, bytes, 0);
                if (realtimeCodecTracing()) realtimeCodecTexture(addr, fmt, w, h, hash);
                if (codecHudPreviewEnabled()) codecHudNoteTexture(addr, fmt, w, h, texels, hash);
            }
        }
        static const bool logTex = envFlag("MGSTT_TEX_LOG");
        static const bool logTexOnce = logTex && rt::envGet("MGSTT_TEX_LOG") && atoi(rt::envGet("MGSTT_TEX_LOG")) == 2;
        static std::unordered_map<u64, u64> s_texLogSec;  // (MGSTT_TEX_LOG=2: once a second per texture)
        bool texLogNow = logTex;
        if (logTexOnce) {
            const u64 key = (u64(addr) << 32) ^ (u64(w) << 20) ^ (u64(h) << 8) ^ (u64(fmt) << 4) ^ m;
            const u64 sec = SDL_GetTicksNS() / 1000000000ull + 1;
            u64& last = s_texLogSec[key];
            texLogNow = last != sec;
            last = sec;
        }
        if (texLogNow) {
            // with Dolphin's replacement name (tex1_<w>x<h>[_m]_<XXH64 of level 0>[_<palette>]_<fmt>)
            const u32 bytes0 = textureBytes(fmt, w, h, 1);
            const u8* all = physPtr(addr, bytes0);
            const u64 h64 = all ? XXH64(all, bytes0, 0) : 0;
            logf("tex", "map %u: %08X %ux%u fmt %u tlut %u mips %d mode0 %06X mode1 %06X: tex1_%ux%u%s_%016llx%s_%u", m,
                 addr, w, h, fmt, tlut, int(mips), mode0, mode1, w, h, mips ? "_m" : "", (unsigned long long)h64,
                 isPalette(fmt) ? "_<tlut>" : "", fmt);
        }
        bakedPrompts(tlutReg, fmt, addr, w, h);
        // diagnostic: capture candidate font bindings specifically while HUD inventory is open.
        // No modification to texture pixels, caches or native drawing in this probe.
        if (envFlag("MGSTT_HUD_ATLAS_TRACE") && w >= 64 && w <= 1024 && h >= 8 && h <= 256 &&
            !s_copyDests.count(addr)) {
            bool opening = false;
            const int side = hudWindowSide(&opening);
            if (side != 0) {
                const u8* pixels = physPtr(addr, textureBytes(fmt, w, h, 1));
                const u8* palette = nullptr;
                u32 entries = 0;
                if (isPalette(fmt)) {
                    const auto it = s_tlutLoads.find(tlutReg & 0x3FF);
                    if (it != s_tlutLoads.end()) {
                        entries = it->second.entries;
                        palette = physPtr(it->second.addr, entries * 2);
                    }
                }
                if (pixels && (!isPalette(fmt) || palette)) {
                    const std::string identity = texdump::name(fmt, w, h, mips, pixels, palette, entries);
                    static std::set<std::pair<int, std::string>> reported;
                    if (reported.size() < 512 && reported.emplace(side, identity).second)
                        logf("hud", "atlas candidate side=%d opening=%d %s addr=%08X", side, int(opening),
                             identity.c_str(), addr);
                }
            }
        }
        if (texdump::directory() && !s_copyDests.count(addr)) {  // MGSTT_TEX_DUMP (tex_dump.cpp)
            const u8* all = physPtr(addr, textureBytes(fmt, w, h, 1));
            const u8* pal = nullptr;
            u32 entries = 0, palFmt = 0;
            if (isPalette(fmt)) {
                const auto it = s_tlutLoads.find(tlutReg & 0x3FF);
                if (it != s_tlutLoads.end()) {
                    entries = it->second.entries;
                    pal = physPtr(it->second.addr, entries * 2);
                    palFmt = (tlutReg >> 10) & 3;
                }
            }
            texdump::dump(fmt, w, h, mips, all, palFmt, pal, entries);
        }
        aur(GX_AURORA_LOAD_TEXOBJ);
        fifo::write_u8(u8(m));
        fifo::write_u64(reinterpret_cast<u64>(host));
        fifo::write_u32(w);
        fifo::write_u32(h);
        fifo::write_u32(fmt);
        fifo::write_u32(tlut);
        fifo::write_u8(mips ? 1 : 0);
        u32 id, version;
        const u32 levels = mips ? ((mode1 >> 8) & 0xFF) / 16 + 1 : 1;
        textureIdentity(addr, image0, mips, levels, host, id, version);
        fifo::write_u32(id);
        fifo::write_u32(version);
    }
}

}  // namespace gx_impl
}  // namespace rt::gfx
