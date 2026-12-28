#pragma once
// Snake on the loading bar (loading_scene.cpp). He carries the bar's front, so his feet and the bar are one movement: he
// runs, jogs slower, or plants his feet and aims until the load has gone on - he never runs on the spot. His run cycle
// goes by the ground he covers. The way he starts is his stop played backwards (out of the aim, into the stride of the
// same foot); he slows down over the stride before a stop.
#include <algorithm>
#include <cmath>

namespace rt::gfx {

struct LoadingPace {
    enum Clip { Aim, Start, Run, Stop };
    static constexpr float kFrame = 60.f / 1000.f;                       // (clip frames a millisecond)
    static constexpr float kCycle = 40.f / kFrame;                       // one run cycle: two strides
    static constexpr float kStrike[2] = {16.f / kFrame, 36.f / kFrame};  // his feet strike there; the stops begin there
    static constexpr float kStopLen = 12.f / kFrame, kPush = 2.f;        // the stop; what his weight moves as he starts

    // the scene (design units, milliseconds)
    float from = 0.f, to = 1.f, guard = 1.f;  // his place with the bar empty, with it full, behind the guard
    float speed = 0.06f;                      // his natural run
    float expect = 8000.f;                    // what the last loads took

    Clip clip = Aim;
    int foot = 0;            // the stride a stop or a start belongs to
    float x = 0.f, t = 0.f;  // where he is; how far into the clip (Run: into the cycle)
    int strikes = 0;         // the feet that struck in this update
    bool last = false;       // the load is done and he plants his feet behind the guard (from the foot strike on)

    float shown() const { return std::clamp((x - from) / (to - from), 0.f, 1.f); }
    int frame() const {
        const int k = int(t * kFrame);
        return clip == Run ? k % 40 : clip == Aim ? k % 100 : clip == Stop ? std::min(k, 11) : 11 - std::min(k, 11);
    }
    void begin(float at) { x = at, clip = Aim, t = 0.f; }

    // ms since the last one; ms since the load began; how much of it is done (0..1); done: on to the guard
    void update(float dt, float elapsed, float progress, bool done) {
        strikes = 0;
        const float half = speed * kCycle * 0.5f;                    // one stride
        const float limit = guard - 2.f * half;                      // he waits before it: two or three strides to the guard
        const float left = timeLeft(dt, elapsed, progress);
        const float need = std::max(0.f, limit - x) / left / speed;  // (of his run, to be there when it ends)
        const float load = from + (limit - from) * elapsed / (elapsed + left);  // where the load is on the bar
        const bool steady = need >= (clip == Run ? 0.45f : 0.60f);
        switch (clip) {
        case Aim:
            t += dt;
            if (last || (!done && (t < 600.f || x + kPush + half + skid(kSlow) > limit ||
                                   !(steady || load - x >= 2.f * half))))
                break;
            clip = Start, foot = 0, t = 0.f, m_x0 = x;
            break;
        case Start: {
            t += dt;
            const float e = std::min(1.f, t / kStopLen);
            x = m_x0 + kPush * e * e;
            if (e >= 1.f) clip = Run, t = kStrike[foot], m_v = 0.4f, m_last = false;
            break;
        }
        case Run: {
            const float want = done     ? std::clamp(1.1f + 0.03f * (guard - x) / half, 1.15f, 1.45f)  // (far away: a sprint)
                               : m_last ? kSlow
                               : steady ? std::clamp(need * 1.08f, 0.62f, 1.f)
                                        : 0.85f;
            m_v += std::clamp(want - m_v, -dt / 700.f, dt / 450.f);
            const float before = t, step = dt * m_v;
            t += step;
            x += step * speed * (done ? lastStrides(before, half) : 1.f);
            for (int f = 0; f < 2; ++f) {
                const float at = kStrike[f] + std::floor((t - kStrike[f]) / kCycle) * kCycle;
                if (at <= before) continue;
                ++strikes;
                if (done ? guard - x - skid(m_v) > half * 0.4f : !m_last) {
                    // (would the stride after the next one be too far? then the next is his last, and slower)
                    m_last = !done && (x + 2.f * half + skid(kSlow) > limit || (!steady && x + half >= load));
                    continue;
                }
                clip = Stop, foot = f, t = 0.f, m_x0 = x, last = done;
                m_slide = done ? guard - x : skid(m_v);
                break;
            }
            break;
        }
        case Stop: {
            t += dt;
            const float e = std::min(1.f, t / kStopLen);
            x = m_x0 + m_slide * (1.f - (1.f - e) * (1.f - e));
            if (done && !last && e < 1.f) {  // (the load ended meanwhile: on, from the same foot)
                clip = Start, t = kStopLen - t;
                m_x0 = x - kPush * (t / kStopLen) * (t / kStopLen);
            } else if (e >= 1.f) {
                clip = Aim, t = 0.f;
            }
            break;
        }
        }
    }

private:
    static constexpr float kSlow = 0.55f;                             // the stride out of a start, and into a stop
    float skid(float v) const { return v * speed * kStopLen * 0.5f; }  // (his speed eased to nothing over the stop)
    // What is left: at first by what the last loads took, then by this one's own progress
    float timeLeft(float dt, float elapsed, float progress) {
        progress = std::clamp(progress, 0.f, 1.f);
        if (progress > 0.f && m_seen < 0.f) m_seen = progress;
        if (m_seen >= 0.f && dt > 0.f) {
            constexpr float kTau = 1500.f;
            const float k = -std::expm1(-dt / kTau);
            m_rate += (std::max(0.f, progress - m_seen) / dt - m_rate) * k;
            m_weight += (1.f - m_weight) * k;
            m_seen = std::max(m_seen, progress);
            m_measured += dt;
        }
        const float byLast = elapsed < expect ? std::max(300.f, expect - elapsed) : std::max(300.f, 0.4f * elapsed);
        if (m_measured <= 0.f || m_weight <= 0.f) return byLast;
        const float rate = m_rate / m_weight;
        const float byThis = progress >= 1.f ? 300.f : rate > 1e-7f ? std::min((1.f - progress) / rate, 600000.f) : 600000.f;
        const float w = std::clamp((m_measured - 250.f) / 1000.f, 0.f, 1.f);
        return byLast + (byThis - byLast) * w;
    }
    // his last strides: a little longer or shorter, so that a foot strikes right behind the guard
    float lastStrides(float cycle, float half) const {
        float next = kCycle;
        for (const float s : kStrike) next = std::min(next, s + std::ceil((cycle + 0.01f - s) / kCycle) * kCycle - cycle);
        const float d1 = next * speed, away = guard - skid(1.f) - x;
        const float natural = d1 + std::max(0.f, std::round((away - d1) / half)) * half;
        return std::clamp(away / std::max(natural, 1.f), 0.6f, 1.5f);
    }
    float m_x0 = 0.f, m_slide = 0.f, m_v = 1.f;
    bool m_last = false;  // his next foot strike is the stop
    float m_seen = -1.f, m_rate = 0.f, m_weight = 0.f, m_measured = 0.f;
};

}  // namespace rt::gfx
