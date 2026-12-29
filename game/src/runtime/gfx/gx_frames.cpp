// The GX bridge: frames and pausing the game.
// ---------------------------------------------------------------------------------------
// frames
// ---------------------------------------------------------------------------------------
#include "gx_bridge_internal.h"

#include "../content/content.h"

namespace rt::gfx {
namespace gx_impl {

u64 s_lastPollTb = 0;
bool s_pauseRequested = false, s_paused = false;  // (pauseLoop, below)

void pollEvents() {
    s_lastPollTb = tbNow();
    touchScriptTick();  // (MGSTT_TOUCH_SCRIPT: test runs)
    const AuroraEvent* e = nullptr;
    onSystemStack([&] { e = aurora_update(); });
    for (; e && e->type != AURORA_NONE; ++e) {
        if (e->type == AURORA_EXIT) {
            logf("gfx", "window closed");
            if (!menuRequestExit()) quitToDesktop();  // (the exit dialog asks first)
        }
        if (e->type == AURORA_SDL_EVENT) {
            const auto t = e->sdl.type;
            // (a touch resumes once lifted - a finger that went down during the pause, not PAUSE's own)
            static bool fingerDownInPause = false;
            if (!s_paused) fingerDownInPause = false;
            if (s_pauseRequested && s_paused && t == SDL_EVENT_FINGER_DOWN) fingerDownInPause = true;
            if (s_pauseRequested && s_paused && !menuOpen() &&
                ((t == SDL_EVENT_FINGER_UP && fingerDownInPause) || t == SDL_EVENT_GAMEPAD_BUTTON_DOWN ||
                 t == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                 (t == SDL_EVENT_KEY_DOWN && !e->sdl.key.repeat && e->sdl.key.key != SDLK_F1))) {
                s_pauseRequested = false;  // (that press is the resume, not the game's)
                logf("gfx", "PAUSE: resumed by a %s",
                     t == SDL_EVENT_FINGER_UP             ? "touch"
                     : t == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? "button"
                                                          : "key or click");
                continue;
            }
            // (while PAUSE holds the game its touches go nowhere: no finger left held on a control after)
            if (s_pauseRequested && s_paused && !menuOpen() &&
                (t == SDL_EVENT_FINGER_DOWN || t == SDL_EVENT_FINGER_MOTION || t == SDL_EVENT_FINGER_UP ||
                 t == SDL_EVENT_FINGER_CANCELED))
                continue;
            menuEvent(&e->sdl);
            touchEvent(&e->sdl);
            audio::deviceEvent(&e->sdl);
        }
        // F11 or Alt+Enter: toggle fullscreen
        if (e->type == AURORA_SDL_EVENT && e->sdl.type == SDL_EVENT_KEY_DOWN && !e->sdl.key.repeat &&
            (e->sdl.key.key == SDLK_F11 || (e->sdl.key.key == SDLK_RETURN && (e->sdl.key.mod & SDL_KMOD_ALT)))) {
            if (SDL_Window* w = aurora_get_window()) {
                const bool full = (SDL_GetWindowFlags(w) & SDL_WINDOW_FULLSCREEN) != 0;
                SDL_SetWindowFullscreen(w, !full);
                settings::get().fullscreen = !full;
                settings::get().fullscreenSession = false;  // (the player's own choice from now on)
                settings::save();
            }
        }
    }
}

// Every pipeline in the cache - each one the game has drawn with on this PC - is built before
// the game starts (the player's choice: nothing seen before pops in while its shader compiles;
// Aurora skips a draw until its pipeline exists). Aurora queues them all when it initializes
// (rebuild_pipeline_cache, in the order the game first used them); with Dawn's blob cache that
// takes ~2 s, after a graphics driver update each one compiles again (~25 ms on Aurora's one
// worker: ~55 s for 2,100; patch 0020's 8 workers: ~10 s). The texture packs' prefetch (mods.cpp,
// setting prefetch_textures) runs meanwhile and is waited for too. The setting
// precompile_shaders off (Display page) or MGSTT_NO_PRECOMPILE=1 starts the game at once: the
// queue is still built, on the workers while the game runs, and a draw whose pipeline is not
// built yet is skipped (or drawn by the ubershader, if that is on) until it is.
// The loading screen (drawShaderProgress) also shows for a moment when there is nothing
// to wait for (no texture pack, shaders off or all cached): the window never sits white and empty
// while the game boots. loadingFrame draws one of it (also right after the window opens).
bool s_loadCounts = false;  // (precompileShaders knows what there is to load; before it nothing is done yet)
void loadingFrame() {
    const AuroraStats* st = aurora_get_stats();
    if (!st) return;
    const auto tex = aurora::texture::prefetch_status();
    pollEvents();
    if (aurora_begin_frame()) {
        const u32 done = st->createdPipelines, total = std::max(done + st->queuedPipelines, 1u);
        // (the first frame, before the packs are read, said all was done: the bar never knew how far the load was)
        drawShaderProgress(!s_loadCounts         ? 0
                           : st->queuedPipelines ? done
                                                 : total,
                           total, tex.done, tex.total, tex.bytes);
        aurora_end_frame();
    }
}
// Even pictures, 60 a second (16 ms of waiting on top of each frame's own work gave 40 to 55, unevenly)
void loadingWait() {
    static u64 next = 0;
    constexpr u64 kStep = SDL_NS_PER_SECOND / 60;
    if (settings::get().vsync) return SDL_Delay(1);  // (the display paces them)
    const u64 now = SDL_GetTicksNS();
    if (next + kStep < now || next > now + kStep) next = now;
    next += kStep;
    if (next > now) SDL_DelayPrecise(next - now);
}

// one picture of the PSX boot played before the game starts (intro4k.cpp intro4kPreBoot)
void preBootFrame() {
    pollEvents();
    if (aurora_begin_frame()) {
        intro4kDraw();
        aurora_end_frame();
    }
}

void precompileShaders() {
    struct PreBoot {  // (whichever way this returns, the PSX boot where the disc has no boot movie)
        ~PreBoot() { intro4kPreBoot(preBootFrame); }
    } preBoot;
    const AuroraStats* st = aurora_get_stats();
    if (!st) return;
    s_loadCounts = true;
    // (the packs decode on every core meanwhile: the scene's pictures come first)
    struct Priority {
        Priority() { SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH); }
        ~Priority() { SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_NORMAL); }
    } priority;
    const u64 t0 = tbNow();
    const u64 minShow = envFlag("MGSTT_BACKGROUND") ? 0 : kTbClock / 2;  // (the loading bar, always)
    if (envFlag("MGSTT_NO_PRECOMPILE") || !settings::get().precompileShaders) {
        logf("gfx", "shaders not precompiled (setting): %u from the cache compile while the game runs",
             st->createdPipelines + st->queuedPipelines);
        while (tbNow() - t0 < minShow) {
            loadingFrame();
            loadingWait();
        }
        if (!loadingSceneTitleReturn()) {  // (as below)
            loadingSceneFinale(loadingFrame);  // (the hold-up and the logo, then the game)
            loadingSceneEnd();
        }
        return;
    }
    u32 total = 0;
    bool waited = false;
    for (;;) {
        const u32 queued = st->queuedPipelines;
        const auto tex = aurora::texture::prefetch_status();
        if (queued == 0 && tex.done >= tex.total) {
            if (tbNow() - t0 >= minShow) break;
            loadingFrame();
            loadingWait();
            continue;
        }
        waited = true;
        const u32 done = st->createdPipelines;
        total = std::max(total, done + queued);
        pollEvents();
        if (aurora_begin_frame()) {
            drawShaderProgress(done, total, tex.done, tex.total, tex.bytes);
            aurora_end_frame();
        }
        loadingWait();
    }
    // back to the main menu: no finale - the scene stays up over the boot's skip and fades out
    // over the title (loadingSceneBackToTitle). The finale waited for its end, which only drawing it gives: the
    // Previously the black return lasted the full 7 s finale timeout; loading took 1.8 s.
    if (!loadingSceneTitleReturn()) {
        loadingSceneFinale(loadingFrame);  // (the hold-up and the logo, then the game)
        loadingSceneEnd();
    }
    if (!waited) return;
    const auto tex = aurora::texture::prefetch_status();
    logf("gfx", "before the game started (%.1f s): %u pipelines built, %llu textures prefetched (%.1f GiB%s)",
         double(tbNow() - t0) / double(kTbClock), st->createdPipelines, (unsigned long long)tex.total,
         double(tex.bytes) / double(1ull << 30), tex.budgetFull ? ", memory budget reached" : "");
}

// The launcher: the settings menu (menu.cpp, in a launcher mode) before the game boots, so
// everything - display, texture packs, shader preparation, controls, achievements - can be set
// before anything of the game runs. On by default (settings::launcher, the first page's "Show
// launcher at start"); MGSTT_LAUNCHER=1/0 overrides (a restart sets it: a reset goes straight into
// the game, "Back to launcher" here), then automated runs skip it, then --launcher /
// --no-launcher / --play (the launcher's Play: its own page has the settings), then the
// setting. Aurora is up meanwhile: its workers build the cached pipelines and prefetch textures
// while the player looks at the settings.
bool launcherWanted(int argc, char** argv) {
    for (int i = 1; i < argc; i++)  // (the installer, Instalar MGS Twin Snakes.exe; MGSTT_INSTALL=1 in tests)
        if (!strcmp(argv[i], "--install")) {
            menuSetInstaller();
            return true;
        }
    if (envFlag("MGSTT_INSTALL")) {
        menuSetInstaller();
        return true;
    }
    if (const char* e = rt::envGet("MGSTT_LAUNCHER"); e && *e) return *e == '1';
    if (envFlag("MGSTT_BACKGROUND") || envFlag("MGSTT_HEADLESS") || rt::envGet("MGSTT_INPUT") || envFlag("MGSTT_MENU"))
        return false;
    // a copy that installs its own content (the RecompLauncher's zip, which starts with --play; Linux) and has none
    // yet: the launcher once, with the extra content page, or the player never learns of the mods and translations
    if (content::here() && !content::anyInstalled() && !settings::get().contentOffered) {
        logf("gfx", "launcher once: no extra content yet in this copy");
        return true;
    }
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--launcher")) return true;
        if (!strcmp(argv[i], "--no-launcher") || !strcmp(argv[i], "--play")) return false;
    }
    return settings::get().launcher;
}

void runLauncher() {
    logf("gfx", "launcher open");
    const u64 t0 = tbNow();
    presence::setLauncher(true);
    launcherOpen();
    for (;;) {
        pollEvents();  // (closing the window quits)
        ra::idle();  // a login from the ACHIEVEMENTS page
        bool start = false;
        if (aurora_begin_frame()) {
            start = launcherFrame();
            aurora_end_frame();
        }
        if (start) break;
        SDL_Delay(8);
    }
    presence::setLauncher(false);
    logf("gfx", "launcher: game started after %.1f s; settings: %s", double(tbNow() - t0) / double(kTbClock),
         settings::summary().c_str());
}

void testQuad();
bool s_testClear = false;  // MGSTT_GFX_TEST: clear each frame to magenta (is presentation working?)
bool s_xfb = true;  // MGSTT_NO_XFB: present the EFB instead of the emulated XFB
bool s_copyLog = false;  // MGSTT_COPY_LOG: every display copy and where it lands

// Aurora renders on its own thread (GX_PROCESSING_THREAD); gpSync waits until it has caught
// up with every command sent. The game sees the GPU's progress only through draw done, draw
// sync tokens and the CP's status and pointers: syncing there keeps memory the game reuses
// afterwards (vertex arrays, textures) from being read late. MGSTT_GX_THREAD=0 renders inline.
bool s_gxThread = false;
// The game thread's waits on Aurora (MGSTT_FRAME_LOG): syncs and the time they took, and the time
// beginning a frame took (Aurora waits there for a free frame slot)
u64 s_syncs = 0, s_syncTb = 0, s_beginTb = 0;
u64 s_frameBeginTb = 0;  // when this frame began (MGSTT_HITCH_LOG)
void gpSync() {
    if (s_gxThread && s_inFrame) {
        const u64 t0 = tbNow();
        fifo::drain();
        s_syncs++;
        const u64 dt = tbNow() - t0;
        s_syncTb += dt;
        g_auroraWaitTb += dt;
    }
}

void ensureFrame() {
    if (s_inFrame) return;
    pollEvents();
    const u64 t0 = tbNow();
    s_inFrame = aurora_begin_frame();
    const u64 dt = tbNow() - t0;
    s_beginTb += dt;
    g_auroraWaitTb += dt;
    s_frameBeginTb = t0;  // (MGSTT_HITCH_LOG)
    if (s_inFrame && s_testClear) {
        aur(GX_AURORA_CLEAR);
        fifo::write_u8(0x0F);  // whole target, color, alpha, depth
        for (int i = 0; i < 4; i++) fifo::write_u32(0);
        fifo::write_u8(255);
        fifo::write_u8(0);
        fifo::write_u8(255);
        fifo::write_u8(255);
        fifo::write_u32(0xFFFFFF);
        testQuad();
    }
}

// A green quad drawn purely with raw hardware registers, as the game's own GX code would.
void testQuad() {
    auto bp = [](u32 v) {
        fifo::write_u8(0x61);
        fifo::write_u32(v);
    };
    auto cp = [](u8 r, u32 v) {
        fifo::write_u8(0x08);
        fifo::write_u8(r);
        fifo::write_u32(v);
    };
    auto xf = [](u16 a, std::initializer_list<u32> vals) {
        fifo::write_u8(0x10);
        fifo::write_u32((u32(vals.size() - 1) << 16) | a);
        for (u32 v : vals) fifo::write_u32(v);
    };
    auto f = [](float x) {
        u32 u;
        memcpy(&u, &x, 4);
        return u;
    };
    cp(0x50, 0x2200);  // POS, CLR0 direct
    cp(0x60, 0);
    cp(0x70, 0x40016009);  // POS XYZ f32, CLR0 RGBA8
    xf(0x1008, {1});  // one color
    xf(0x1009, {1});
    xf(0x100E, {1});  // color0: vertex color, no lighting
    xf(0x1010, {1});
    xf(0x103F, {0});
    bp(0x00000010);  // genmode: 1 color, 0 texgens, 1 stage, no culling
    bp(0xC008FFFA);  // TEV color = RASC
    bp(0xC108FFD0);  // TEV alpha = RASA
    bp(0x2800003F);  // stage 0: no texture, color0
    bp(0x41000018);  // color+alpha update, no blending
    bp(0x40000000);  // no Z
    bp(0xF33F0000);  // alpha test always
    xf(0x0000, {f(1), 0, 0, 0, 0, f(1), 0, 0, 0, 0, f(1), 0});
    cp(0x30, 0);
    xf(0x1018, {0});
    xf(0x101A, {f(320), f(-240), f(16777215), f(660), f(580), f(16777215)});
    xf(0x1020, {f(2.f / 640), f(-1), f(-2.f / 480), f(1), 0, f(-0.5f), 1});
    bp(0x20154154);
    bp(0x213D3333);
    bp(0x590D5B56);  // scissor offset 340 in Aurora's (negated) convention
    fifo::write_u8(0x80);  // quads, format 0
    fifo::write_u16(4);
    const float vtx[4][2] = {{100, 100}, {540, 100}, {540, 380}, {100, 380}};
    for (auto& v : vtx) {
        fifo::write_u32(f(v[0]));
        fifo::write_u32(f(v[1]));
        fifo::write_u32(0);
        fifo::write_u32(0x00FF00FF);
    }
    fifo::finish_draw();
}

// MGSTT_FRAME_LOG: every 10 s, presented frame intervals against the retrace period (how many
// overran it) and the time Aurora's end of frame (submit, present) took.
void frameLog(u64 endStart, u64 endDone) {
    // MGSTT_FRAME_LOG=1: every 10 s; =<n> (2 or more): every n seconds
    static const int secs = rt::envGet("MGSTT_FRAME_LOG") ? std::max(1, atoi(rt::envGet("MGSTT_FRAME_LOG"))) : 0;
    if (!secs) return;
    static u64 last = 0, windowStart = 0, frames = 0, over = 0, maxInterval = 0, endSum = 0, endMax = 0, drawsSum = 0,
               drawsMax = 0;
    // Aurora's per-frame buffers, largest frame (its stats describe the last frame it finished)
    static u32 vertMax = 0, idxMax = 0, uniMax = 0, storMax = 0;
    const u64 period = u64(double(kTbClock) / viRate());
    if (last) {
        const u64 interval = endDone - last;
        if (interval > period + period / 2) over++;
        maxInterval = std::max(maxInterval, interval);
    }
    last = endDone;
    if (!windowStart) windowStart = endDone;
    frames++;
    endSum += endDone - endStart;
    endMax = std::max(endMax, endDone - endStart);
    drawsSum += s_frameDraws;
    drawsMax = std::max<u64>(drawsMax, s_frameDraws);
    if (const AuroraStats* st = aurora_get_stats()) {
        vertMax = std::max(vertMax, st->lastVertSize);
        idxMax = std::max(idxMax, st->lastIndexSize);
        uniMax = std::max(uniMax, st->lastUniformSize);
        storMax = std::max(storMax, st->lastStorageSize);
    }
    if (endDone - windowStart >= u64(secs == 1 ? 10 : secs) * kTbClock) {
        auto ms = [](u64 tb) { return double(tb) * 1000.0 / double(kTbClock); };
        logf(
            "frame",
            "%llu frames (%.1f fps), %llu over 1.5 periods, longest %.2f ms; end of frame avg %.2f max %.2f ms; "
            "%llu draws/frame (max %llu); largest frame: verts %u KiB, indices %u KiB, uniforms %u KiB, storage %u KiB; "
            "waits on Aurora a frame: %.1f syncs %.2f ms, frame start %.2f ms",
            (unsigned long long)frames, double(frames) * double(kTbClock) / double(endDone - windowStart),
            (unsigned long long)over, ms(maxInterval), ms(endSum) / double(frames), ms(endMax),
            (unsigned long long)(drawsSum / frames), (unsigned long long)drawsMax, vertMax >> 10, idxMax >> 10,
            uniMax >> 10, storMax >> 10, double(s_syncs) / double(frames), ms(s_syncTb) / double(frames),
            ms(s_beginTb) / double(frames));
        windowStart = endDone;
        s_syncs = s_syncTb = s_beginTb = 0;
        frames = over = maxInterval = endSum = endMax = drawsSum = drawsMax = 0;
        vertMax = idxMax = uniMax = storMax = 0;
    }
}

// MGSTT_GPU_LOG=<file.csv>: where each frame's time goes on the graphics card, by its own clock: when the line was written
// (ms, as MGSTT_PICTURE_LOG's), the frame, the part of it no pass was at work, and each pass's name=ms.
void gpuLogStart() {
    const char* path = rt::envGet("MGSTT_GPU_LOG");
    static FILE* const f = path && *path ? fopen(path, "wb") : nullptr;
    if (!f) return;
    setvbuf(f, nullptr, _IOFBF, 256 * 1024);
    fputs("mono_ms,frame_ms,idle_ms,passes\n", f);
    atexit([] { fflush(f); });
    aurora_gpu_times([](double frame, double idle, const AuroraGpuPass* passes, uint32_t n) {
        fprintf(f, "%.3f,%.4f,%.4f,", double(SDL_GetTicksNS()) / 1e6, frame, idle);
        for (uint32_t i = 0; i < n; i++) fprintf(f, "%s%s=%.4f", i ? ";" : "", passes[i].name, passes[i].ms);
        fputc('\n', f);
        static int lines = 0;
        if (++lines % 120 == 0) fflush(f);
    });
}

// MGSTT_PICTURE_LOG=<file.csv>: one line per picture presented, for the project's 60 FPS
// contract (validation thresholds: >= 300 intervals between NEW pictures after the warm-up,
// >= 59.9 a second, P95 <= 16.949 ms, none >= 25.424 ms). Its columns are the frame-window CSV's:
// mono_ms (the clock after Aurora's present, microseconds), quadro_novo (1: here a presented picture is always a new
// one - a repeated copy is never presented, the display-copy code above), seq_jogo (the picture's number), area (the
// stage), conteudo (r_sna in play, pausa, codec, or the stage's kind), perdidos (0: lines are never dropped).
// Written on this thread into a 256 KiB buffer, flushed every 120 lines and at exit.
// mono_ms is the real present: Aurora presents on its render worker, after the game thread hands the frame over
// (aurora_end_frame returns at once). Aurora's after_present calls presentHook there (our Aurora frame.cpp,
// aurora_set_present_hook); the times wait in a ring until this thread writes them with the stage as it is now.
// entrega_ms (an extra column) is the old clock: when the game thread handed the frame to the worker. jogo_ms (another): what
// the game's thread worked for it, without its waits for the next event, for the renderer and for a frame slot.
FILE* s_pictureFile = nullptr;
constexpr u32 kPresentRing = 512;
std::atomic<u64> s_presentNs[kPresentRing];
std::atomic<u32> s_presentHead{0};
void presentHook() {
    const u32 i = s_presentHead.load(std::memory_order_relaxed);
    s_presentNs[i % kPresentRing].store(SDL_GetTicksNS(), std::memory_order_relaxed);
    s_presentHead.store(i + 1, std::memory_order_release);
}
void pictureLog() {
    static FILE* f = [] {
        const char* path = rt::envGet("MGSTT_PICTURE_LOG");
        s_pictureFile = path && *path ? fopen(path, "wb") : nullptr;
        if (s_pictureFile) {
            setvbuf(s_pictureFile, nullptr, _IOFBF, 256 * 1024);
            fputs("mono_ms,quadro_novo,seq_jogo,area,conteudo,perdidos,entrega_ms,jogo_ms\n", s_pictureFile);
            atexit([] { fflush(s_pictureFile); });
            aurora_set_present_hook(presentHook);
        }
        return s_pictureFile;
    }();
    if (!f) return;
    static u64 seq = 0;
    static u32 tail = 0;
    std::string area = currentStage();
    if (area.empty()) area = "boot";
    const char* content = !gameInPlay()  ? (area.rfind("demo", 0) == 0 ? "cutscene" : "menu")
                          : gamePaused() ? "pausa"
                          : codecOpen()  ? "codec"
                                         : "r_sna";
    const double handed = double(SDL_GetTicksNS()) / 1e6;
    static u64 lastAt = 0, lastWaits = 0;
    const u64 at = tbNow(), waits = g_idleTb + s_syncTb + s_beginTb;  // (the last two start again with MGSTT_FRAME_LOG)
    const u64 since = lastAt ? at - lastAt : 0, waited = waits >= lastWaits ? waits - lastWaits : 0;
    const double worked = double(since > waited ? since - waited : 0) * 1000.0 / double(kTbClock);
    lastAt = at, lastWaits = waits;
    const u32 head = s_presentHead.load(std::memory_order_acquire);
    u32 lost = 0;
    if (head - tail > kPresentRing) {
        lost = head - tail - kPresentRing;
        tail = head - kPresentRing;
    }
    for (; tail != head; tail++, lost = 0)
        fprintf(f, "%.3f,1,%llu,%s,%s,%u,%.3f,%.3f\n",
                double(s_presentNs[tail % kPresentRing].load(std::memory_order_relaxed)) / 1e6,
                (unsigned long long)++seq, area.c_str(), content, lost, handed, worked);
    static u64 flushed = 0;
    if (seq - flushed >= 120) {
        fflush(f);
        flushed = seq;
    }
}

// the present pacer. The game paces itself on the emulated retrace (hw.cpp onVi) and Aurora
// presents in mailbox mode (cfg.vsync off), so a picture went to the display whenever the render worker finished it:
// the retrace's own jitter (the timer, the guest's safepoints) plus the picture's own work made presents +-1 ms
// apart (heliport, 40 s still: median 16.69 ms but P95 17.69 ms, 31% over 16.949 ms - the project's 60 FPS
// contract fails on that). The pacer holds each primary present on the render worker (after the
// picture's GPU work is submitted: Aurora frame.cpp aurora_set_pre_present_hook) until the next slot of a fixed grid
// one retrace apart, set by the pictures themselves:
// - a picture before its slot waits for it (a high-resolution waitable timer, then a spin for the last 1 ms);
// - one a little late (under half a retrace) goes at once and the grid moves to it (later);
// - one later than that (a picture the game skipped), or the first, goes at once and starts the grid again;
// - every 60 pictures, if none came within 2 ms of its slot, the grid moves back (earlier) by up to 0.3 ms, so a
//   late picture's shift does not add latency for good.
// The game thread never waits for it (the worker keeps two frame slots). MGSTT_PRESENT_PACE=0 turns it off (the
// as before); every 30 s the session log has a "pace" line (its waits and moves).
std::atomic<u64> s_paceWaits{0}, s_paceWaitTb{0}, s_paceWaitMax{0}, s_paceLate{0}, s_paceRestart{0}, s_paceBack{0};
std::atomic<u64> s_pacePeriodTb{0};
}  // namespace gx_impl
}  // namespace rt::gfx
#if defined(_WIN32)
// kernel32's waitable timer without <windows.h> (its macros clash with GX names)
extern "C" __declspec(dllimport) void* __stdcall CreateWaitableTimerExW(void*, const wchar_t*, unsigned long,
                                                                        unsigned long);
extern "C" __declspec(dllimport) int __stdcall SetWaitableTimer(void*, const long long*, long, void*, void*, int);
extern "C" __declspec(dllimport) unsigned long __stdcall WaitForSingleObject(void*, unsigned long);
#else
#include <time.h>
#endif
namespace rt::gfx {
namespace gx_impl {
void paceSleepUntil(u64 target) {
#if defined(_WIN32)
    // CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 2, TIMER_ALL_ACCESS 0x1F0003
    static thread_local void* timer = CreateWaitableTimerExW(nullptr, nullptr, 2, 0x1F0003);
    for (;;) {
        const u64 now = tbNow();
        if (now >= target) return;
        const u64 leftUs = (target - now) * 1000000 / kTbClock;
        if (leftUs <= 1200) break;
        if (!timer) break;
        const long long due = -(long long)((leftUs - 1000) * 10);  // relative, 100 ns units: wake 1 ms early
        SetWaitableTimer(timer, &due, 0, nullptr, nullptr, 0);
        WaitForSingleObject(timer, 0xFFFFFFFF);
    }
#else
    for (;;) {
        const u64 now = tbNow();
        if (now >= target) return;
        const u64 leftUs = (target - now) * 1000000 / kTbClock;
        if (leftUs <= 400) break;  // (the system wakes within some 60 us; the rest is waited for below)
        const timespec rest{time_t((leftUs - 300) / 1000000), long((leftUs - 300) % 1000000 * 1000)};
        nanosleep(&rest, nullptr);
    }
#endif
    while (tbNow() < target) {}
}
void presentPace() {
    static u64 next = 0, minSlack = ~0ull;
    static u32 n = 0;
    const u64 period = s_pacePeriodTb.load(std::memory_order_relaxed);
    if (!period) return;
    const u64 now = tbNow();
    if (!next || now > next + period / 2 || next > now + 2 * period) {
        if (next) s_paceRestart.fetch_add(1, std::memory_order_relaxed);
        next = now;
    } else if (now >= next) {
        s_paceLate.fetch_add(1, std::memory_order_relaxed);
        next = now;
    } else {
        const u64 slack = next - now;
        minSlack = std::min(minSlack, slack);
        paceSleepUntil(next);
        s_paceWaits.fetch_add(1, std::memory_order_relaxed);
        s_paceWaitTb.fetch_add(slack, std::memory_order_relaxed);
        if (slack > s_paceWaitMax.load(std::memory_order_relaxed))
            s_paceWaitMax.store(slack, std::memory_order_relaxed);
    }
    next += period;
    if (++n >= 60) {
        const u64 margin = kTbClock / 500;  // 2 ms
        if (minSlack != ~0ull && minSlack > margin) {
            next -= std::min<u64>(minSlack - margin * 3 / 4, kTbClock * 3 / 10000);  // toward 1.5 ms, 0.3 ms at most
            s_paceBack.fetch_add(1, std::memory_order_relaxed);
        }
        n = 0;
        minSlack = ~0ull;
    }
}
// Frame rate 30: the game keeps its own speed
// (60 a second, as everywhere) and a picture is shown only 25 ms or more after the last shown one - every other one;
// a scene the game itself draws at 30 shows them all. MGSTT_FPS30_DIVISOR=1: the earlier way (the game's divisor 2 in
// play: half-speed movement, and the European game crashed going into a loaded save's stage).
bool fps30Divisor() {
    static const bool old = rt::envGet("MGSTT_FPS30_DIVISOR") && atoi(rt::envGet("MGSTT_FPS30_DIVISOR")) != 0;
    return old;
}
bool presentFilter30() {
    if (settings::get().fps != 30 || fps30Divisor()) return true;
    static u64 last = 0;
    const u64 now = tbNow();
    if (last && now - last < kTbClock / 40) return false;  // (25 ms)
    last = now;
    return true;
}
bool presentPaceOn() {
    static const bool on = !rt::envGet("MGSTT_PRESENT_PACE") || atoi(rt::envGet("MGSTT_PRESENT_PACE")) != 0;
    return on;
}
// on the game thread, every frame: the grid's period follows the retrace rate (settings fps); the log line every 30 s
void paceFrame(u64 now) {
    if (!presentPaceOn()) return;
    // Frame rate 30: the shown pictures come every
    // other retrace, so a grid one retrace apart took each for late and started again - no pacing at all (uneven 33/50 ms
    // with V-Sync off). The grid is two retraces apart then. MGSTT_FPS30_PACE=0: one retrace as before.
    static const bool pace30 = !rt::envGet("MGSTT_FPS30_PACE") || atoi(rt::envGet("MGSTT_FPS30_PACE")) != 0;
    const double slots = pace30 && settings::get().fps == 30 && !fps30Divisor() ? 2.0 : 1.0;
    s_pacePeriodTb.store(u64(slots * double(kTbClock) / viRate() + 0.5), std::memory_order_relaxed);
    static u64 windowStart = 0;
    if (!windowStart) {
        windowStart = now;
        return;
    }
    if (now - windowStart < 30 * kTbClock) return;
    windowStart = now;
    const u64 waits = s_paceWaits.exchange(0), waitTb = s_paceWaitTb.exchange(0), waitMax = s_paceWaitMax.exchange(0);
    const u64 late = s_paceLate.exchange(0), restart = s_paceRestart.exchange(0), back = s_paceBack.exchange(0);
    logf("pace",
         "30 s: %llu presents held for their slot (%.2f ms on average, %.2f at most), %llu a little late (the "
         "grid moved later), %llu restarts, %llu moves back",
         (unsigned long long)waits, waits ? double(waitTb) * 1000.0 / double(kTbClock) / double(waits) : 0.0,
         double(waitMax) * 1000.0 / double(kTbClock), (unsigned long long)late, (unsigned long long)restart,
         (unsigned long long)back);
}

// MGSTT_HITCH_LOG=1: in play, a frame that ends over 1.25 retraces after the one before is logged
// with where the game thread's time went since then: retraces counted, the guest idle (waiting for an event), syncs
// on Aurora's FIFO, the wait for a frame slot, Aurora's end of frame, the draws (the heliport's 22+28 ms pairs).
void hitchLog(u64 endStart, u64 endDone) {
    static const bool on = envFlag("MGSTT_HITCH_LOG");
    if (!on) return;
    static u64 last = 0, lastIdle = 0, lastSync = 0, lastBegin = 0, lastSyncs = 0;
    static u32 lastVi = 0;
    const u64 idle = g_idleTb, sync = s_syncTb, begin = s_beginTb, syncs = s_syncs;
    const u32 vi = viRetraceCount();
    const u64 period = u64(double(kTbClock) / viRate());
    if (last && endDone - last > period + period / 4 && gameInPlay()) {
        auto ms = [](u64 tb) { return double(tb) * 1000.0 / double(kTbClock); };
        auto d = [](u64 now, u64 before) { return now >= before ? now - before : now; };  // (MGSTT_FRAME_LOG resets)
        logf("hitch",
             "frame %llu ended %.2f ms after the last: %u retraces; guest idle %.2f ms, syncs %llu %.2f ms, "
             "frame slot %.2f ms, frame began %.2f ms after the last ended, end of frame %.2f ms, %u draws",
             (unsigned long long)s_frames, ms(endDone - last), vi - lastVi, ms(d(idle, lastIdle)),
             (unsigned long long)d(syncs, lastSyncs), ms(d(sync, lastSync)), ms(d(begin, lastBegin)),
             s_frameBeginTb > last ? ms(s_frameBeginTb - last) : -1.0, ms(endDone - endStart), s_frameDraws);
    }
    last = endDone;
    lastIdle = idle, lastSync = sync, lastBegin = begin, lastSyncs = syncs, lastVi = vi;
}

// --- pausing the game ---------------------------------------------------------------
// The port's menu open in play (setting pause_in_menu) or the touch controls' PAUSE (requestPause):
// the game holds still. Right after a frame ends - nothing of the next one sent yet - the game thread
// draws frames of its own (the menu, or the PAUSED card) until the menu closes or a touch, button or
// key resumes; then every clock the game reads moves on by the pause (cpu / events / hw TimeShift, as
// a state load moves them), so its time base stood still and no event comes due in a rush. A save
// state asked for meanwhile ends it (the game services it at its next safepoint).
// (the native Options labels under the PC SETTINGS glass) over the game's
// own Options screen the game is not paused: frozen, its last picture kept the labels under the glass and
// nativeOptionsLayer had no draws to leave out. MGSTT_OPT_COVER_PAUSE=1: paused there too .
bool menuPausesGame() {
    if (sceneLibPageOpen()) return true;  // (the DEMO THEATER's cards: the game waits inside its request for a stage)
    static const bool coverPause = envFlag("MGSTT_OPT_COVER_PAUSE");
    return menuOpen() && settings::get().pauseInMenu && (coverPause || !menuCoversNativeOptions());
}
std::atomic<u32> s_pauses{0};  // (input.cpp: what is held as one ends was not pressed for the game)
void pauseLoop() {
    const bool menu = menuPausesGame() && !launcherShowing();
    if (s_paused || !(menu || s_pauseRequested) || state::g_pending || cinematicSkip()) return;
    s_paused = true;
    const u64 t0 = tbNow();
    logf("gfx", "game paused (%s)", menu ? "the menu is open" : "PAUSE");
    audio::flush();
    diagPause(true);
    u64 last = 0;
    for (;;) {
        pollEvents();
        if (!(menuPausesGame() || s_pauseRequested) || state::g_pending) break;
        ra::idle();
        if (aurora_begin_frame()) {
            menuDraw();
            // (the touch controls' own PAUSE only: the picture on which a menu or the exit dialog closed had this card on
            // it too, "TOUCH THE SCREEN..." for a blink on a PC; no touch controls over it: they rest meanwhile)
            if (s_pauseRequested && !menuOpen() && !sceneLibPageOpen()) pausedCard();
            aurora_end_frame();
        }
        // about 60 frames a second (with V-Sync off a frame presents at once)
        const u64 frame = kTbClock / 60, now = tbNow();
        if (last && now - last < frame) SDL_Delay(u32((frame - (now - last)) * 1000 / kTbClock));
        last = tbNow();
    }
    const s64 d = s64(tbNow() - t0);
    cpuTimeShift(d);
    eventsTimeShift(d);
    hwTimeShift(d);
    s_lastPollTb = tbNow();
    diagPause(false);
    s_pauseRequested = false;
    s_paused = false;
    s_pauses++;
    logf("gfx", "game resumed after %.1f s paused", double(d) / double(kTbClock));
}

void endFrame() {
    if (!s_inFrame) return;
    if (s_copyLog) logf("gfx", "present: %u draws, display copy %d", s_frameDraws, int(s_hasDisplayCopy));
    subtitlesDraw();
    menuDraw();
    touchDraw();
    const u64 endStart = tbNow();
    mods::textureFrame(false);  // (Aurora's replacement counters reset at the end of a frame)
    aurora_end_frame();
    mods::textureFrame(true);
    const u64 endDone = tbNow();
    frameLog(endStart, endDone);
    pictureLog();
    paceFrame(endDone);
    hitchLog(endStart, endDone);
    diagFramePresented(s_frameDraws, endDone - endStart);  // session log: perf lines, stall reports (profiler.cpp)
    if (static const bool on = envFlag("MGSTT_SKY_FRAMES"); on) {
        static const bool all = rt::envGet("MGSTT_SKY_FRAMES")[0] == '2';
        if (s_skyFrameOdd || (all && gameInPlay() && currentStage() == "area02a"))
            logf("skyframe", "frame %llu (%u draws): %s", (unsigned long long)s_frames, s_frameDraws,
                 s_skyFrameNote.c_str());
        s_skyFrameNote.clear();
        s_skyFrameOdd = false;
        s_skyFrameMains = 0;
    }
    // (diagnosis of the heliport's one-picture holes, MGSTT_DRAWS_LOG=1) a picture with far fewer (or
    // more) draws than the ones around it, in play at the heliport
    if (static const bool on = envFlag("MGSTT_DRAWS_LOG"); on && gameInPlay() && currentStage() == "area02a") {
        static double ema = 0;
        static u64 n = 0;
        const double d = s_frameDraws;
        if (n++ > 30 && ema > 100 && (d < ema * 0.75 || d > ema * 1.35))
            logf("draws", "picture %llu: %u draws (%u perspective), around %.0f", (unsigned long long)s_frames,
                 s_frameDraws, s_frameWorldDraws, ema);
        ema = n == 1 ? d : ema * 0.9 + d * 0.1;
    }
    tileFrameEnd();
    hudFrameEnd(s_frameWorldDraws >= 20);  // (a few perspective draws could be a 2D screen's detail)
    s_frameWorldDraws = 0;
    aoFrameEnd();  // (light and shadows)
    pictureFrameEnd();  // (a cutscene made again)
    s_inFrame = false;
    s_frames++;
    msaaCheckFrame(s_frames);  // (the 4x MSAA start check)
    s_frameDraws = 0;
    s_drawsAtLastCopy = 0;
    s_topCopied = false;
    s_hasDisplayCopy = false;
    s_lastFrameTb = tbNow();
    pauseLoop();
}

}  // namespace gx_impl

u32 pausesEnded() { return gx_impl::s_pauses.load(); }

}  // namespace rt::gfx
