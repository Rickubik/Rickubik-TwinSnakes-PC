#include "realtime_codec_core.h"
#include <string.h>
#include <math.h>
#include <limits.h>
#define SAFE_DELAY_NS UINT64_C(500000000)
static int same_identity(const MgsRtCodecIdentity* a, const MgsRtCodecIdentity* b) {
    return a->generation == b->generation && a->disc_epoch == b->disc_epoch && a->owner == b->owner &&
           a->voice_id == b->voice_id && a->language == b->language;
}
static int valid_native(const MgsRtCodecSnapshot* s) {
    return s->identity.generation && s->identity.owner >= 0x80000000u && s->identity.owner < 0x81800000u &&
           !(s->identity.owner & 3u) && s->identity.voice_id && s->identity.language <= 7u &&
           (s->channels == 1 || s->channels == 2) && s->sample_rate >= 8000 && s->sample_rate <= 96000;
}
void mgs_rtcodec_reset(MgsRtCodecPolicy* s) {
    if (s) memset(s, 0, sizeof *s);
}
MgsRtCodecDecision mgs_rtcodec_step(MgsRtCodecPolicy* s, const MgsRtCodecInput* i) {
    MgsRtCodecDecision o;
    memset(&o, 0, sizeof o);
    if (!s || !i) return o;
    if (!i->enabled || !i->active || !i->native_binding_qualified || !valid_native(&i->native)) {
        if (s->owned) o.actions = MGS_RTCODEC_HIDE_HUD | MGS_RTCODEC_RELEASE_TO_ORIGINAL;
        o.checkpoint = s->held;
        mgs_rtcodec_reset(s);
        return o;
    }
    if (s->owned && (!same_identity(&s->held.identity, &i->native.identity) || i->monotonic_ns < s->last_ns)) {
        s->state = MGS_RTCODEC_STALE;
        o.actions = MGS_RTCODEC_HIDE_HUD | MGS_RTCODEC_RELEASE_TO_ORIGINAL;
        o.state = s->state;
        o.checkpoint = s->held;
        s->owned = 0;
        return o;
    }
    if (!s->owned) {
        s->owned = 1;
        s->state = MGS_RTCODEC_PLAY;
        s->held = i->native;
        o.actions = MGS_RTCODEC_SHOW_HUD;
    }
    s->last_ns = i->monotonic_ns;
    if (s->state == MGS_RTCODEC_PLAY) {
        s->held = i->native;
        if (i->danger) {
            s->state = MGS_RTCODEC_DANGER_HOLD;
            s->safe_since_ns = 0;
            s->pause_acknowledged = 0;
            o.actions = MGS_RTCODEC_PAUSE_VOICE_SCRIPT | MGS_RTCODEC_HIDE_HUD;
        }
    } else if (s->state == MGS_RTCODEC_DANGER_HOLD || s->state == MGS_RTCODEC_SAFE_DELAY) {
        if (s->pause_acknowledged && i->pause_ack &&
            (s->held.sample_cursor != i->native.sample_cursor || s->held.text_cursor != i->native.text_cursor ||
             s->held.cue_id != i->native.cue_id)) {
            s->state = MGS_RTCODEC_STALE;
            s->owned = 0;
            o.actions = MGS_RTCODEC_HIDE_HUD | MGS_RTCODEC_RELEASE_TO_ORIGINAL;
            o.state = s->state;
            o.checkpoint = s->held;
            return o;
        }
  /* ACK is issued only after the native script and the exact Codec voice
   * have both frozen. Its final emitted sample/text checkpoint is canonical. */
        if (!s->pause_acknowledged && i->pause_ack) {
            s->held = i->native;
            s->pause_acknowledged = 1;
        }
        if (!s->pause_acknowledged) o.actions |= MGS_RTCODEC_PAUSE_VOICE_SCRIPT;
        if (i->danger) {
            s->state = MGS_RTCODEC_DANGER_HOLD;
            s->safe_since_ns = 0;
        } else if (s->pause_acknowledged) {
            if (s->state != MGS_RTCODEC_SAFE_DELAY) {
                s->state = MGS_RTCODEC_SAFE_DELAY;
                s->safe_since_ns = i->monotonic_ns;
            } else if (i->monotonic_ns - s->safe_since_ns >= SAFE_DELAY_NS) {
                s->state = MGS_RTCODEC_PLAY;
                o.actions = MGS_RTCODEC_RESUME_VOICE_SCRIPT | MGS_RTCODEC_SHOW_HUD;
                s->safe_since_ns = 0;
            }
        }
    }
    o.state = s->state;
    o.checkpoint = s->held;
    return o;
}
int mgs_rtcodec_pcm_init(MgsRtCodecPcm* s, unsigned channels, unsigned rate, uint64_t cursor) {
    if (!s || (channels != 1 && channels != 2) || rate < 8000 || rate > 96000) return 0;
    *s = (MgsRtCodecPcm){cursor, channels, rate, 0};
    return 1;
}
void mgs_rtcodec_pcm_pause(MgsRtCodecPcm* s, int paused) {
    if (s) s->paused = paused != 0;
}
size_t mgs_rtcodec_pcm_read(MgsRtCodecPcm* s, const int16_t* block, uint64_t first, size_t frames, int16_t* out,
                                size_t requested) {
    if (!s || !out || (s->channels != 1 && s->channels != 2) || requested > SIZE_MAX / (sizeof *out * s->channels))
        return 0;
    memset(out, 0, requested * s->channels * sizeof *out);
    if (s->paused || !block || s->cursor < first || s->cursor - first >= frames) return 0;
    size_t at = (size_t)(s->cursor - first), n = frames - at;
    if (n > requested) n = requested;
    if (n > SIZE_MAX / (sizeof *out * s->channels) || at > SIZE_MAX / (sizeof *out * s->channels) ||
        s->cursor > UINT64_MAX - n)
        return 0;
    memcpy(out, block + at * s->channels, n * s->channels * sizeof *out);
    s->cursor += n;
    return n;
}
int mgs_rtcodec_layout(float w, float h, MgsRtCodecLayout* out) {
    if (!out || !isfinite(w) || !isfinite(h) || w < 320 || h < 180 || w > 16384 || h > 16384) return 0;
 /* Measured 640x360 reference: portrait 27..98 x198..286. Subtitle safe
  * region reserves the centre/bottom while gameplay remains visible. */
    out->portrait = (MgsRtCodecRect){w * (27.0f / 640), h * (198.0f / 360), w * (71.0f / 640), h * (88.0f / 360)};
    out->subtitle_safe = (MgsRtCodecRect){w * .20f, h * .81f, w * .60f, h * .13f};
    return 1;
}
