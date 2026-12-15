/* Optional real-time Codec infrastructure. Native binding must explicitly
 * attest both script and per-voice pause support before this can own a call.
 * Does not modify guest registers, clocks, original Codec mode or mixed audio. */
#ifndef MGS_REALTIME_CODEC_H
#define MGS_REALTIME_CODEC_H
#include <stdint.h>
#include <stddef.h>
enum MgsRtCodecDanger {
    MGS_RTCODEC_ENEMY_VISIBLE = 1u,
    MGS_RTCODEC_ALERT = 2u,
    MGS_RTCODEC_EVASION = 4u,
    MGS_RTCODEC_CAUTION = 8u,
    MGS_RTCODEC_DAMAGE = 16u,
    MGS_RTCODEC_TRANSITION = 32u,
    MGS_RTCODEC_PAUSE_MENU = 64u,
    MGS_RTCODEC_GAME_OVER = 128u,
    MGS_RTCODEC_CONTEXT_UNKNOWN = 256u
};
enum MgsRtCodecState {
    MGS_RTCODEC_IDLE,
    MGS_RTCODEC_PLAY,
    MGS_RTCODEC_DANGER_HOLD,
    MGS_RTCODEC_SAFE_DELAY,
    MGS_RTCODEC_STALE
};
enum MgsRtCodecAction {
    MGS_RTCODEC_NO_ACTION = 0,
    MGS_RTCODEC_PAUSE_VOICE_SCRIPT = 1u,
    MGS_RTCODEC_RESUME_VOICE_SCRIPT = 2u,
    MGS_RTCODEC_SHOW_HUD = 4u,
    MGS_RTCODEC_HIDE_HUD = 8u,
    MGS_RTCODEC_RELEASE_TO_ORIGINAL = 16u
};
typedef struct MgsRtCodecIdentity {
    uint64_t generation, disc_epoch;
    uint32_t owner, voice_id, language;
} MgsRtCodecIdentity;
typedef struct MgsRtCodecSnapshot {
    MgsRtCodecIdentity identity;
    uint64_t sample_cursor; /* actually emitted source samples, not queued bytes */
    uint32_t text_cursor, cue_id, speaker, native_state;
    uint32_t sample_rate, channels;
} MgsRtCodecSnapshot;
typedef struct MgsRtCodecInput {
    MgsRtCodecSnapshot native;
    uint64_t monotonic_ns;
    uint32_t enabled, active, native_binding_qualified, pause_ack;
    uint32_t danger; /* observed native danger; unknown context holds as danger */
} MgsRtCodecInput;
typedef struct MgsRtCodecPolicy {
    MgsRtCodecSnapshot held;
    uint64_t last_ns, safe_since_ns;
    uint32_t state, owned, pause_acknowledged;
} MgsRtCodecPolicy;
typedef struct MgsRtCodecDecision {
    uint32_t actions, state;
    MgsRtCodecSnapshot checkpoint;
} MgsRtCodecDecision;
void mgs_rtcodec_reset(MgsRtCodecPolicy*);
MgsRtCodecDecision mgs_rtcodec_step(MgsRtCodecPolicy*, const MgsRtCodecInput*);
/* This is a per-Codec-voice PCM view, never the final stereo mix. The caller
 * retains the immutable block for this call. ADPCM decoding must be paused at
 * its original voice checkpoint while held; this function never decodes/seeks. */
typedef struct MgsRtCodecPcm {
    uint64_t cursor; /* source frame cursor; independent of output silence */
    uint32_t channels, sample_rate, paused;
} MgsRtCodecPcm;
int mgs_rtcodec_pcm_init(MgsRtCodecPcm*, unsigned channels, unsigned rate, uint64_t cursor);
void mgs_rtcodec_pcm_pause(MgsRtCodecPcm*, int paused);
/* Always zeroes the output first. Consumes only a contiguous source range
 * covering cursor, at most requested frames. Hold/missing data leaves cursor
 * unchanged. Returns frames consumed, never advances over absent data. */
size_t mgs_rtcodec_pcm_read(MgsRtCodecPcm*, const int16_t* block, uint64_t block_first, size_t block_frames,
                                int16_t* output, size_t requested_frames);
typedef struct MgsRtCodecRect {
    float x, y, w, h;
} MgsRtCodecRect;
typedef struct MgsRtCodecLayout {
    MgsRtCodecRect portrait, subtitle_safe;
} MgsRtCodecLayout;
/* Reference-derived normalized anchors, not a new font/portrait replacement.
 * Native cue texture, talking animation, subtitle text and speaker drive draw. */
int mgs_rtcodec_layout(float width, float height, MgsRtCodecLayout*);
#endif
