// Guest time base, decrementer and timed device events.
//
// Device state is only touched on the guest thread. A host timer thread sleeps (on a
// high-resolution waitable timer) until the earliest scheduled event and then raises
// g_irqPending; the guest polls it at loop
// back-edges (safepoint), runs due events there and takes interrupts if enabled.
#if defined(_WIN32)
#include <windows.h>
#include <timeapi.h>
#else
#include <time.h>
#endif

#include <atomic>
#include <condition_variable>
#include <chrono>
#include <limits>
#include <mutex>
#include <thread>

#include "weapon_wheel.h"
#include "runtime.h"

namespace rt {

void (*g_eventHandlers[EV_COUNT])() = {};
u64 g_timerFlags = 0;  // times the timer thread raised g_irqPending (MGSTT_GX_LOG)
volatile u32 g_irqLine = 0;

namespace {
#if defined(_WIN32)
LARGE_INTEGER s_qpcFreq, s_qpcStart;
#else
u64 s_clockStart = 0;  // nanoseconds
u64 clockNs() {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return u64(t.tv_sec) * 1000000000ull + u64(t.tv_nsec);
}
#endif
u64 s_due[EV_COUNT];  // 0 = not scheduled
std::mutex s_mu;
std::atomic<u64> s_earliest{~0ull};

u64 s_decBaseTb = 0;
u32 s_decValue = 0;
bool s_decPending = false;

void recomputeEarliest() {
    u64 e = ~0ull;
    for (u64 d : s_due)
        if (d && d < e) e = d;
    s_earliest = e;
}

// The timer thread sleeps on a high-resolution waitable timer. Ordinary sleeps (condition
// variables, Sleep) follow the system tick, and Windows 11 ignores timeBeginPeriod(1) for
// processes without a visible window (headless runs, windows behind others): retraces then
// fired a 15.6 ms tick late while the game idled waiting for them (the intro ran at ~1/3 speed).
#if defined(_WIN32)
HANDLE s_timer = nullptr;   // high-resolution waitable timer
HANDLE s_wakeEv = nullptr;  // schedule changed the earliest event
HANDLE s_guestEv = nullptr; // g_irqPending was raised (wakes an idle guest)

void wakeTimer() {
    if (s_wakeEv) SetEvent(s_wakeEv);
}
void signalGuest() { SetEvent(s_guestEv); }
void waitGuest(u32 ms) { WaitForSingleObject(s_guestEv, ms); }
void cpuRelax() { YieldProcessor(); }

void sleepUs(u64 us, bool wakeable) {
    constexpr u64 kMaxWaitUs = u64(std::numeric_limits<LONGLONG>::max()) / 10;
    LARGE_INTEGER due;
    due.QuadPart = -LONGLONG(std::min(us, kMaxWaitUs) * 10);  // relative, 100 ns units
    if (!SetWaitableTimer(s_timer, &due, 0, nullptr, nullptr, FALSE))
        fatal("cannot arm the guest event timer: %lu", GetLastError());
    HANDLE hs[2] = {s_timer, s_wakeEv};
    if (WaitForMultipleObjects(wakeable ? 2 : 1, hs, FALSE, INFINITE) == WAIT_FAILED)
        fatal("cannot wait for the guest event timer: %lu", GetLastError());
}
#else
// A flag another thread raises, taken by the wait that sees it (an auto-reset event)
struct Signal {
    std::mutex m;
    std::condition_variable cv;
    bool raised = false;
    void set() {
        {
            std::lock_guard lock(m);
            raised = true;
        }
        cv.notify_one();
    }
    void wait(u64 us) {
        std::unique_lock lock(m);
        cv.wait_for(lock, std::chrono::microseconds(us), [this] { return raised; });
        raised = false;
    }
} s_wakeEv, s_guestEv;

void wakeTimer() { s_wakeEv.set(); }
void signalGuest() { s_guestEv.set(); }
void waitGuest(u32 ms) { s_guestEv.wait(u64(ms) * 1000); }
void cpuRelax() {
#if defined(__x86_64__)
    __builtin_ia32_pause();
#else
    asm volatile("yield");
#endif
}

void sleepUs(u64 us, bool wakeable) {
    if (wakeable) s_wakeEv.wait(std::min<u64>(us, 3600000000ull));
    else std::this_thread::sleep_for(std::chrono::microseconds(us));
}
#endif

void raisePending() {
    g_irqPending = 1;
    signalGuest();
}

void timerThread() {
    for (;;) {
        const u64 e = s_earliest.load();
        const u64 now = tbNow();
        if (e <= now) {
            raisePending();
            g_timerFlags++;
            // the guest runs the event at its next safepoint (and reschedules); check again soon
            sleepUs(200, false);
            continue;
        }
        if (e == ~0ull) {
            sleepUs(50000, true);
            continue;
        }
        const u64 waitUs = (e - now) * 1000000 / kTbClock;
        if (waitUs > 300) sleepUs(waitUs - 150, true);  // wake a little early, then spin
        else
            while (tbNow() < e && s_earliest.load() == e) cpuRelax();
    }
}
}  // namespace

#if !defined(_WIN32)
u64 tbNow() {
    const u64 d = clockNs() - s_clockStart;
    return (d / 1000000000ull) * kTbClock + (d % 1000000000ull) * kTbClock / 1000000000ull;
}

void eventsInit() {
    s_clockStart = clockNs();
    std::thread(timerThread).detach();
}
#else
u64 tbNow() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    const u64 d = u64(t.QuadPart - s_qpcStart.QuadPart);
    const u64 f = u64(s_qpcFreq.QuadPart);
    return (d / f) * kTbClock + (d % f) * kTbClock / f;
}

void eventsInit() {
    if (!QueryPerformanceFrequency(&s_qpcFreq) || s_qpcFreq.QuadPart <= 0)
        fatal("QueryPerformanceFrequency failed: %lu", GetLastError());
    if (!QueryPerformanceCounter(&s_qpcStart)) fatal("QueryPerformanceCounter failed: %lu", GetLastError());
    timeBeginPeriod(1);
    s_timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!s_timer) s_timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);  // before Windows 10 1803
    if (!s_timer) fatal("cannot create the guest event timer: %lu", GetLastError());
    s_wakeEv = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!s_wakeEv) fatal("cannot create the event timer wake signal: %lu", GetLastError());
    s_guestEv = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!s_guestEv) fatal("cannot create the guest wake signal: %lu", GetLastError());
    std::thread(timerThread).detach();
}
#endif

void schedule(int id, u64 at) {
    if (unsigned(id) >= EV_COUNT) fatal("schedule: invalid event id %d", id);
    if (!at) at = 1;
    std::lock_guard lk(s_mu);
    s_due[id] = at;
    const u64 before = s_earliest.load();
    recomputeEarliest();
    if (s_earliest.load() < before) wakeTimer();
}

void unschedule(int id) {
    if (unsigned(id) >= EV_COUNT) fatal("unschedule: invalid event id %d", id);
    std::lock_guard lk(s_mu);
    s_due[id] = 0;
    recomputeEarliest();
}

bool scheduled(int id) {
    if (unsigned(id) >= EV_COUNT) return false;
    return s_due[id] != 0;
}

void wakeGuest() { raisePending(); }

u64 g_idleWaits = 0;  // MGSTT_GX_LOG statistics

void idleWait(Ctx& c, u32 pc) {
    if (!g_irqPending && !g_irqLine) {
        g_idleWaits++;
        if (wheel::slowed()) gfx::wheelPicture();  // (one of the wheel's own, when it is due)
        // The timer thread signals when an event is due; the timeout only bounds a missed wake.
        const u64 t0 = tbNow();
        waitGuest(4);
        g_idleTb += tbNow() - t0;  // (the session log's "game thread busy")
        // (diagnosis) MGSTT_IDLE_LOG=<ms>: the game idle for that long without a break of more than 20 ms of work -
        // where it idles and the events it waits for (their ids, due in ms from now)
        static const u32 idleLogMs = [] {
            const char* e = rt::envGet("MGSTT_IDLE_LOG");
            return e && *e ? u32(atoi(e)) : 0u;
        }();
        if (idleLogMs) {
            static u64 spanStart = 0, lastIdle = 0;
            static bool told = false;
            const u64 now = tbNow(), ms = kTbClock / 1000;
            if (!spanStart || now - lastIdle > 20 * ms) spanStart = t0, told = false;
            lastIdle = now;
            if (!told && now - spanStart > u64(idleLogMs) * ms) {
                told = true;
                std::string due;
                {
                    std::lock_guard lk(s_mu);
                    for (int i = 0; i < EV_COUNT; i++)
                        if (s_due[i]) {
                            char b[40];
                            snprintf(b, sizeof b, " ev%d:%+.1f", i, (double(s64(s_due[i] - now))) / double(ms));
                            due += b;
                        }
                }
                logf("idle", "the game idle %llu ms at pc %08X lr %08X; events due:%s",
                     (unsigned long long)((now - spanStart) / ms), pc, c.lr, due.c_str());
            }
        }
    }
    poll(c, pc);
}

void runDueEvents() {
    const u64 now = tbNow();
    for (int id = 0; id < EV_COUNT; id++) {
        bool fire = false;
        {
            std::lock_guard lk(s_mu);
            if (s_due[id] && s_due[id] <= now) {
                s_due[id] = 0;
                recomputeEarliest();
                fire = true;
            }
        }
        if (fire && g_eventHandlers[id]) g_eventHandlers[id]();
    }
}

// --- decrementer ----------------------------------------------------------------------
static void onDec() {
    s_decPending = true;
    g_irqLine |= 2;
    wakeGuest();
}

void decWrite(u32 v) {
    s_decBaseTb = tbNow();
    s_decValue = v;
    if (!g_eventHandlers[EV_DEC]) g_eventHandlers[EV_DEC] = onDec;
    if (v & 0x80000000u) onDec();
    else schedule(EV_DEC, s_decBaseTb + v + 1);
}

u32 decRead() { return s_decValue - u32(tbNow() - s_decBaseTb); }
bool decPending() { return s_decPending; }
void decAck() {
    s_decPending = false;
    g_irqLine &= ~2u;
}

}  // namespace rt

// --- save states ----------------------------------------------------------------------------
#include "savestate.h"
namespace rt {
void eventsSaveState(state::Writer& w) {
    w.section("EVNT");
    {
        std::lock_guard lk(s_mu);
        w.pod(s_due);
    }
    w.pod(s_decBaseTb);
    w.pod(s_decValue);
    w.pod(s_decPending);
}

void eventsTimeShift(s64 d) {
    if (s_decBaseTb) s_decBaseTb = u64(s64(s_decBaseTb) + d);
    {
        std::lock_guard lk(s_mu);
        for (u64& due : s_due)
            if (due) due = u64(s64(due) + d);
        recomputeEarliest();
    }
    wakeTimer();
}

void eventsLoadState(state::Reader& r) {
    r.section("EVNT");
    u64 due[EV_COUNT];
    r.pod(due);
    r.pod(s_decBaseTb);
    r.pod(s_decValue);
    r.pod(s_decPending);
    s_decBaseTb = r.time(s_decBaseTb);
    {
        std::lock_guard lk(s_mu);
        for (int i = 0; i < EV_COUNT; i++) s_due[i] = r.time(due[i]);
        recomputeEarliest();
    }
    wakeTimer();
    if (!g_eventHandlers[EV_DEC]) g_eventHandlers[EV_DEC] = onDec;
    if (s_decPending) g_irqLine |= 2;
    else g_irqLine &= ~2u;
    g_irqPending = 1;
}
}  // namespace rt
