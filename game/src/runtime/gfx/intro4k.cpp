// The 4K intro: the boot intro's movie - the KONAMI and
// KONAMI COMPUTER ENTERTAINMENT JAPAN logos, 462 pictures of 512x320 - shown from a 3840x2160 remake of it.
//
// With the 4K intro mod on (mods/intro-4k: intro-v22-4k-v160-<en|ptbr>.mp4, H.264, 462 pictures at 30 a second as the
// game's movie), the movie the game plays before its title screen the first time (gx_bridge.cpp hands this file every
// 512x320 I8 texture it binds: the movie's Y plane) is covered by the 4K one, in step by the time since its first
// picture way; the table of the pictures' SHA-1 does not match this port's textures). A
// thread of its own decodes the MP4 through Media Foundation (loaded at run time: Windows N editions have none - then
// the game's own intro), converts each NV12 picture to RGBA and keeps a few ahead of the one asked for; the draw
// thread puts the right one in one texture. Drawn over the whole window (16:9, in the middle), over the
// game, under this port's windows. The game's own movie, its timing and its sounds go on underneath. Movies after the
// title screen (the credits'): the game's own. PT-BR: the PT-BR file (its "Apresenta", as the lang-pt-br mod's movie);
// any other language: the English one.
//
// The default was not this 4K picture but its Intro Remake: the
// PlayStation intro remade at 60 pictures a second, 900 pictures (15 s), in Brazilian Portuguese or English; with the
// HD textures on its 1080p file, off its file in the original resolution (sd480). It is shown in step with its own
// 60 Hz clock from the game movie's first picture; black until its first picture is decoded, the last good one held
// when the decoder is late and after its last one - the game's own movie never shows in between. The other languages
// get the game's own intro, as there (no remake in them). Without the remake's files: the 4K one above.
#include "../scene_library.h"
#include "../file_mods.h"
#include "../mods.h"  // (userDir, disc-media.ini)
#include "../runtime.h"
#include "../settings.h"

#include <aurora/imgui.h>
#include <imgui.h>

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_pixels.h>
#include <SDL3/SDL_surface.h>
#include <SDL3/SDL_timer.h>
#include <xxhash.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <windows.h>  // (NOMINMAX, WIN32_LEAN_AND_MEAN: the build's)
#include <mfidl.h>
#include <mfreadwrite.h>
#endif

namespace rt::gfx {
namespace {

constexpr int kSlots = 4;
// the movie shown (chosen when the intro starts): its size and pictures a second
int s_cw = 3840, s_ch = 2160, s_fps = 30;

std::filesystem::path modDir() {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(filemods::modsDir().c_str()))) /
           "intro-4k";
}

bool modOn() {
    static int on = -1;
    if (on < 0) {
        on = 0;
        if (const char* e = rt::envGet("MGSTT_INTRO4K")) on = atoi(e) != 0;
        else
            for (const auto& m : filemods::list())
                if (m.name == "intro-4k") on = m.on;
    }
    return on != 0;
}

// what the game shows (game thread writes, draw thread reads): the boot intro's first picture (0: not the intro)
std::atomic<u64> s_startMs{0};
std::atomic<u64> s_seenMs{0};
std::atomic<u32> s_gen{0};  // showings of the intro (it plays again when the title screen waits)
u64 s_lastBindMs = 0;

// --- the decoder (its own thread) ----------------------------------------------------------------------------------
std::mutex s_m;
std::condition_variable s_cv;
struct Slot {
    int frame = -1;  // -1 free, -2 being written
    std::vector<u8> rgba;
};
Slot s_slot[kSlots];
int s_want = 0;
bool s_running = false, s_failed = false;
u64 s_lastAsk = 0;  // ms (SDL_GetTicks)
u64 s_drawn = 0, s_native = 0;  // (draw thread) frames drawn in 4K, the game's own while the movie plays

// NV12 (BT.709, limited range) to RGBA, in bands of rows on 4 threads (one thread: ~25 ms a 4K picture)
void nv12ToRgba(const u8* nv12, int w, int h, u8* out) {
    auto band = [=](int y0, int y1) {
        const u8* uvPlane = nv12 + size_t(w) * h;
        for (int y = y0; y < y1; y++) {
            const u8* yr = nv12 + size_t(y) * w;
            const u8* uv = uvPlane + size_t(y / 2) * w;
            u8* o = out + size_t(y) * w * 4;
            for (int x = 0; x < w; x++) {
                const int c = (int(yr[x]) - 16) * 76309, u = int(uv[x & ~1]) - 128, v = int(uv[x | 1]) - 128;
                const int r = (c + 117489 * v + 32768) >> 16, g = (c - 13975 * u - 34925 * v + 32768) >> 16,
                          b = (c + 138438 * u + 32768) >> 16;
                o[x * 4] = u8(std::clamp(r, 0, 255));
                o[x * 4 + 1] = u8(std::clamp(g, 0, 255));
                o[x * 4 + 2] = u8(std::clamp(b, 0, 255));
                o[x * 4 + 3] = 255;
            }
        }
    };
    constexpr int kParts = 4;
    std::thread parts[kParts - 1];
    const int step = (h / kParts) & ~1;
    for (int i = 0; i < kParts - 1; i++) parts[i] = std::thread(band, i * step, (i + 1) * step);
    band((kParts - 1) * step, h);
    for (auto& t : parts) t.join();
}

#if defined(_WIN32)
const GUID kMajor = {0x48eba18e, 0xf8c9, 0x4687, {0xbf, 0x11, 0x0a, 0x74, 0xc9, 0xf9, 0x6a, 0x8f}};
const GUID kSubtype = {0xf7e34c9a, 0x42e8, 0x4714, {0xb7, 0x4b, 0xcb, 0x29, 0xd7, 0x2c, 0x35, 0xe5}};
const GUID kFrameSize = {0x1652c33d, 0xd6b2, 0x4012, {0xb8, 0x34, 0x72, 0x03, 0x08, 0x49, 0xa3, 0x7d}};
const GUID kStride = {0x644b4e48, 0x1e02, 0x4516, {0xb0, 0xeb, 0xc0, 0x1c, 0xa9, 0xd4, 0x9a, 0xc6}};
const GUID kVideo = {0x73646976, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
const GUID kNv12 = {0x3231564e, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
const GUID kIid2D = {0x7dc9d5f9, 0x9ed9, 0x44ec, {0x9b, 0xbf, 0x06, 0x00, 0xbb, 0x58, 0x9f, 0xbb}};
const GUID kTime100ns = {};

struct Reader {
    HMODULE ole = nullptr, plat = nullptr, rw = nullptr;
    HRESULT(WINAPI* shutdown)() = nullptr;
    void(WINAPI* couninit)() = nullptr;
    IMFSourceReader* reader = nullptr;
    int w = 0, h = 0, pitch = 0, codedH = 0;
    bool started = false, com = false;
    std::vector<u8> nv12;

    ~Reader() {
        if (reader) reader->Release();
        if (started) shutdown();
        if (com) couninit();
    }
    bool fail(const char* what, HRESULT hr) {
        logf("gfx", "4K intro: %s failed (0x%08lX): the game's own intro", what, static_cast<unsigned long>(hr));
        return false;
    }
    bool layout(bool first) {
        IMFMediaType* got = nullptr;
        if (FAILED(reader->GetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &got))) return false;
        UINT64 size = 0;
        UINT32 stride = 0;
        got->GetUINT64(kFrameSize, &size);
        if (FAILED(got->GetUINT32(kStride, &stride))) stride = 0;
        got->Release();
        const int fw = int(size >> 32), fh = int(size & 0xFFFFFFFFu);
        if (first) {
            w = fw, h = fh;
            if (fw == s_cw && fh > s_ch && fh - s_ch < 64) h = s_ch;  // (a decoder that pads 2160 rows up)
        }
        if (fw != w || fh < h || fh - h >= 64 || (w & 1) || (h & 1) || w <= 0 || h <= 0 || w > 8192 || h > 8192)
            return false;
        codedH = fh;
        pitch = int(stride) >= w ? int(stride) : w;
        return true;
    }
    bool open(const std::filesystem::path& path) {
        ole = LoadLibraryW(L"ole32.dll");
        plat = LoadLibraryW(L"mfplat.dll");
        rw = LoadLibraryW(L"mfreadwrite.dll");
        if (!ole || !plat || !rw) return fail("loading Media Foundation (mfplat, mfreadwrite)", 0);
        auto coinit = reinterpret_cast<HRESULT(WINAPI*)(LPVOID, DWORD)>(
            reinterpret_cast<void*>(GetProcAddress(ole, "CoInitializeEx")));
        couninit = reinterpret_cast<void(WINAPI*)()>(reinterpret_cast<void*>(GetProcAddress(ole, "CoUninitialize")));
        auto startup = reinterpret_cast<HRESULT(WINAPI*)(ULONG, DWORD)>(
            reinterpret_cast<void*>(GetProcAddress(plat, "MFStartup")));
        shutdown = reinterpret_cast<HRESULT(WINAPI*)()>(reinterpret_cast<void*>(GetProcAddress(plat, "MFShutdown")));
        auto attributes = reinterpret_cast<HRESULT(WINAPI*)(IMFAttributes**, UINT32)>(
            reinterpret_cast<void*>(GetProcAddress(plat, "MFCreateAttributes")));
        auto mediaType = reinterpret_cast<HRESULT(WINAPI*)(IMFMediaType**)>(
            reinterpret_cast<void*>(GetProcAddress(plat, "MFCreateMediaType")));
        auto fromUrl = reinterpret_cast<HRESULT(WINAPI*)(LPCWSTR, IMFAttributes*, IMFSourceReader**)>(
            reinterpret_cast<void*>(GetProcAddress(rw, "MFCreateSourceReaderFromURL")));
        if (!coinit || !couninit || !startup || !shutdown || !attributes || !mediaType || !fromUrl)
            return fail("GetProcAddress", 0);
        HRESULT hr = coinit(nullptr, COINIT_MULTITHREADED);
        if (FAILED(hr)) return fail("CoInitializeEx", hr);
        com = true;
        hr = startup(0x00020070u, 1u);  // MF_VERSION, MFSTARTUP_LITE
        if (FAILED(hr)) return fail("MFStartup", hr);
        started = true;
        IMFAttributes* attr = nullptr;  // (no D3D device: the decoder writes system memory)
        hr = attributes(&attr, 1);
        if (FAILED(hr)) return fail("MFCreateAttributes", hr);
        hr = fromUrl(path.c_str(), attr, &reader);
        attr->Release();
        if (FAILED(hr)) return fail("opening the MP4", hr);
        reader->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE);
        hr = reader->SetStreamSelection(DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM), TRUE);
        if (FAILED(hr)) return fail("SetStreamSelection", hr);
        IMFMediaType* want = nullptr;
        hr = mediaType(&want);
        if (FAILED(hr)) return fail("MFCreateMediaType", hr);
        want->SetGUID(kMajor, kVideo);
        want->SetGUID(kSubtype, kNv12);
        hr = reader->SetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, want);
        want->Release();
        if (FAILED(hr)) return fail("SetCurrentMediaType (NV12)", hr);
        if (!layout(true)) return fail("the picture size", 0);
        nv12.resize(size_t(w) * h * 3 / 2);
        return true;
    }
    bool rewind() {
        PROPVARIANT at;
        memset(&at, 0, sizeof at);
        at.vt = VT_I8;
        return SUCCEEDED(reader->SetCurrentPosition(kTime100ns, at));
    }
    // 1 a picture in nv12 (copy false: decoded and dropped), 0 the end, -1 an error
    int next(bool copy) {
        for (;;) {
            DWORD stream = 0, flags = 0;
            LONGLONG time = 0;
            IMFSample* sample = nullptr;
            if (FAILED(
                    reader->ReadSample(DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, &stream, &flags, &time, &sample)))
                return -1;
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
                if (sample) sample->Release();
                return 0;
            }
            if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) && !layout(false)) {
                if (sample) sample->Release();
                return -1;
            }
            if (!sample) continue;
            bool ok = true;
            if (copy) {
                IMFMediaBuffer* buffer = nullptr;
                ok = SUCCEEDED(sample->ConvertToContiguousBuffer(&buffer));
                if (ok) {
                    IMF2DBuffer* plane = nullptr;
                    BYTE* base = nullptr;
                    LONG p = pitch;
                    DWORD length = 0;
                    const bool locked2d = SUCCEEDED(buffer->QueryInterface(kIid2D, reinterpret_cast<void**>(&plane))) &&
                                          SUCCEEDED(plane->Lock2D(&base, &p));
                    if (!locked2d) {
                        if (plane) plane->Release(), plane = nullptr;
                        ok = SUCCEEDED(buffer->Lock(&base, nullptr, &length)) &&
                             length >= DWORD(size_t(pitch) * codedH * 3 / 2);
                        p = pitch;
                    }
                    if (ok && p >= w) {
                        const u8* y = base;
                        const u8* uv = base + size_t(p) * codedH;
                        for (int row = 0; row < h; ++row)
                            memcpy(nv12.data() + size_t(row) * w, y + size_t(row) * p, size_t(w));
                        for (int row = 0; row < h / 2; ++row)
                            memcpy(nv12.data() + size_t(w) * h + size_t(row) * w, uv + size_t(row) * p, size_t(w));
                    } else {
                        ok = false;
                    }
                    if (locked2d) plane->Unlock2D(), plane->Release();
                    else if (base) buffer->Unlock();
                    buffer->Release();
                }
            }
            sample->Release();
            return ok ? 1 : -1;
        }
    }
};
#else
// No decoder on this system yet: the disc's own movies play, as when the files are missing
struct Reader {
    int w = 0, h = 0;
    std::vector<u8> nv12;
    bool open(const std::filesystem::path&) {
        logf("gfx", "4K intro: no video decoder on this system: the game's own intro");
        return false;
    }
    bool rewind() { return false; }
    int next(bool) { return -1; }
};
#endif

void decoder(std::filesystem::path file) {
    Reader r;
    bool ok = r.open(file);
    if (ok && (r.w != s_cw || r.h != s_ch)) {
        logf("gfx", "intro: the MP4 is %dx%d, not %dx%d: the game's own intro", r.w, r.h, s_cw, s_ch);
        ok = false;
    }
    if (ok) logf("gfx", "4K intro: decoding %s (Media Foundation)", file.filename().string().c_str());
    int next = 0;
    bool ended = false;
    while (ok) {
        int slot = -1, want;
        bool rewind = false;
        {
            std::unique_lock lk(s_m);
            want = s_want;
            if (SDL_GetTicks() - s_lastAsk > 3000) break;  // (the intro is over: the memory goes back)
            bool held = false;
            for (int i = 0; i < kSlots; ++i) {
                const int f = s_slot[i].frame;
                if (f == want) held = true;
                if (slot < 0 && (f == -1 || (f >= 0 && f < want - 1))) slot = i;
            }
            if (!held && want < next - 1) rewind = true;  // (behind the file: from the start again)
            else if (slot >= 0 && !ended && next <= want + kSlots - 2) s_slot[slot].frame = -2;
            else slot = -1;
            if (!rewind && slot < 0) {
                s_cv.wait_for(lk, std::chrono::milliseconds(20));
                continue;
            }
        }
        if (rewind) {
            if (!r.rewind()) break;
            std::lock_guard lk(s_m);
            for (auto& s : s_slot)
                if (s.frame != -2) s.frame = -1;
            next = 0, ended = false;
            continue;
        }
        int got;
        while ((got = r.next(next >= want - 1)) == 1 &&
               next < want - 1) {  // (catching up: pictures passed are not converted)
            ++next;
            std::lock_guard lk(s_m);
            want = s_want;
        }
        if (got == 1) {
            auto& px = s_slot[slot].rgba;
            px.resize(size_t(s_cw) * s_ch * 4);
            nv12ToRgba(r.nv12.data(), s_cw, s_ch, px.data());
        }
        {
            std::lock_guard lk(s_m);
            s_slot[slot].frame = got == 1 ? next : -1;
        }
        if (got == 1) ++next;
        else if (got == 0) ended = true;
        else {
            logf("gfx", "4K intro: decoding failed at picture %d: the game's own intro", next);
            s_failed = true;
            break;
        }
    }
    std::lock_guard lk(s_m);
    if (!ok) s_failed = true;
    for (auto& s : s_slot) s = Slot{};
    s_running = false;
    logf("gfx", "intro: done (%d pictures decoded; frames drawn %llu, black before the first %llu)", next,
         static_cast<unsigned long long>(s_drawn), static_cast<unsigned long long>(s_native));
}

struct Shown {
    ImTextureID tex = 0;
    int frame = -1;
} s_shown;
u32 s_drawGen = 0;
bool s_chosen = false;
std::filesystem::path s_file;

}  // namespace

// --- gx_bridge.cpp: a 512x320 I8 texture bound (game thread) -------------------------------------------------------
bool discChangeVideoActive();
bool bootWindowClosed();  // (below)
void intro4kNoteTexture(const u8* data, u32 bytes) {
    if (!data || bytes != 512u * 320u || !modOn() || discChangeVideoActive()) return;
    const u64 now = SDL_GetTicks();
    if (now - s_lastBindMs > 5000) {  // a movie starts (a lone picture right after one ends is still that one)
        // (our logo began again in the middle of the pre-intro) the boot intro is the FIRST
        // movie of the run, once: the pre-intro (demo50a) has 512x320 movies too, and the PSX title may not have been
        // seen yet (the attract demo can start before its actor runs) - those got our remake over them, black
        // until its first picture. MGSTT_INTRO4K_ONCE=0: the old rule.
        static const bool once = !rt::envGet("MGSTT_INTRO4K_ONCE") || atoi(rt::envGet("MGSTT_INTRO4K_ONCE")) != 0;
        // The boot intro movie is in the
        // PAL init stage only (and in the Brazilian translation's, made from it): USA, Japan and Korea in their own
        // languages have none, so the first 512x320 movie of the run was the pre-intro's monitor. Now a movie is the
        // boot intro only in the boot window (before the remake started by itself, see bootRemakeTick); never in a
        // cutscene. MGSTT_BOOT_REMAKE_SELF=0: the old rule.
        const bool intro = !psxTitleSeen() && !(once && s_gen.load() > 0) && !bootWindowClosed();
        s_startMs = intro ? now : 0;
        if (intro) ++s_gen;
        logf("gfx", "intro: a 512x320 movie starts%s",
             intro ? " before the title screen: the boot intro, ours over it" : ": not the boot intro");
    }
    s_lastBindMs = now;
    if (s_startMs.load()) s_seenMs = now;
}

// --- the boot logos the remake already shows -------------------------------------------------------
// with the PSX boot (the remake) on, the game's own red KONAMI logo and its "KONAMI COMPUTER ENTERTAINMENT JAPAN
// PRESENTS" screen that follows are redundant (the remake has both) - without the remake they stay. From the first
// KONAMI logo texture (512x448 CMPR, the three of the HD pack's Intro folder, the same names in every region) until the
// next logo (Silicon Knights, Kojima Productions or Dolby), or 9 s at most, the picture is black. Only when the remake
// was shown in this run. MGSTT_BOOT_LOGO_COVER=0: shown as before.
namespace {
std::atomic<int> s_logoState{0};  // 0 not yet, 1 covering, 2 done
std::atomic<u64> s_logoT0{0};
// after the title was seen (the attract loop) the red KONAMI logo is black while its texture is bound (each
// picture binds it; 400 ms after the last bind it is shown again - nothing else is held). MGSTT_BOOT_LOGO_LOOP=0: shown
//.
std::atomic<u64> s_loopKonami{0};
}  // namespace

// (the red KONAMI and "KONAMI COMPUTER ENTERTAINMENT JAPAN APRESENTA" still
// shown with the PSX boot on) The red KONAMI comes BEFORE the boot intro movie (KONAMI at 9.0 s, the
// remake from 10.1 s), and the cover waited for the remake to have started (s_gen) - it never covered anything (no
// boot-logo trace). Cover the logos when the remake will play in this run: the mod on, a remake for the
// language (pt-br, en) on disk. The cover lasts to the next logo (Kojima at 26 s in that run): 30 s at most.
bool remakeWillPlay() {
    static int will = -1;
    if (will < 0) {
        const std::string l = settings::languageNow();
        std::error_code ec;
        will = 0;
        if (modOn() && (l == "pt-br" || l == "en"))
            for (const char* f : {"-1080p-60fps.mp4", "-sd480-60fps.mp4"})
                if (std::filesystem::is_regular_file(
                        modDir() / (std::string("intro-remake-v2-") + (l == "pt-br" ? "ptbr" : "en") + f), ec))
                    will = 1;
        if (!will && modOn() && (l == "pt-br" || l == "en") &&
            std::filesystem::is_regular_file(
                modDir() / (l == "pt-br" ? "intro-v22-4k-v160-ptbr.mp4" : "intro-v22-4k-v160-en.mp4"), ec))
            will = 1;
    }
    return will == 1;
}

void bootRemakeKonamiSeen();  // (below)
void bootLogoNoteTexture(const u8* data, u32 bytes) {
    if (!data || bytes != 512u * 448u / 2u) return;
    static const bool off = rt::envGet("MGSTT_BOOT_LOGO_COVER") && atoi(rt::envGet("MGSTT_BOOT_LOGO_COVER")) == 0;
    static const bool loopOff = rt::envGet("MGSTT_BOOT_LOGO_LOOP") && atoi(rt::envGet("MGSTT_BOOT_LOGO_LOOP")) == 0;
    const bool loop = psxTitleSeen();
    if (loop && (loopOff || off)) return;
    if (!loop && s_logoState.load() == 2) return;
    const u64 h = XXH64(data, bytes, 0);
    const bool konami = h == 0x1eab46b48d499081ull || h == 0xe22ab6efe67bf506ull || h == 0xef5cd2cdb9ef7fc5ull;
    if (loop) {
        if (!konami || !remakeWillPlay()) return;
        const u64 now = SDL_GetTicks();
        if (now - s_loopKonami.load() > 2000)
            logf("gfx", "boot logos: the red KONAMI again after the title (attract loop): covered");
        s_loopKonami = now;
        return;
    }
    if (konami) bootRemakeKonamiSeen();
    if (off || !remakeWillPlay()) return;
    const bool next = h == 0x2992aa37f6b2ab74ull || h == 0xcdbc9c71257c6daaull || h == 0xec2fa06e694365a5ull;
    if (konami && s_logoState.load() == 0) {
        s_logoT0 = SDL_GetTicks();
        s_logoState = 1;
        logf("gfx", "boot logos: the red KONAMI and the KCEJ presents screen covered (the PSX boot shows them)");
    } else if (next && s_logoState.load() == 1) {
        s_logoState = 2;
        logf("gfx", "boot logos: the next logo (%016llx) after %llu ms: shown", (unsigned long long)h,
             (unsigned long long)(SDL_GetTicks() - s_logoT0.load()));
    }
}

// --- the PSX boot without the game's boot movie (USA, Japan, Korea) ------------------------------------
// a requirement and, on USA, it played in the middle of the pre-CG.
// The game's boot intro movie (the trigger the remake followed, in step with its pictures and with its sound) is in the
// PAL init stage only. When the red KONAMI logo shows and no boot movie starts within 2.5 s, the remake plays by itself:
// timed by the clock, the whole screen, the game's sound muted and the movie's own sound (intro-4k/intro-boot.wav, the
// PAL boot movie's) played; the title waits under it (hle_game.cpp TitleUpdate holds its ticks while bootRemakePlaying).
// After that window no 512x320 movie is the boot intro. MGSTT_BOOT_REMAKE_SELF=0: not.
namespace {
std::atomic<u64> s_konamiMs{0};  // (the red KONAMI first bound, whatever the cover)
std::atomic<u64> s_selfEnd{0};  // (the self-timed remake's end)
std::atomic<bool> s_bootClosed{false};
std::atomic<bool> s_bootSkipRequested{false};
SDL_AudioStream* s_bootAudio = nullptr;
std::atomic<bool> s_bootAudioDue{false};
}  // namespace

bool bootWindowClosed() {
    static const bool self = !rt::envGet("MGSTT_BOOT_REMAKE_SELF") || atoi(rt::envGet("MGSTT_BOOT_REMAKE_SELF")) != 0;
    return self && s_bootClosed.load();
}

bool bootRemakePlaying() {
    const u64 end = s_selfEnd.load();
    return end && SDL_GetTicks() < end;
}
bool bootRemakeSkipRequest() {
    if (envFlag("MGSTT_BOOT_MANUAL_SKIP_OFF") || !bootRemakePlaying() || discChangeVideoActive()) return false;
    s_bootSkipRequested = true;
    // Let the owner of the timer/audio complete its own teardown on the next picture.
    logf("gfx", "intro: manual START requested during self-timed boot");
    return true;
}

void bootRemakeKonamiSeen() {
    u64 zero = 0;
    s_konamiMs.compare_exchange_strong(zero, SDL_GetTicks());
}

namespace {
// a sound file's whole path (Android: SDL looks for a relative one in the app's own storage, not the working folder)
std::string wholePath(const std::filesystem::path& file) {
    std::error_code ec;
    const auto whole = std::filesystem::absolute(file, ec);
    return (ec ? file : whole).string();
}

// the self-timed remake starts: its sound (intro-4k/intro-boot.wav, the PAL boot movie's) queued, on screen from now
u32 bootSelfStart(u64 now) {
    u32 ms = 15000;  // (the remake: 900 pictures at 60 a second)
    SDL_AudioSpec spec{};
    Uint8* pcm = nullptr;
    Uint32 bytes = 0;
    const std::filesystem::path wav = modDir() / "intro-boot.wav";
    if (SDL_LoadWAV(wholePath(wav).c_str(), &spec, &pcm, &bytes) && spec.freq > 0) {
        const settings::Settings& st = settings::get();
        if (!rt::envGet("MGSTT_NO_AUDIO") && st.volume > 0 && SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            if (s_bootAudio) SDL_DestroyAudioStream(s_bootAudio);
            s_bootAudio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
            if (s_bootAudio) {
                SDL_SetAudioStreamGain(s_bootAudio, float(st.volume) / 100.f);
                SDL_PutAudioStreamData(s_bootAudio, pcm, int(bytes));
                SDL_FlushAudioStream(s_bootAudio);
                s_bootAudioDue = true;  // (with the first picture: intro4kDraw)
            }
        }
        SDL_free(pcm);
        logf("gfx", "intro: the PSX boot's sound %s",
             s_bootAudio ? "playing with it" : "loaded (no audio output in this run)");
    } else {
        logf("gfx", "intro: no %s: the PSX boot without its sound", wav.filename().string().c_str());
    }
    s_bootClosed = true;
    ++s_gen;
    s_startMs = now;
    s_seenMs = now;
    s_selfEnd = now + ms + 300;
    return ms;
}
}  // namespace

// USA, Japan and Korea (and Europe's disc in Brazilian Portuguese without its translation) have no
// boot movie: the PSX boot plays before the game starts, right after the loading scene, so the game's own logos
// (Silicon Knights, Kojima Productions, Dolby) follow it as on the European disc - the red KONAMI and the KCEJ screen it
// already showed stay covered (bootLogoCover). MGSTT_BOOT_REMAKE_SELF=0: none.
void intro4kPreBoot([[maybe_unused]] void (*frame)()) {
    static bool done = false;
    if (done) return;
    done = true;
    if (rt::envGet("MGSTT_BOOT_REMAKE_SELF") && atoi(rt::envGet("MGSTT_BOOT_REMAKE_SELF")) == 0) return;
    if (!remakeWillPlay() || settings::get().skipLogos || bootToTitle()) return;
#if defined(MGSTT_REGION_PAL)
    return;  // (the European disc: the game's boot movie leads; bootRemakeTick covers a disc without it)
#else
    if (settings::languageNow() ==
        "pt-br")  // (the Brazilian translation's stage, made from the European one: the movie)
        for (const auto& m : filemods::list())
            if (m.name == "lang-pt-br" && m.on && m.files) return;
    const u32 ms = bootSelfStart(SDL_GetTicks());
    logf("gfx", "intro: no boot movie on this disc: the PSX boot before the game starts (%u ms)", ms);
    u64 next = SDL_GetTicksNS();
    while (s_selfEnd.load() && SDL_GetTicks() < s_selfEnd.load() &&
           !s_bootSkipRequested.load()) {  // (60 pictures a second, as the remake)
        frame();
        next += 16666667ull;
        const u64 t = SDL_GetTicksNS();
        if (next > t) SDL_DelayNS(next - t);
        else next = t;
    }
    if (s_bootSkipRequested.exchange(false)) s_selfEnd = SDL_GetTicks();
    frame();  // (its end: the sound stopped, the picture let go)
    s_selfEnd = 0;
    logf("gfx", "intro: the PSX boot is over: the game starts");
#endif
}

// (game thread, every tick) the self-timed start
void bootRemakeTick() {
    static const bool self = !rt::envGet("MGSTT_BOOT_REMAKE_SELF") || atoi(rt::envGet("MGSTT_BOOT_REMAKE_SELF")) != 0;
    if (s_bootClosed.load()) {
        if (s_bootSkipRequested.exchange(false) && s_selfEnd.load()) s_selfEnd = SDL_GetTicks();
        if (const u64 end = s_selfEnd.load(); end && SDL_GetTicks() >= end) {
            s_selfEnd = 0;
            setAudioSpeed(1.0, false);
            logf("gfx", "intro: the PSX boot (by itself) is over: the game's sound back");
        }
        return;
    }
    const u64 k = s_konamiMs.load(), now = SDL_GetTicks();
    if (!k) return;
    if (s_gen.load() > 0 || psxTitleSeen()) {  // (the game's movie came: the remake follows it, as on PAL)
        s_bootClosed = true;
        return;
    }
    if (now - k < 2500) return;
    s_bootClosed = true;
    if (!self || !remakeWillPlay() || settings::get().skipLogos) {
        logf("gfx", "intro: no boot movie on this disc%s",
             self ? " and no PSX boot to play" : " (MGSTT_BOOT_REMAKE_SELF=0)");
        return;
    }
    const u32 ms = bootSelfStart(now);
    setAudioSpeed(1.0, true);
    logf("gfx",
         "intro: no boot movie on this disc (%llu ms after the KONAMI logo): the PSX boot plays by itself (%u ms)",
         (unsigned long long)(now - k), ms);
}

// --- the disc change's animation --------------------------------------------------------------------
// the disc change flashed the game's "insert disc" screen; in its place the PlayStation disc change animation
// (the METAL GEAR SOLID logo, the CD turning), redrawn in HD with THE TWIN SNAKES under the logo, with its sound. From the
// moment the game asks for the other disc it covers the screen, whole, to its end; nothing skips it (the pads are idle
// for the game meanwhile, hw.cpp opens the lid only near its end, so disc 2 loads under it), the game's sound muted.
// mods/disc-change: disc-change-1080p60.mp4 (1920x1080, 60 a second) and disc-change.wav. MGSTT_DISC_VIDEO=0: the game's
// own screen.
namespace {
std::atomic<u64> s_discStart{0}, s_discEnd{0};
std::atomic<u64> s_discOver{0};  // (when the last animation ended: the disc change screen's cover)
SDL_AudioStream* s_discAudio = nullptr;
std::atomic<bool> s_discAudioDue{false};
}  // namespace

bool discChangeVideoActive() {
    const u64 end = s_discEnd.load();
    return end && SDL_GetTicks() < end;
}

// With the HD textures on, the animation is
// disc-change-hd-<media>-1080p60.mp4 (the METAL GEAR outline redrawn clean, the real
// discs of that edition); without them the base animation as it was. The choice: disc-media.ini next to settings.ini
// (media=auto|usa|eur|jp|jp_prata), menu GAME > CINEMATICS; MGSTT_DISC_MEDIA overrides it. Automatic: this build's region
// (jp_prata = the silver discs of the Japanese Premium Package, DOL-S-PLQGS, 11 March 2004, with the silver
// GameCube and the FOXHOUND emblem; "PREMIUM PACKAGE" in the menu, never chosen by automatic; media=premium is the same)
// (the Korean build plays the Japanese disc).
namespace {
const char* const kDiscMedia[] = {"auto", "usa", "eur", "jp", "jp_prata"};
int s_discMedia = -1;
std::string discMediaFile() {
    const std::string d = mods::userDir();
    return d.empty() ? std::string() : d + "disc-media.ini";
}
int discMediaIndex(const char* v) {
    for (int i = 0; i < 5; i++)
        if (v && !strcmp(v, kDiscMedia[i])) return i;
    if (v && !strcmp(v, "premium")) return 4;  // (the silver discs are the Premium Package's)
    return 0;
}
}  // namespace

int discMedia() {
    if (s_discMedia < 0) {
        s_discMedia = 0;
        if (const char* e = rt::envGet("MGSTT_DISC_MEDIA"); e && *e) {
            s_discMedia = discMediaIndex(e);
        } else if (const std::string f = discMediaFile(); !f.empty()) {
            if (FILE* fp = fopen(f.c_str(), "rb")) {
                char line[128];
                while (fgets(line, sizeof line, fp)) {
                    line[strcspn(line, "\r\n")] = 0;
                    if (!strncmp(line, "media=", 6)) s_discMedia = discMediaIndex(line + 6);
                }
                fclose(fp);
            }
        }
    }
    return s_discMedia;
}

void setDiscMedia(int m) {
    s_discMedia = std::clamp(m, 0, 4);
    if (const std::string f = discMediaFile(); !f.empty())
        if (FILE* fp = fopen(f.c_str(), "wb")) {
            fprintf(fp, "media=%s\n", kDiscMedia[s_discMedia]);
            fclose(fp);
        }
    logf("gfx", "disc change: media %s", kDiscMedia[s_discMedia]);
}

const char* discMediaResolved() {
    if (const int m = discMedia(); m > 0) return kDiscMedia[m];
#if defined(MGSTT_REGION_PAL)
    return "eur";
#elif defined(MGSTT_REGION_JAPAN)
    return "jp";
#else
    return "usa";
#endif
}

u32 discChangeVideoStart() {
    if (sceneLibHidden()) return 0;  // (the DEMO THEATER's cards go to a part on the other disc unseen)
    if (rt::envGet("MGSTT_DISC_VIDEO") && atoi(rt::envGet("MGSTT_DISC_VIDEO")) == 0) return 0;
    const std::filesystem::path dir = modDir().parent_path() / "disc-change";
    bool on = false;
    for (const auto& m : filemods::list())
        if (m.name == "disc-change") on = m.on;
    std::error_code ec;
    std::filesystem::path mp4 = dir / "disc-change-1080p60.mp4";
    const std::filesystem::path wav = dir / "disc-change.wav";
    if (!on || !std::filesystem::is_regular_file(mp4, ec)) {
        logf("gfx", "disc change: no animation (mods/disc-change %s): the game's own screen",
             on ? "has no MP4" : "off or missing");
        return 0;
    }
    // the HD animation with the chosen media's discs, when the HD textures are on
    if (settings::get().customTextures) {
        const std::filesystem::path hd = dir / (std::string("disc-change-hd-") + discMediaResolved() + "-1080p60.mp4");
        if (std::filesystem::is_regular_file(hd, ec)) mp4 = hd;
    }
    logf("gfx", "disc change: %s (media %s%s)", mp4.filename().string().c_str(), discMediaResolved(),
         discMedia() == 0 ? ", automatic" : "");
    u32 ms = 20280;  // (the animation: 1214 pictures at 59.87 a second; the sound's length when it is there)
    SDL_AudioSpec spec{};
    Uint8* pcm = nullptr;
    Uint32 bytes = 0;
    if (SDL_LoadWAV(wholePath(wav).c_str(), &spec, &pcm, &bytes) && spec.freq > 0) {
        ms = u32(u64(bytes) * 1000 / (u64(spec.freq) * u64(spec.channels) * u64(SDL_AUDIO_BYTESIZE(spec.format))));
        const settings::Settings& st = settings::get();
        if (!rt::envGet("MGSTT_NO_AUDIO") && st.volume > 0 && SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            if (s_discAudio) SDL_DestroyAudioStream(s_discAudio);
            s_discAudio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
            if (s_discAudio) {
                SDL_SetAudioStreamGain(s_discAudio, float(st.volume) / 100.f);
                SDL_PutAudioStreamData(s_discAudio, pcm, int(bytes));
                SDL_FlushAudioStream(s_discAudio);
                s_discAudioDue = true;  // (it starts with the first picture: intro4kDraw)
            }
        }
        SDL_free(pcm);
    }
    {
        std::lock_guard lk(s_m);
        s_file = mp4;
        s_cw = 1920, s_ch = 1080, s_fps = 60;
        s_chosen = true;
        s_failed = false;
        ++s_gen;
    }
    const u64 now = SDL_GetTicks();
    s_discOver = 0;
    s_discStart = now;
    s_discEnd = now + ms + 250;
    s_startMs = now;
    s_seenMs = now;
    logf("gfx", "disc change: the animation (%u ms), the lid opens near its end", ms);
    return ms;
}

// GAME > CINEMATICS' PREVIEW: the disc change animation of the media chosen (HD textures on: its
// discs), with its sound, over the menu (menu.cpp hides its windows meanwhile) to its end or the first press. Nothing
// of the disc drive's: the game asks for no disc (hw.cpp starts the real one).
namespace {
std::atomic<bool> s_discPreview{false};
}
bool discChangePreview() {
    if (discChangeVideoActive()) return false;
    const u32 ms = discChangeVideoStart();
    s_discPreview = ms != 0;
    logf("menu", "disc change preview: %s",
         ms ? discMediaResolved() : "no animation (mods/disc-change off or missing)");
    return ms != 0;
}
bool discPreviewActive() {
    if (s_discPreview.load() && !discChangeVideoActive()) s_discPreview = false;
    return s_discPreview.load();
}
void discPreviewStop() {
    if (!s_discPreview.exchange(false)) return;
    s_discEnd = SDL_GetTicks();  // (intro4kDraw ends it at its next picture: its sound too)
    logf("menu", "disc change preview: stopped");
}

// --- the game's own disc change screen around the animation -----------------------------------------
// The game fades its "METAL GEAR SOLID / THE TWIN SNAKES" disc change screen in for ~1.3 s BEFORE it asks
// for the other disc (the animation starts at the ask), it stays ~0.6 s more until the animation's first decoded picture,
// and it fades out ~0.6 s AFTER the animation (the stage loads behind it). That screen's logo is a 402x104 C8 texture of
// its own (the HD pack's Fonts/Change_Disc, tex1_402x104_87393700c268f1cb; the title's logo is b6cac4995156cc5e):
// while it is bound, and the animation will play, the picture is black (under the animation). If no animation starts
// within 5 s (the disc asked for was already in, say) the screen is shown; 4 s after the animation at most.
// MGSTT_DISC_SCREEN_COVER=0: shown as before.
namespace {
std::atomic<u64> s_dsSeen{0}, s_dsT0{0};
std::atomic<bool> s_dsGaveUp{false};
}  // namespace

void discScreenNoteTexture(const u8* data, u32 bytes) {
    static const bool off = rt::envGet("MGSTT_DISC_SCREEN_COVER") && atoi(rt::envGet("MGSTT_DISC_SCREEN_COVER")) == 0;
    if (off || !data || !bytes || XXH64(data, bytes, 0) != 0x87393700c268f1cbull) return;
    static int video = -1;  // (the animation is there: MGSTT_DISC_VIDEO not 0, mods/disc-change on and its MP4)
    if (video < 0) {
        video = 0;
        if (!(rt::envGet("MGSTT_DISC_VIDEO") && atoi(rt::envGet("MGSTT_DISC_VIDEO")) == 0)) {
            bool on = false;
            for (const auto& m : filemods::list())
                if (m.name == "disc-change") on = m.on;
            std::error_code ec;
            video = on && std::filesystem::is_regular_file(
                              modDir().parent_path() / "disc-change" / "disc-change-1080p60.mp4", ec);
        }
    }
    if (!video) return;
    const u64 now = SDL_GetTicks();
    if (!s_dsSeen.load() || now - s_dsSeen.load() > 1000) {  // (a new showing of the screen)
        s_dsT0 = now;
        s_dsGaveUp = false;
        s_discOver = 0;
        logf("gfx", "disc change: the game's disc change screen covered (our animation over it)");
    }
    s_dsSeen = now;
}

namespace {
bool discScreenCover(u64 now) {
    const u64 seen = s_dsSeen.load();
    if (!seen || s_dsGaveUp.load()) return false;
    const u64 over = s_discOver.load();
    const bool playing = s_discEnd.load() != 0;
    if (now - seen > 250 && !playing) {  // (the screen is gone)
        s_dsSeen = 0;
        logf("gfx", "disc change: the game's disc change screen is gone (%llu ms after the animation)",
             (unsigned long long)(over ? now - over : 0));
        return false;
    }
    const u64 t0 = s_dsT0.load();
    if ((!playing && !over && now - t0 > 5000) || (!playing && over && now - over > 4000)) {
        s_dsGaveUp = true;
        logf("gfx", "disc change: the game's disc change screen shown (%s)",
             over ? "4 s after the animation" : "no animation in 5 s");
        return false;
    }
    return true;
}
}  // namespace

void bootRemakeKonamiSeen();  // (below)
bool bootLogoCover() {
    if (const u64 t = s_loopKonami.load(); t && SDL_GetTicks() - t < 400) return true;
    if (s_logoState.load() != 1) return false;
    {
        std::lock_guard lk(s_m);
        if (s_failed) return false;  // (no remake in this language: the game's own logos)
    }
    if (SDL_GetTicks() - s_logoT0.load() > 30000) {
        s_logoState = 2;
        logf("gfx", "boot logos: 30 s covered, no next logo seen: shown");
        return false;
    }
    return true;
}

// --- menu.cpp menuDraw (each frame) --------------------------------------------------------------------------------------
void intro4kDraw() {
    const u64 now = SDL_GetTicks();
    if (discScreenCover(now))  // (the game's disc change screen: black, under our animation)
        ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), ImGui::GetIO().DisplaySize, IM_COL32(0, 0, 0, 255));
    if (const u64 end = s_discEnd.load(); end) {  // (the disc change's animation: on screen to its end)
        if (now >= end) {
            s_discEnd = 0;
            s_discOver = now;
            s_startMs = 0;
            if (s_discAudio) SDL_DestroyAudioStream(s_discAudio), s_discAudio = nullptr;
            logf("gfx", "disc change: the animation is over");
            return;
        }
        s_seenMs = now;
        if (s_discAudioDue.exchange(false) && s_discAudio) SDL_ResumeAudioStreamDevice(s_discAudio);
    }
    if (!s_selfEnd.load() && s_bootAudio) {
        SDL_DestroyAudioStream(s_bootAudio);
        s_bootAudio = nullptr;
        s_bootAudioDue = false;
        s_startMs = 0;
    }
    if (const u64 end = s_selfEnd.load(); end) {  // (the PSX boot by itself: on screen to its end)
        if (now >= end) {
            s_startMs = 0;
            if (s_bootAudio) SDL_DestroyAudioStream(s_bootAudio), s_bootAudio = nullptr;
            return;
        }
        s_seenMs = now;
    }
    const u64 start = s_startMs.load();
    if (!start || now - s_seenMs.load() > 150) {  // (the movie is not on screen)
        if (bootLogoCover())
            ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), ImGui::GetIO().DisplaySize,
                                                          IM_COL32(0, 0, 0, 255));
        return;
    }
    int frame;
    {
        std::lock_guard lk(s_m);
        if (s_failed) return;
        if (const u32 gen = s_gen.load(); gen != s_drawGen) {  // (a new showing: from its first picture)
            s_drawGen = gen;
            s_shown.frame = -1;
        }
        if (!s_chosen) {  // the movie: the remake in the language and the HD setting, or the 4K one (once a run)
            s_chosen = true;
            const std::string l = settings::languageNow();
            const bool pt = l == "pt-br";
            if (!pt && l != "en") {
                logf("gfx", "intro: no remake in this language (%s): the game's own", l.c_str());
                s_failed = true;
                return;
            }
            const bool hd = settings::get().customTextures;
            std::error_code ec;
            std::filesystem::path file = modDir() / (std::string("intro-remake-v2-") + (pt ? "ptbr" : "en") +
                                                     (hd ? "-1080p-60fps.mp4" : "-sd480-60fps.mp4"));
            if (std::filesystem::is_regular_file(file, ec)) {
                s_cw = 1920, s_ch = 1080, s_fps = 60;
            } else {
                file = modDir() / (pt ? "intro-v22-4k-v160-ptbr.mp4" : "intro-v22-4k-v160-en.mp4");
                s_cw = 3840, s_ch = 2160, s_fps = 30;
            }
            logf("gfx", "intro: %s (%dx%d, %d a second; HD textures %s)", file.filename().string().c_str(), s_cw, s_ch,
                 s_fps, hd ? "on" : "off");
            s_file = file;
        }
        if (!s_running) {
            s_running = true;
            std::thread(decoder, s_file).detach();
        }
        frame = int((now - start) * u64(s_fps) / 1000);
        s_want = frame;
        s_lastAsk = now;
        s_cv.notify_one();
        int use = -1;  // the newest picture up to this one (a late decoder: the last good one stays)
        for (int i = 0; i < kSlots; ++i) {
            const int f = s_slot[i].frame;
            if (f >= 0 && f <= frame && f > s_shown.frame && (use < 0 || f > s_slot[use].frame)) use = i;
        }
        if (use >= 0 && s_slot[use].frame != s_shown.frame) {
            if (!s_shown.tex) {
                std::vector<u8> black(size_t(s_cw) * s_ch * 4, 0);
                s_shown.tex = aurora_imgui_add_texture(s_cw, s_ch, black.data());
            }
            aurora_imgui_update_texture(s_shown.tex, s_cw, s_ch, s_slot[use].rgba.data());
            s_shown.frame = s_slot[use].frame;
        }
    }
    ImGuiIO& io = ImGui::GetIO();
    if (s_shown.frame < 0) {  // (its first picture not decoded yet: black, not the game's own)
        s_native++;
        ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, 255));
        return;
    }
    s_drawn++;
    if (s_bootAudioDue.exchange(false) && s_bootAudio) SDL_ResumeAudioStreamDevice(s_bootAudio);
    const float k = std::min(io.DisplaySize.x / float(s_cw), io.DisplaySize.y / float(s_ch));
    const ImVec2 o((io.DisplaySize.x - s_cw * k) * 0.5f, (io.DisplaySize.y - s_ch * k) * 0.5f);
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    dl->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, 255));
    dl->AddImage(s_shown.tex, o, ImVec2(o.x + s_cw * k, o.y + s_ch * k));
}

}  // namespace rt::gfx
