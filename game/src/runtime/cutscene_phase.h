/* Visual scheduling only. Never writes audio or guest clocks. The SDK sample
 * position is the authority; VI supplies the phase between quantized reads.
 * All outputs stay on the 5-tick lattice and within the native +/-6-tick
 * (20 ms) timing window. Missed VI fields are not invented render frames. */
#ifndef MGS_CUTSCENE_PHASE_H
#define MGS_CUTSCENE_PHASE_H
#include <stdint.h>
#include <string.h>
#define MGS_PHASE_WINDOW 32u
typedef struct {
    uint64_t field, origin;
    uint32_t x[32], y[32], count, next, started, failed, target, last_clock;
    int64_t sx, sy, sxx, sxy;
    uint64_t updates, holds, corrections, clamps, restarts;
} MgsCutscenePhase;
static inline void mgs_cutscene_phase_reset(MgsCutscenePhase* p) { memset(p, 0, sizeof *p); }
static inline int mgs_cutscene_phase_update(MgsCutscenePhase* p, uint64_t field, uint32_t clock300,
                                                uint32_t* target) {
    if (p->failed || clock300 > 15000000u) return 0;
    if (!p->started && !clock300) {
        *target = 0;
        return 1;
    }
    if (p->started && (field < p->field || clock300 < p->last_clock)) {
        p->failed = 1;
        return 0;
    }
    if (p->started && field == p->field) {
        int64_t d = (int64_t)p->target - clock300;
        if (d < -6 || d > 6) return 0;
        *target = p->target;
        return 1;
    }
    uint64_t delta = p->started ? field - p->field : 0;
    uint32_t previous = p->target;
    if (!p->started || delta > 8u || field - p->origin > 3000000u) {
        uint64_t restarts = p->restarts + !!p->started;
        mgs_cutscene_phase_reset(p);
        p->origin = field;
        p->started = 1;
        p->target = (clock300 / 5u) * 5u;
        p->restarts = restarts;
        delta = 0;
    }
    uint32_t x = (uint32_t)(field - p->origin), y = clock300;
    if (p->count == MGS_PHASE_WINDOW) {
        int64_t a = p->x[p->next], b = p->y[p->next];
        p->sx -= a;
        p->sy -= b;
        p->sxx -= a * a;
        p->sxy -= a * b;
    } else ++p->count;
    p->x[p->next] = x;
    p->y[p->next] = y;
    p->next = (p->next + 1u) % MGS_PHASE_WINDOW;
    p->sx += x;
    p->sy += y;
    p->sxx += (int64_t)x * x;
    p->sxy += (int64_t)x * y;
    int64_t n = p->count, variance = n * p->sxx - p->sx * p->sx;
    int64_t predicted = y;
    if (n >= 8 && variance > 0) {
        int64_t slope = n * p->sxy - p->sx * p->sy;
        int64_t numerator = p->sy * variance + slope * (n * x - p->sx);
        predicted = numerator / (n * variance);
    }
    int64_t selected = (int64_t)p->target + (int64_t)delta * 5;
    if (delta) {
        if (selected - predicted > 5) {
            selected -= 5;
            ++p->corrections;
        } else if (selected - predicted < -5) {
            selected += 5;
            ++p->corrections;
        }
    }
    int64_t lo = ((int64_t)y - 6 + 4) / 5 * 5, hi = ((int64_t)y + 6) / 5 * 5;
    if (lo < 0) lo = 0;
    if (selected < lo) {
        selected = lo;
        ++p->clamps;
    }
    if (selected > hi) {
        selected = hi;
        ++p->clamps;
    }
    /* A clock restart is refused above. Under valid forward time a hold
     * keeps the already-applied head; no old pose is replayed backwards. */
    if (delta && selected < previous) selected = previous;
    if (selected < 0 || selected > 15000000 || selected % 5 || selected - (int64_t)y < -6 || selected - (int64_t)y > 6)
        return 0;
    p->target = (uint32_t)selected;
    p->last_clock = clock300;
    p->field = field;
    ++p->updates;
    if (delta && p->target == previous) ++p->holds;
    *target = p->target;
    return 1;
}
#endif
