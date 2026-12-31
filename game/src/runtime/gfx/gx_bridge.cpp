// Renders the game's GX command stream with Aurora.
//
// Aurora decodes raw BP/CP/XF registers and draws itself, but it takes memory references
// (vertex arrays, textures, palettes, EFB copy destinations) as host pointers through its own
// GX_AURORA sub-commands, as a source port's GX calls would send them. The game's stream has
// the hardware form instead: physical addresses in CP 0xA0-0xAF, BP TX_SETIMAGE3, the TLUT
// load registers and the copy registers. This bridge forwards the stream and translates those:
//   * vertex arrays: sized from the indices the draws actually use (Aurora uploads whole arrays)
//   * textures: one LOAD_TEXOBJ per changed texture map before a draw, from the raw registers
//     (Aurora caches textures by content hash, so memory the game rewrites shows up)
//   * palettes: TMEM TLUT loads are remembered and bound to Aurora TLUT slots at draw time
//   * EFB copies: source rect, destination size/format/address; display copies end the frame
// Display lists are inlined by the CP model (hw/gx_fifo.cpp), so CALL_DL never arrives here.

#include "gx_bridge_internal.h"
#include "../weapon_wheel.h"
#include "lang.h"

namespace rt::gfx {

namespace gx_impl {

bool s_enabled = false;
std::atomic<u32> s_shownXfb{0};  // where the last whole picture went (gx_commands.cpp)
bool s_inFrame = false;
u64 s_lastFrameTb = 0;
u64 s_frames = 0;
// (9 fps at the heliport under a live call) with the
// codec up, every CMPR texture of 16..103 x 16..119 was taken for a face's overlay - the world's too, 4x enlarged and
// registered again and again (only a few kept): the game thread at 89%. An overlay is the codec's when it is drawn in 2D
// (the codec's screen; the world is in perspective) and sits by the face's own picture in memory (face.dat's buffer).
// MGSTT_CODEC_OVERLAY_ANY=1: any such texture (as before)
u32 s_codecFaceTexAt = 0;  // the face picture's (104x178) address, last bound
u64 s_vblanks = 0;  // retraces seen (MGSTT_GX_SKIP windows)
u32 s_frameDraws = 0;  // draws so far in this presented frame (MGSTT_GX_SKIP i<from>-<to>)
bool s_hasDisplayCopy = false;  // a display copy still in the current frame packet
bool s_topCopied = false;  // this frame already has a display copy at the XFB's first line
// (diagnosis MGSTT_SKY_FRAMES=1) the night sky's draws and the display copies of one Aurora frame
std::string s_skyFrameNote;
bool s_skyFrameOdd = false;
int s_skyFrameMains = 0;
// True until a draw or clear changes the EFB after a complete display copy.
bool s_efbFresh = false;
u64 s_recopies = 0;  // such copies left out
// Pictures copied into an XFB the VI never showed (see the display copy below): where and at
// which flip count the last complete picture went, how many in a row were held back
u32 s_lastPictureDest = 0, s_lastPictureFlips = 0, s_hiddenRun = 0;
u64 s_hiddenRuns = 0;
// (the grey between rooms) the EFB's clear colour left by the last display copy (0xRRGGBB, the
// colour the next game frame starts from), the draws of the Aurora frame at that copy, one hold per hidden run
u32 s_lastCopyClear = 0, s_drawsAtLastCopy = 0;
bool s_greyHeld = false, s_hiddenRunInPlay = false;  // (a hidden run that began in play: a stage left)
u32 s_frameWorldDraws = 0;  // draws with a perspective projection in this frame (the 3D scene)
u32 s_xfbLines = 0;  // lines in the XFB the VI shows (xfbLines; letterbox fill depends on it)

// --- raw state shadowed from the stream ---
u32 s_bpMask = 0xFFFFFF;
u32 s_bp[256] = {};
u32 s_captionColourRA = 0, s_captionColourBG = 0;
u32 s_vcdLo = 0, s_vcdHi = 0, s_vatA[8] = {}, s_vatB[8] = {}, s_vatC[8] = {};
u32 s_cpMtxA = 0;  // CP 0x30: position matrix index (draws without per-vertex indices)
float s_xfMtx[256] = {};  // XF 0x000-0x0FF: position/texture matrices (where sprites are, drawExtent)
// Everything the stream set, for a save state: after a load it is replayed (bridgeAfterLoad)
std::bitset<256> s_bpValid;  // BP registers written so far
u32 s_cp[256] = {};  // CP registers as written
std::bitset<256> s_cpValid;
u32 s_xfMem[kXfShadow] = {};
u16 s_xfBlock[kXfShadow] = {};  // XF loads by start address: their length (Aurora takes blocks)

Array s_arrays[16];

TexMap s_tex[8];

std::unordered_map<u32, TlutLoad> s_tlutLoads;  // TMEM offset -> last load
TlutSlot s_tlutSlots[16];
u32 s_tlutNext = 0;
std::unordered_map<u64, u32> s_tlutIds;  // content key -> Aurora TLUT object id
u32 s_nextTlutId = 1;

void aur(u16 sub) {
    fifo::write_u8(GX_AURORA);
    fifo::write_u16(sub);
}

}  // namespace gx_impl

// the row's alpha when the game drew it in the host frame being built now (the one the menu overlay goes on);
// -1 when it did not
void titleExtrasOffsetThisFrame(float& x, float& y) {
    x = s_extrasOffsetX.load();
    y = s_extrasOffsetY.load();
}
int titleExtrasAlphaThisFrame() { return s_extrasFrame.load() == s_frames + 1 ? int(s_extrasFrameAlpha.load()) : -1; }

// The VI's horizontal scaler (hw.cpp viApplyHScale): the game renders a narrower picture (512
// wide) and the VI stretches it to the display's width; Aurora presents the composed XFB that much
// wider (patch 0035). Without it the picture was ~85% of the window's width, bars at the sides.
float s_xfbScaleX = 1.f;
void setXfbScaleX(float scale) {
    if (scale == s_xfbScaleX) return;
    s_xfbScaleX = scale;
    logf("gfx", "VI horizontal scale %.3f", scale);
    if (s_enabled) AuroraSetXfbScaleX(scale);
}

void setMenuTiling(bool on) {
    if (on == s_menuTiling) return;
    s_menuTiling = on;
    s_tileTex.clear();
    s_tileRun.clear();
    s_tileRunOk = false;
    s_seamPending = false;
    s_wingOffsetKnown = false;
}

namespace gx_impl {
// --- the 4x MSAA start check ---
// On an AMD Radeon Vega 8 (integrated, Adrenalin 26.5.2, D3D12) 4x MSAA hung the GPU at the game's
// first frame at every start: DXGI_ERROR_DEVICE_HUNG after 10 s, or a gray screen that needed a
// reset. A start with 4x MSAA leaves a marker in the user folder until the game has shown its first
// 180 frames (or the program ends cleanly). A lost device before then, or the marker found at the
// next start (the PC froze), turns anti-aliasing off in settings.ini, says so in the log and on
// screen. A device lost later in play (another program resetting the GPU) leaves the setting alone.
// Automated runs only with MGSTT_MSAA_CHECK_DIR=<folder>; MGSTT_MSAA_CHECK_TEST=lost / hang ends the run
// at the game's first frame as a lost device / a frozen PC would.
std::string s_msaaMarker;  // while the check runs
std::string s_msaaNote;  // the message for the game's first frames

std::string msaaMarkerPath() {
    if (const char* d = rt::envGet("MGSTT_MSAA_CHECK_DIR")) return std::string(d) + "/msaa_check.txt";
    if (envFlag("MGSTT_BACKGROUND") || envFlag("MGSTT_HEADLESS") || rt::envGet("MGSTT_INPUT")) return "";
    const std::string dir = mods::userDir();
    return dir.empty() ? "" : dir + "msaa_check.txt";
}

void msaaOff(const char* why) {
    settings::get().msaa = 1;
    settings::save();
    logf("gfx", "anti-aliasing turned off for the next starts: %s (DISPLAY > Anti-aliasing turns it on again)", why);
}

void msaaCheckBegin() {
    const std::string path = msaaMarkerPath();
    if (path.empty()) return;
    std::error_code ec;
    if (std::filesystem::exists(path, ec)) {
        std::filesystem::remove(path, ec);
        if (settings::get().msaa >= 4) {
            msaaOff(
                "the last start with 4x MSAA ended before the game's first pictures (the graphics driver may have "
                "hung, or the PC froze)");
            s_msaaNote = "4x MSAA was turned off: the last start with it stopped at the first pictures";
        }
        return;
    }
    if (settings::get().msaa < 4) return;
    if (FILE* f = fopen(path.c_str(), "w")) {
        fprintf(f,
                "MGSTT: a start with 4x MSAA has not shown the game's first pictures yet. If this file\n"
                "is still here at the next start, that start turns anti-aliasing off.\n");
        fclose(f);
        s_msaaMarker = path;
    }
}

void msaaCheckEnd() {
    if (s_msaaMarker.empty()) return;
    std::error_code ec;
    std::filesystem::remove(s_msaaMarker, ec);
    s_msaaMarker.clear();
}

void logCallback(AuroraLogLevel level, const char* module, const char* message, unsigned int len);

void msaaCheckFrame(u64 frames) {
    if (frames == 1 && !s_msaaNote.empty()) toast(s_msaaNote, 8.0);
    if (frames == 1 && aurora_is_software_adapter())
        toast(lang::t("NO GRAPHICS CARD FOUND: IT WILL BE VERY SLOW"), 10.0);
    if (s_msaaMarker.empty()) return;
    if (frames == 1) {
        static const char* test = rt::envGet("MGSTT_MSAA_CHECK_TEST");
        if (test && !strcmp(test, "hang")) {
            logf("gfx", "MGSTT_MSAA_CHECK_TEST: ending as a frozen PC would (the marker stays)");
            quit(3);
        }
        if (test && !strcmp(test, "lost")) {
            const char* m = "Device lost: MGSTT_MSAA_CHECK_TEST (as DXGI_ERROR_DEVICE_HUNG)";
            logCallback(LOG_FATAL, "aurora::gpu", m, unsigned(strlen(m)));
        }
    }
    if (frames >= 180) {
        msaaCheckEnd();
        logf("gfx", "4x MSAA: the game's first pictures shown");
    }
}

void logCallback(AuroraLogLevel level, const char* module, const char* message, unsigned int len) {
    static const char* names[] = {"debug", "info", "warn", "error", "fatal"};
    static const bool debug = envFlag("MGSTT_AURORA_DEBUG");
    if (level == LOG_DEBUG && !debug) return;
    logf("aurora", "%s %s: %.*s", names[level], module, int(len), message);
    if (level == LOG_FATAL) {
        const std::string m(message, len);
        if (!s_msaaMarker.empty() && m.find("Device lost") != std::string::npos) {
            msaaCheckEnd();
            msaaOff("the graphics device was lost with 4x MSAA before the game's first pictures");
        }
        fatal("Aurora: %.*s", int(len), message);
    }
}

}  // namespace gx_impl

void msaaCheckCleanExit() { msaaCheckEnd(); }

namespace {
// smaller screens (the Steam Deck's 1280x800 desktop): a 4:3 window that fits its usable area
void windowSize(AuroraConfig& cfg) {
    if (SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        SDL_Rect usable{};
        if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable) && usable.h > 0 && usable.h < 1000) {
            const int h = std::max(480, usable.h - 60), w = h * 4 / 3;
            cfg.windowWidth = u32(std::min(w, std::max(640, usable.w)));
            cfg.windowHeight = u32(h);
        }
    }
    if (const char* ws = rt::envGet("MGSTT_WINDOW")) {  // MGSTT_WINDOW=<w>x<h> (screenshots)
        unsigned w = 0, h = 0;
        if (sscanf(ws, "%ux%u", &w, &h) == 2 && w >= 320 && h >= 240) {
            cfg.windowWidth = w;
            cfg.windowHeight = h;
        }
    }
}
}  // namespace

bool init(int argc, char** argv, std::string& disc, const std::string& discNote) {
    AuroraConfig cfg{};
    cfg.appName = "MGSTT 2.1";
    // Pipeline cache and other Aurora files: %APPDATA%\MGSTT for the player. Automated runs
    // (MGSTT_BACKGROUND, MGSTT_HEADLESS or MGSTT_INPUT) keep their own in build/test_cache, so debugging
    // overrides never leave pipelines in the player's cache (Aurora warms the whole cache at
    // startup: one bad entry crashed every start). MGSTT_CACHE_DIR picks any directory.
    // A data folder given (--data, the launcher's {data}): the caches in its cache folder, which
    // the launcher's backups and cloud saves leave out; input.json and imgui.ini in the folder.
    static std::string cacheDir, userPath;
    if (const char* dir = rt::envGet("MGSTT_CACHE_DIR")) cacheDir = dir;
    else if (envFlag("MGSTT_BACKGROUND") || envFlag("MGSTT_HEADLESS") || rt::envGet("MGSTT_INPUT"))
        cacheDir = "build/test_cache/";
    else if (mods::dataDirGiven()) cacheDir = mods::userDir() + "cache/", userPath = mods::userDir();
    else if (mods::portable()) cacheDir = mods::userDir();  // (else Aurora's own: %APPDATA%\MGSTT, the same)
    if (!cacheDir.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(std::u8string(cacheDir.begin(), cacheDir.end())), ec);
        cfg.cachePath = cacheDir.c_str();
        cfg.userPath =
            userPath.empty() ? cacheDir.c_str() : userPath.c_str();  // controller/keyboard bindings (input.json) too
    }
    // MGSTT_DUMP_TEXTURES=1: every texture without a replacement is written to <cache>/texture_dumps
    // (Dolphin's names): how the menus' label textures are found for their PT-BR art
    cfg.allowTextureDumps = envFlag("MGSTT_DUMP_TEXTURES");
    // the graphics API chosen in the menu (DISPLAY > Graphics API): automatic, Direct3D 12, Vulkan
#if defined(_WIN32)
    cfg.desiredBackend = settings::get().backend == 1   ? BACKEND_D3D12
                         : settings::get().backend == 2 ? BACKEND_VULKAN
                                                        : BACKEND_AUTO;
#else
    cfg.desiredBackend = BACKEND_VULKAN;  // (settings carried over from Windows may name Direct3D 12)
#endif
    cfg.allowCpuAdapter = envFlag("MGSTT_SOFTWARE_GPU");  // (tests on a computer without a graphics card: very slow)
    msaaCheckBegin();  // (a start with 4x MSAA that froze last time: off now)
    cfg.msaa = settings::get().msaa >= 4 ? 4 : 1;  // (WebGPU: 1 or 4 samples)
    // The game paces itself on the emulated retrace; V-Sync (the setting) only makes presents wait
    // for the display's refresh as well (try it when a driver forces its own)
    cfg.vsync = settings::get().vsync;
    s_testClear = envFlag("MGSTT_GFX_TEST");
    if (const char* d = rt::envGet("MGSTT_GX_DUMP")) {
        char* end = nullptr;
        if (*d == 't') {
            end = const_cast<char*>(d);
            while (*end == 't') {
                s_dumpTimes.push_back(u64(strtod(end + 1, &end) * double(kTbClock)));
                if (*end == ';' || *end == '+') end++;
            }
            s_dumpAtTb = s_dumpTimes.front();
            s_dumpTimes.erase(s_dumpTimes.begin());
        } else {
            s_dumpFrame = strtoull(d, &end, 10);
        }
        if (end && *end == ',') s_dumpCount = strtoull(end + 1, nullptr, 10);
    }
    s_xfb = !envFlag("MGSTT_NO_XFB");
    s_copyLog = envFlag("MGSTT_COPY_LOG");
    cfg.emulateXfb = s_xfb;
    cfg.windowWidth = 1280;
    cfg.windowHeight = 960;
    // (other platform desktops match the window to MGSTT.desktop - the other platform's - by this id)
    SDL_SetHint(SDL_HINT_APP_ID, "MGSTT");
    windowSize(cfg);
    cfg.windowPosX = -1;
    cfg.windowPosY = -1;
    cfg.logCallback = logCallback;
    cfg.imGuiInitCallback = [](const AuroraWindowSize* size) { menuImGuiInit(size); };
    // Controllers keep working when the window is not focused (SDL drops their events
    // otherwise, and a window started from another program often opens unfocused). Not for
    // automated runs: someone's controller must not steer a scripted test, and not under
    // MGSTT Launcher, whose overlay uses the controller too (its guide asks games to leave it off)
    // (MGSTT_BG_PADS=0/1 overrides).
    const char* bgPads = rt::envGet("MGSTT_BG_PADS");
    cfg.allowJoystickBackgroundEvents =
        bgPads ? *bgPads == '1'
               : !envFlag("MGSTT_BACKGROUND") && !envFlag("MGSTT_HEADLESS") && !rt::envGet("MGSTT_INPUT");
    cfg.logLevel = envFlag("MGSTT_AURORA_DEBUG") ? LOG_DEBUG : LOG_INFO;
    {
        const char* t = rt::envGet("MGSTT_GX_THREAD");
        s_gxThread = !t || *t != '0';
    }
    cfg.gxProcessingMode = s_gxThread ? GX_PROCESSING_THREAD : GX_PROCESSING_INLINE;
    cfg.mem1Size = 0;
    cfg.mem2Size = 0;
    if (envFlag("MGSTT_HEADLESS")) cfg.surface.type = AURORA_SURFACE_HEADLESS;
    cfg.startFullscreen = settings::fullscreenNow();
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--fullscreen")) cfg.startFullscreen = settings::get().fullscreen = true;
    // MGSTT_BACKGROUND: automated runs - the window opens behind everything without taking focus
    // (it still renders, and PrintWindow can capture it).
    const bool background = envFlag("MGSTT_BACKGROUND");
    if (background) {
        SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
        SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_RAISED, "0");
    }
    // Controllers are updated on the input thread (input.cpp): SDL's device scans take seconds
    // on some machines, and the event pump would run them on the game's thread.
    SDL_SetHint(SDL_HINT_AUTO_UPDATE_JOYSTICKS, "0");
#ifdef MGSTT_HAS_ICON
    // the icon built into the exe (res/MGSTT.rc) for the window and taskbar too
    SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON, "1");
    SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON_SMALL, "1");
#endif
    // The ubershader mode before Aurora loads the pipeline cache: with them off, the uber
    // pipelines are neither derived from the cached shaders nor built from their stored rows
    // (patch 0028) - Aurora's own default is on, and applyDisplaySettings below comes too late.
    AuroraSetUberShaders(uberShaderMode());
    gpuLogStart();
    const AuroraInfo info = aurora_initialize(argc, argv, &cfg);
    if (presentPaceOn()) aurora_set_pre_present_hook(presentPace);  // (the present pacer, above)
    aurora_set_present_filter(presentFilter30);  // (30 a second at the game's speed)
    if (background) {
        if (SDL_Window* w = aurora_get_window()) {
            if (void* hwnd =
                    SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr))
                sendToBack(hwnd);
        }
    }
    applyDisplaySettings();  // (also the ubershader mode)
    loadingSceneBegin();  // (the loading scene, loading/*.bin next to the program)
    loadingFrame();  // (the loading screen at once, not a white window while the packs are read)
    mods::texturesInit();  // texture packs (Dolphin's format) into Aurora's replacement registry
    buttonIconsUpdate();  // Xbox button prompts (button_icons.cpp)
    promptTextUpdate();  // the MGS2 layout's prompts (prompt_text.cpp)
    static const char* backends[] = {"auto",   "D3D11",     "D3D12",  "Metal", "Vulkan",
                                     "OpenGL", "OpenGL ES", "WebGPU", "null"};
    logf("gfx", "Aurora up: %s backend, window %ux%u", backends[info.backend], info.windowSize.width,
         info.windowSize.height);
    sysinfo::logDisplay();
    input::init(true);  // (before the launcher: the controllers drive it)
    // the launcher; also when there is no usable disc (it asks for one: setting off or not)
    launcherSetDisc(disc, discNote);
    if (disc.empty() || launcherWanted(argc, argv)) {
        if (disc.empty())
            logf("disc", "none found: the launcher asks for it%s%s", discNote.empty() ? "" : ": ", discNote.c_str());
        runLauncher();
        disc = launcherDisc();
    }
    precompileShaders();
    s_enabled = true;
    if (s_xfbScaleX != 1.f) AuroraSetXfbScaleX(s_xfbScaleX);  // set before Aurora was up
    gxSetSink(onCommand);
    gxSetSyncHook(gpSync);
    return true;
}

// MGSTT_RESIZE="<seconds>:<w>x<h>[,...]": resize the window at those times (tests of what a
// player's resizing does, e.g. with the aspect matching the window)
static void scriptedResize() {
    struct Resize {
        u64 tb;
        int w, h;
    };
    static std::vector<Resize> list = [] {
        std::vector<Resize> v;
        if (const char* e = rt::envGet("MGSTT_RESIZE")) {
            for (const char* p = e; *p;) {
                double s = 0;
                int w = 0, h = 0;
                if (sscanf(p, "%lf:%dx%d", &s, &w, &h) == 3 && w >= 160 && h >= 120)
                    v.push_back({u64(s * double(kTbClock)), w, h});
                const char* comma = strchr(p, ',');
                if (!comma) break;
                p = comma + 1;
            }
        }
        return v;
    }();
    if (list.empty()) return;
    static const u64 start = tbNow();
    if (tbNow() - start < list.front().tb) return;
    if (SDL_Window* w = aurora_get_window()) {
        SDL_SetWindowSize(w, list.front().w, list.front().h);
        logf("gfx", "MGSTT_RESIZE: window %dx%d", list.front().w, list.front().h);
    }
    list.erase(list.begin());
}

void vblank() {
    s_vblanks++;
    if (!s_enabled) return;
    scriptedResize();
    hotkeys::tick();  // (before the game's input: a hotkey's buttons are muted for it)
    input::poll();
    // Keep the window responsive (and closable) while the game is not presenting: loading
    // screens, or a frame that never ends. Polling only reads SDL events, so it is safe mid-frame.
    if (tbNow() - s_lastPollTb > kTbClock / 10) pollEvents();
}

u64 frames() { return s_frames; }

void requestPause() {
    if (!launcherShowing()) s_pauseRequested = true;
}

std::string stats() {
    const AuroraStats* st = aurora_get_stats();
    if (!st) return {};
    char b[320];
    snprintf(b, sizeof b,
             "aurora: %u draws (%u merged), pipelines %u queued %u created, %u skipped %u uber draws, %u KiB verts, "
             "%u KiB tex upload; arrays sent: %llu (%llu MiB)",
             st->drawCallCount, st->mergedDrawCallCount, st->queuedPipelines, st->createdPipelines, st->skippedDraws,
             st->uberDraws, st->lastVertSize / 1024, st->lastTextureUploadSize / 1024, (unsigned long long)s_arraySends,
             (unsigned long long)(s_arrayBytes >> 20));
    s_arraySends = s_arrayBytes = 0;
    std::string out = b;
    if (mods::loadedTextureCount()) out += "; " + mods::textureStats();
    return out;
}

struct CodecPicture {
    std::vector<u8> pixels;
    u32 width = 0, height = 0;
    aurora::texture::ReplacementRegistration registration;
};
static CodecPicture s_codecPicture;
// the codec on the HUD (codec_hud.cpp) draws this picture under its portraits: guarded, it reads
// from the UI thread; the serial says a new one came
static std::mutex s_codecPictureMutex;
static u64 s_codecPictureSerial = 0;

static void clearCodecPicture() {
    if (s_codecPicture.registration.id) {
        fifo::drain();
        aurora::texture::unregister_replacement(s_codecPicture.registration);
    }
    std::lock_guard lock(s_codecPictureMutex);
    s_codecPicture = {};
    ++s_codecPictureSerial;
}

static void captureCodecPicture(const u8* pixels, u32 pitch, u32 width, u32 height, bool bgra) {
    std::lock_guard lock(s_codecPictureMutex);
    ++s_codecPictureSerial;
    auto& pic = s_codecPicture;
    pic.width = (width + 1) / 2;
    pic.height = (height + 1) / 2;
    pic.pixels.resize(size_t(pic.width) * pic.height * 4);
    for (u32 y = 0; y < pic.height; ++y) {
        const auto* row0 = pixels + size_t(y * 2) * pitch;
        const auto* row1 = pixels + size_t(std::min(2 * y + 1, height - 1)) * pitch;
        auto* out = pic.pixels.data() + size_t(y) * pic.width * 4;
        for (u32 x = 0; x < pic.width; ++x, out += 4) {
            const u32 left = 2 * x * 4, right = std::min(2 * x + 1, width - 1) * 4;
            for (u32 c = 0; c < 3; ++c) {
                const u32 i = bgra ? 2 - c : c;
                const u8 value = (row0[left + i] + row0[right + i] + row1[left + i] + row1[right + i] + 2) / 4;
                // Match the RGB565 precision of the guest texture.
                out[c] = c == 1 ? (value & 0xfc) | (value >> 6) : (value & 0xf8) | (value >> 5);
            }
            out[3] = 255;
        }
    }
}

// The picture at the guest's address, read back from the renderer: its rows to use(pixels, pitch, width, height, bgra)
template <typename Use>
static bool readShownPicture(u32 addr, Use&& use) {
    fifo::drain();
    const auto xfb = aurora::gfx::detail::xfb_at(addr & 0x3FFFFFFF);
    if (!xfb.texture) return false;
    // The current frame may still contain the copy we need to read.
    if (s_hasDisplayCopy) endFrame();
    aurora::gfx::synchronize();
    using namespace aurora::webgpu;
    const u32 pitch = (xfb.size.width * 4 + 255) & ~255u;
    const size_t bytes = size_t(pitch) * xfb.size.height;
    const wgpu::BufferDescriptor desc{
        .label = "CPU XFB read", .usage = wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::MapRead, .size = bytes};
    auto buffer = g_device.CreateBuffer(&desc);
    auto encoder = g_device.CreateCommandEncoder();
    const wgpu::TexelCopyTextureInfo src{.texture = xfb.texture};
    const wgpu::TexelCopyBufferInfo dst{.layout = {.bytesPerRow = pitch}, .buffer = buffer};
    encoder.CopyTextureToBuffer(&src, &dst, &xfb.size);
    auto commands = encoder.Finish();
    g_queue.Submit(1, &commands);
    const auto future = buffer.MapAsync(wgpu::MapMode::Read, 0, bytes, wgpu::CallbackMode::WaitAnyOnly,
                                        [](wgpu::MapAsyncStatus, wgpu::StringView) {});
    while (g_instance.WaitAny(future, 100'000'000) == wgpu::WaitStatus::TimedOut) {}
    if (buffer.GetMapState() != wgpu::BufferMapState::Mapped) {
        logf("gfx", "could not map XFB %08X for CPU conversion", addr);
        return false;
    }
    use(static_cast<const u8*>(buffer.GetConstMappedRange()), pitch, xfb.size.width, xfb.size.height,
        xfb.format == wgpu::TextureFormat::BGRA8Unorm);
    buffer.Unmap();
    return true;
}

static void writeGuestPicture(u8* dest, u32 width, u32 height, const u8* pixels, u32 pitch, u32 fromW, u32 fromH,
                              bool bgra) {
    for (u32 y = 0; y < height; ++y) {
        const auto* row = pixels + size_t((2 * y + 1) * fromH / (2 * height)) * pitch;
        for (u32 x = 0; x < width; x += 2) {
            int rs = 0, gs = 0, bs = 0;
            for (u32 i = 0; i < 2; ++i) {
                const auto* pixel = row + 4 * ((2 * (x + i) + 1) * fromW / (2 * width));
                const int r = pixel[bgra ? 2 : 0], g = pixel[1], b = pixel[bgra ? 0 : 2];
                dest[2 * i] = 16 + ((66 * r + 129 * g + 25 * b + 128) >> 8);
                rs += r;
                gs += g;
                bs += b;
            }
            dest[1] = 128 + ((-38 * rs - 74 * gs + 112 * bs + 256) >> 9);
            dest[3] = 128 + ((112 * rs - 94 * gs - 18 * bs + 256) >> 9);
            dest += 4;
        }
    }
}

// Guest XFB memory stores native-resolution Y0 Cb Y1 Cr pairs.
void readXfbToRam(u32 addr, u32 width, u32 height) {
    clearCodecPicture();
    if (!s_enabled || !s_xfb || !width || !height || (width & 1) || width > 1024 || height > 1024) return;
    auto* dest = physPtr(addr, width * height * 2);
    if (!dest) return;
    if (readShownPicture(addr, [&](const u8* pixels, u32 pitch, u32 fromW, u32 fromH, bool bgra) {
            writeGuestPicture(dest, width, height, pixels, pitch, fromW, fromH, bgra);
            captureCodecPicture(pixels, pitch, fromW, fromH, bgra);
        }))
        logf("gfx", "read XFB %08X (%ux%u YUYV) for CPU conversion", addr, width, height);
}

// A scene the player skips is black by the time its call opens: the picture he skipped it at is kept for the live call
// to go over (one read, at that press).
static CodecPicture s_keptPicture;
void codecKeepPicture() {
    const u32 shown = s_shownXfb.load();
    if (!s_enabled || !s_xfb || !shown) return;
    CodecPicture was;
    {
        std::lock_guard lock(s_codecPictureMutex);
        std::swap(was, s_codecPicture);
    }
    const bool got = readShownPicture(shown, [](const u8* pixels, u32 pitch, u32 w, u32 h, bool bgra) {
        captureCodecPicture(pixels, pitch, w, h, bgra);
    });
    std::lock_guard lock(s_codecPictureMutex);
    size_t lit = 0;  // (pressed again as the scene goes dark: the picture before stays)
    const auto& now = s_codecPicture.pixels;
    // (a night scene is dark as it is: a little light is enough for the first one, half as much as the last for another)
    for (size_t i = 0; i + 64 <= now.size(); i += 64) lit += now[i] > 10 || now[i + 1] > 10 || now[i + 2] > 10;
    static size_t keptLit = 0;
    if (s_keptPicture.pixels.empty()) keptLit = 0;
    if (got && lit * 64 * 16 > now.size() && lit * 2 > keptLit) {
        keptLit = lit;
        s_keptPicture.pixels = std::move(s_codecPicture.pixels);
        s_keptPicture.width = s_codecPicture.width, s_keptPicture.height = s_codecPicture.height;
    }
    s_codecPicture = std::move(was);
    ++s_codecPictureSerial;
}
void codecForgetKept() { s_keptPicture = {}; }
bool codecUseKept() {
    if (s_keptPicture.pixels.empty()) return false;
    std::lock_guard lock(s_codecPictureMutex);
    s_codecPicture.pixels = std::move(s_keptPicture.pixels);
    s_codecPicture.width = s_keptPicture.width, s_codecPicture.height = s_keptPicture.height;
    s_keptPicture = {};
    ++s_codecPictureSerial;
    return true;
}

// the game's last picture before the call - the
// codec's own background - for the HUD view: copied out when its serial moved; false while there is none
bool codecGamePicture(std::vector<u8>& out, u32& width, u32& height, u64& serial) {
    std::lock_guard lock(s_codecPictureMutex);
    if (s_codecPicture.pixels.empty()) return false;
    if (serial != s_codecPictureSerial) {
        out = s_codecPicture.pixels;
        width = s_codecPicture.width;
        height = s_codecPicture.height;
        serial = s_codecPictureSerial;
    }
    return true;
}

void codecSnapshotWritten(u32 addr, u32 width, u32 height, bool black) {
    sceneLibCodecOpened();  // (the DEMO THEATER's calls: scene_library.cpp)
    if (!s_enabled) return;
    addr &= 0x3FFFFFFF;
    s_codecSnapshotAddr = addr;
    if (black) clearCodecPicture();
    auto& pic = s_codecPicture;
    if (!pic.pixels.empty() && width && height && width <= 1024 && height <= 1024) {
        const u32 bytes = textureBytes(GX_TF_RGB565, width, height, 1);
        if (const auto* guest = physPtr(addr, bytes)) {
            const aurora::texture::TextureSourceKey key{
                .textureHash = XXH64(guest, bytes, 0), .width = width, .height = height, .format = GX_TF_RGB565};
            pic.registration = aurora::texture::register_replacement(key,
                                                                     {.bytes = pic.pixels,
                                                                      .width = pic.width,
                                                                      .height = pic.height,
                                                                      .mipCount = 1,
                                                                      .gxFormat = GX_TF_RGBA8_PC,
                                                                      .label = "Codec background"},
                                                                     {.priority = 1000});
            logf("gfx", "Codec background %ux%u at half framebuffer resolution (guest %ux%u)", pic.width, pic.height,
                 width, height);
        }
    }
    if (s_copyDests.erase(addr)) {
        ensureFrame();
        if (s_inFrame) {
            aur(GX_AURORA_DESTROY_COPY_TEX);
            fifo::write_u64(reinterpret_cast<u64>(physPtr(addr, 1)));
        }
    }
    s_texDirty = 0xFF;
    // Recheck texture hashes on the next bind, even within the same frame.
    for (auto& entry : s_texInfo) {
        entry.second.hashTb = 0;
        entry.second.frame = ~0ull;
    }
    s_codecTextureId = 0;
    if (addr && width && height && width <= 1024 && height <= 1024) {
        s_codecSnapshotImage = (GX_TF_RGB565 << 20) | ((height - 1) << 10) | (width - 1);
        textureIdentity(addr, s_codecSnapshotImage, false, 1, physPtr(addr, 1), s_codecTextureId,
                        s_codecTextureVersion);
    }
}

u32 xfbLines() { return s_xfbLines; }
u32 shadeRingSeenAt() { return s_ringSeenAt.load(std::memory_order_relaxed); }

}  // namespace rt::gfx

// --- save states ----------------------------------------------------------------------------
// The register state the stream built (BP, CP, XF as loaded, palette loads) is part of a state.
// After a load it goes to Aurora again through onCommand, as the game's own writes would
// (actions left out: EFB copies, palette loads, draw done and tokens), so Aurora's state, which
// belongs to the session's own timeline, matches the restored game. Textures and arrays are
// sent again at their next use; one frame may mix the two timelines.
namespace rt::gfx {
namespace gx_impl {
struct TlutRec {
    u32 tmem, addr, entries;
};
bool replayedBp(u32 reg) {
    switch (reg) {
    case 0x45:
    case 0x47:
    case 0x48:  // draw done, tokens
    case 0x52:  // EFB copy
    case 0x64:
    case 0x65:
    case 0x66:  // palette load, texture cache invalidation
    case 0x67:  // performance counters
    case kScreenSpaceMarker:
    case 0xFE:  // mask
        return false;
    default: return true;
    }
}
}  // namespace gx_impl

void gpuDrain() { gpSync(); }

void bridgeSaveState(state::Writer& w) {
    w.section("GFX ");
    w.pod(s_bp);
    w.pod(s_bpValid);
    w.pod(s_bpMask);
    w.pod(s_cp);
    w.pod(s_cpValid);
    w.pod(s_xfMem);
    w.pod(s_xfBlock);
    std::vector<TlutRec> tluts;
    tluts.reserve(s_tlutLoads.size());
    for (const auto& [tmem, ld] : s_tlutLoads) tluts.push_back({tmem, ld.addr, ld.entries});
    w.vec(tluts);
    w.pod(s_screenSpaceWindow);
    w.pod(s_fillWindow);
}

void bridgeLoadState(state::Reader& r) {
    r.section("GFX ");
    r.pod(s_bp);
    r.pod(s_bpValid);
    r.pod(s_bpMask);
    r.pod(s_cp);
    r.pod(s_cpValid);
    r.pod(s_xfMem);
    r.pod(s_xfBlock);
    std::vector<TlutRec> tluts;
    r.vec(tluts);
    s_tlutLoads.clear();
    for (const TlutRec& t : tluts) s_tlutLoads[t.tmem] = {t.addr, t.entries};
    s_tlutEpoch++;
    r.pod(s_screenSpaceWindow);
    r.pod(s_fillWindow);
}

void bridgeAfterLoad() {
    if (!s_enabled) return;
    clearCodecPicture();
    const u32 mask = s_bpMask;
    s_bpMask = 0xFFFFFF;
    s_viewportWords = s_projectionWords = 0;
    s_projShiftX = s_projShiftY = 0.f;
    s_boxOffX = s_boxOffY = 0;
    s_boxBiasSent = false;
    s_codecObject = false;
    std::vector<u8> cmd;
    auto put32 = [&](u32 v) {
        for (int s = 24; s >= 0; s -= 8) cmd.push_back(u8(v >> s));
    };
    for (u32 reg = 0; reg < 256; reg++) {  // CP (array bases included: the bridge keeps those)
        if (!s_cpValid[reg]) continue;
        cmd = {0x08, u8(reg)};
        put32(s_cp[reg]);
        onCommand(cmd.data(), u32(cmd.size()));
    }
    for (u32 a = 0; a < kXfShadow; a++) {  // XF, in the blocks the game loaded
        const u32 n = std::min<u32>(s_xfBlock[a], kXfShadow - a);
        if (!n) continue;
        cmd = {0x10};
        put32(((n - 1) << 16) | a);
        for (u32 i = 0; i < n; i++) put32(s_xfMem[a + i]);
        onCommand(cmd.data(), u32(cmd.size()));
    }
    for (u32 reg = 0; reg < 256; reg++) {  // BP
        if (!s_bpValid[reg] || !replayedBp(reg)) continue;
        cmd = {0x61};
        put32((reg << 24) | (s_bp[reg] & 0xFFFFFF));
        onCommand(cmd.data(), u32(cmd.size()));
    }
    sendScissor();
    sendViewport();
    sendProjection();
    if (mask != 0xFFFFFF) {  // the game's pending BP mask (its next write takes it)
        s_bpMask = mask;
        fifo::write_u8(0x61);
        fifo::write_u32(0xFE000000u | mask);
    }
    for (Array& a : s_arrays) a.sentSize = 0;
    s_texDirty = 0xFF;
    for (TlutSlot& t : s_tlutSlots) t = TlutSlot{};
    s_tlutEpoch++;
    for (auto& [key, t] : s_texInfo) {
        t.frame = ~0ull;
        t.hashTb = 0;
    }
    setMenuTiling(false);
    s_efbFresh = false;
    s_lastPictureDest = s_lastPictureFlips = s_hiddenRun = 0;
    logf("state", "renderer state replayed");
}

// back to the main menu (loading_scene.cpp loadingSceneBackToTitle): while the boot is skipped
// No draw or screen copy occurs during the stall (measured 3.5 s); called each
// retrace meanwhile (hle_game.cpp bootSkipTick), it presents a picture - the loading scene, from menuDraw - when none
// came for 1/60 s; after the skip, while the scene fades out over the title, only when none came for 1/20 s (the
// game's own pictures are never cut in two)
void titleReturnPresent(bool hidden) {
    if (!s_enabled || tbNow() - s_lastFrameTb < (hidden ? kTbClock / 60 : kTbClock / 20)) return;
    ensureFrame();
    if (s_inFrame) endFrame();
}

// The weapon wheel moves at the screen's own pace while the game behind it goes slowly (weapon_wheel.cpp): the game's last
// picture again, and the wheel as it is by now, when the game has nothing to do (events.cpp idleWait) and no picture came for
// a 60th of a second. Never in the middle of one of the game's.
void subtitlesAgain();  // (subtitles_hd.cpp)
void wheelPicture() {
    static u64 last = 0;
    const u64 now = tbNow();
    if (!s_enabled || s_inFrame || state::g_pending || now - std::max(last, s_lastFrameTb) < kTbClock / 62) return;
    last = now;
    pollEvents();
    input::wheelNow();
    if (!aurora_begin_frame()) return;
    subtitlesAgain();
    subtitlesDraw();
    menuDraw();
    touchDraw();
    aurora_end_frame();
}

// The scene library's page (scene_library.cpp): called from inside the game's request for a stage, back when the page
// is done with. The picture begun, if any, goes out with the page over it; the pause then draws the page alone.
void theaterHold() {
    while (sceneLibPageOpen()) {
        if (s_enabled && s_inFrame) endFrame();
        else if (s_enabled) pauseLoop();
        if (sceneLibPageOpen()) sceneLibClose();  // (nothing to draw with, or a save state asked for meanwhile)
    }
}
// Its cover while the game runs unseen, when the game itself sent no picture for a while (never cutting one of the
// game's in two while they are shown)
void theaterPresent() {
    if (!s_enabled || tbNow() - s_lastFrameTb < (cinematicSkip() ? kTbClock / 40 : kTbClock / 5)) return;
    ensureFrame();
    if (s_inFrame) endFrame();
}

}  // namespace rt::gfx
