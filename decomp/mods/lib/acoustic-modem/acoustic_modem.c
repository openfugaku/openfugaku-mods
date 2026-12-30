/* Acoustic recipe modem receiver: 48 kHz stereo 16-FSK, four profiles in
 * parallel (SPEC section 5). See include/acoustic_modem.h for the interface
 * and README.md for the memory and CPU figures.
 *
 * Data flow, once per 128-sample block:
 *   samples -> three tone-set block correlators (twiddle table, absolute
 *   phase) -> complex window sums -> window energies E[j][k] (L + R) -> a ring
 *   that the preamble search and the frame decoders read;
 *   the preamble search scores every block position incrementally and locks
 *   per profile; a locked decoder replays the preamble's timing loop, then
 *   reads header and body symbols and hands them to Reed-Solomon and CRC.
 *
 * Stereo energy is always E_L + E_R, never (L + R) squared: the camera's two
 * microphones are out of phase.
 *
 * For the live page the receiver also reports a hint about the last attempt
 * (too quiet, too loud, incomplete, not a recipe), the frame length and the
 * frame's low-confidence range once a header is known, and an attempt that
 * fails returns to listening by itself so the page never has to restart it.
 * The live graph uses decoded tones and the ultrasonic correlators.
 */
#include <string.h>

#include "am_private.h"

const struct am_profile am_profiles[AM_PROFILE_COUNT] = {
    /* s, w, g, set, parity divisor, parity minimum */
    {14, 10, 2, AM_SET_ROBUST, 4, 8}, /* robust */
    {6, 4, 1, AM_SET_FAST, 8, 6},     /* fast */
    {6, 4, 1, AM_SET_ULTRA, 6, 8},    /* ultra */
    {14, 10, 2, AM_SET_ULTRA, 6, 8},  /* ultra-robust */
};

const uint8_t am_preamble[AM_PREAMBLE_SYMBOLS] = {
    2, 8, 9, 12, 4, 14, 10, 15, 13, 7, 6, 3, 11, 1, 5, 0,
};

/* Bins per tone for each tone set (SPEC 1.2: tone0_bin and tone_step). */
static const uint8_t am_set_bins[AM_SETS][AM_TONES] = {
    {10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25},
    {8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30, 32, 34, 36, 38},
    {94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109},
};

/* Energy history and partial sync scores both span a preamble (90 or
 * 210 blocks), with room for sync and timing. */
static const uint16_t am_history_mask[AM_PROFILE_COUNT] = {
    AM_RING - 1, AM_SHORT_RING - 1, AM_SHORT_RING - 1, AM_RING - 1,
};

static unsigned am_energy_slot(int pi, int block)
{
    static const uint16_t base[AM_PROFILE_COUNT] = {
        0, AM_RING, AM_RING + AM_SHORT_RING, AM_RING + 2 * AM_SHORT_RING,
    };
    return base[pi] + ((unsigned)block & am_history_mask[pi]);
}

#define AM_SYNC_THRESHOLD 0.45f
#define AM_GAIN_POS 0.3f
#define AM_GAIN_RATE 0.02f

typedef char am_receiver_fits[(sizeof(struct am_receiver) <= 96 * 1024) ? 1 : -1];

uint8_t am_body_nsym(const struct am_profile *p, unsigned body_bytes)
{
    unsigned n = (body_bytes + p->divisor - 1) / p->divisor;
    if (n < p->minimum) n = p->minimum;
    return (uint8_t)(n + (n & 1));
}

/* --- Arithmetic helpers (no libm in the library) ----------------------- */

/* cos and sin of 2*pi*i/256, single precision: reduce to the nearest quarter
 * turn, then two short polynomials. No libm and no double in the library. */
static void am_sincos8(int i, float *sin_out, float *cos_out)
{
    const float pi = 3.14159265f;
    int q = (i + 32) >> 6;    /* nearest multiple of a quarter turn */
    float y = (float)(i - q * 64) * (pi / 128.0f); /* |y| <= pi/4 */
    float y2 = y * y;
    float s = y * (1.0f - y2 / 6.0f * (1.0f - y2 / 20.0f * (1.0f - y2 / 42.0f)));
    float c = 1.0f - y2 / 2.0f * (1.0f - y2 / 12.0f * (1.0f - y2 / 30.0f * (1.0f - y2 / 56.0f)));
    switch (q & 3) {
    case 0: *sin_out = s; *cos_out = c; break;
    case 1: *sin_out = c; *cos_out = -s; break;
    case 2: *sin_out = -s; *cos_out = -c; break;
    default: *sin_out = -c; *cos_out = s; break;
    }
}

static float am_log10(float x)
{
    /* 10*log10(x) source for the level meter: exponent from the float bits,
     * mantissa by the ln(1 + t) series on t in [-0.3, 0.42]. */
    union {
        float f;
        uint32_t u;
    } v;
    int e;
    float m, t, ln;
    if (!(x > 1e-30f)) return -96.0f;
    v.f = x;
    e = (int)(v.u >> 23) - 127;
    v.u = (v.u & 0x007fffffu) | 0x3f800000u;
    m = v.f; /* [1, 2) */
    if (m > 1.41421356f) {
        m *= 0.5f;
        e += 1;
    }
    t = m - 1.0f;
    ln = t * (1.0f - t * (0.5f - t * (0.33333333f - t * (0.25f - t * (0.2f - t * 0.16666667f)))));
    return (float)e * 0.301029996f + ln * 0.434294482f;
}

static int am_round_half_even(float x)
{
    int i = (int)x;
    float f = x - (float)i;
    if (f > 0.5f) return i + 1;
    if (f < 0.5f) return i;
    return (i & 1) ? i + 1 : i;
}

/* --- Hints (DESIGN-RECEIVE-UI) ------------------------------------------ */

static void am_raise(struct am_receiver *r, enum am_hint hint)
{
    r->hint = hint;
    r->hint_frames = r->total_frames;
}

/* A hint about the input (level, clipping) rather than about a frame: it
 * does not replace a frame report that is still fresh, so the end of a
 * failed frame (whose remaining symbols look like a weak preamble) cannot
 * talk over the report it just produced. */
static void am_raise_weak(struct am_receiver *r, enum am_hint hint)
{
    if (r->hint != AM_HINT_NONE && r->hint != hint &&
        (r->total_frames - r->hint_frames) / AM_FRAMES_PER_MS < AM_HINT_HOLD_MS)
        return;
    am_raise(r, hint);
}

/* --- State -------------------------------------------------------------- */

static void am_reset(struct am_receiver *r)
{
    memset(r->cir_re, 0, sizeof r->cir_re);
    memset(r->cir_im, 0, sizeof r->cir_im);
    memset(r->win_re, 0, sizeof r->win_re);
    memset(r->win_im, 0, sizeof r->win_im);
    memset(r->energy, 0, sizeof r->energy);
    memset(r->score, 0, sizeof r->score);
    memset(r->pending, 0, sizeof r->pending);
    memset(r->sync, 0, sizeof r->sync);
    memset(r->dec, 0, sizeof r->dec);
    memset(r->phase, 0, sizeof r->phase);
    r->sample = 0;
    r->blocks = 0;
    r->state = AM_LISTENING;
    r->profile = -1;
    r->progress = 0;
    r->corrected = 0;
    r->power = 0.0f;
    r->payload_len = 0;
}

/* am_restart: a fresh listening start. The hint, the level meter and the
 * clip history belong to the input, not to the attempt, and are cleared too
 * because the caller is starting over deliberately. */
static void am_clear(struct am_receiver *r)
{
    am_reset(r);
    r->level = 0.0f;
    memset(r->graph_band_peak, 0, sizeof r->graph_band_peak);
    r->clip_block = 0;
    memset(r->clip, 0, sizeof r->clip);
    r->hint = AM_HINT_NONE;
    r->hint_frames = 0;
    r->total_frames = 0;
    r->frame_ms = 0;
    r->weak_from = -1;
    r->weak_to = -1;
}

void am_init(struct am_receiver *r)
{
    int i;
    if (!r) return;
    memset(r, 0, sizeof *r);
    for (i = 0; i < 256; i++) {
        float s, c;
        am_sincos8(i, &s, &c);
        r->tw_re[i] = c;
        r->tw_im[i] = -s;
    }
    am_gf_init(&r->gf);
    am_set_profiles(r, (1u << AM_PROFILE_COUNT) - 1u);
}

void am_set_profiles(struct am_receiver *r, unsigned mask)
{
    if (!r) return;
    r->profile_mask = mask & ((1u << AM_PROFILE_COUNT) - 1u);
    r->set_mask = 0;
    for (unsigned i = 0; i < AM_PROFILE_COUNT; ++i)
        if (r->profile_mask & (1u << i))
            r->set_mask |= 1u << am_profiles[i].set;
    am_clear(r);
}

void am_restart(struct am_receiver *r)
{
    if (r) am_clear(r);
}

unsigned am_receiver_size(void) { return (unsigned)sizeof(struct am_receiver); }

/* --- Report ------------------------------------------------------------- */

static void am_update(struct am_receiver *r)
{
    int i, receiving = -1, syncing = -1, failed = -1;

    for (i = 0; i < AM_PROFILE_COUNT; i++) {
        const struct am_decoder *d = &r->dec[i];
        if (d->stage == AM_STAGE_DONE) {
            r->state = AM_DONE;
            r->profile = i;
            r->corrected = d->corrected;
            r->progress = 1000;
            return;
        }
        if (d->stage == AM_STAGE_BODY && receiving < 0) receiving = i;
        if ((d->stage == AM_STAGE_TRAIN || d->stage == AM_STAGE_HEADER) && syncing < 0) syncing = i;
        if (d->stage == AM_STAGE_FAILED && failed < 0) failed = i;
    }
    if (receiving >= 0) {
        const struct am_decoder *d = &r->dec[receiving];
        unsigned total = AM_PREAMBLE_SYMBOLS + AM_HEADER_SYMBOLS +
                         2u * (d->body_bytes + d->nsym_body);
        unsigned done = AM_PREAMBLE_SYMBOLS + AM_HEADER_SYMBOLS + d->nsym_read;
        r->state = AM_RECEIVING;
        r->profile = receiving;
        r->progress = (int)(done * 1000u / total);
    } else if (syncing >= 0) {
        r->state = AM_SYNC;
        r->profile = syncing;
        r->progress = 0;
    } else if (failed >= 0) {
        r->state = AM_FAILED;
        r->profile = failed;
        r->progress = 0;
    } else {
        r->state = AM_LISTENING;
        r->profile = -1;
        r->progress = 0;
    }
}

/* --- Front end ---------------------------------------------------------- */

static void am_samples(struct am_receiver *r, const int16_t *stereo, unsigned frames)
{
    unsigned i;
    for (i = 0; i < frames; i++) {
        int16_t l = stereo[2 * i];
        int16_t q = stereo[2 * i + 1];
        float lf = (float)l * (1.0f / 32768.0f);
        float qf = (float)q * (1.0f / 32768.0f);
        r->block_l[r->sample + i] = lf;
        r->block_r[r->sample + i] = qf;
        r->power += lf * lf + qf * qf;
        if (l >= 32767 || l <= -32768) r->clip_block++;
        if (q >= 32767 || q <= -32768) r->clip_block++;
    }
    r->total_frames += frames;
}

/* Clip count of the last 50 ms, for TOO_LOUD. A block of a signal at the
 * clip limit fills 0.5 % of the window, so a single click cannot raise it. */
static void am_check_loud(struct am_receiver *r, uint32_t b)
{
    unsigned i, clipped = 0, samples = (unsigned)AM_CLIP_BLOCKS * AM_BLOCK * 2u;

    r->clip[b & AM_CLIP_RING_MASK] = r->clip_block;
    r->clip_block = 0;
    if (b + 1u < AM_CLIP_BLOCKS) return; /* a whole window is required */
    for (i = 0; i < AM_CLIP_BLOCKS; i++) clipped += r->clip[(b - i) & AM_CLIP_RING_MASK];
    if (r->level < AM_LOUD_LEVEL) return; /* no signal, only stuck samples */
    if (clipped * AM_LOUD_FRACTION < samples) return;
    am_raise_weak(r, AM_HINT_TOO_LOUD); /* stays current while it clips */
}

/* One complex correlator per tone and channel over the block. Each tone keeps
 * its four sums in registers; the twiddle index walks by the tone's bin, so
 * one 256-entry table serves every tone. */
static void am_correlate(struct am_receiver *r, unsigned slot)
{
    int s, t;
    for (s = 0; s < AM_SETS; s++) {
        if (!(r->set_mask & (1u << s))) continue;
        const uint8_t *bins = am_set_bins[s];
        for (t = 0; t < AM_TONES; t++) {
            unsigned bin = bins[t];
            unsigned idx = r->phase[s][t];
            const float *l = r->block_l;
            const float *q = r->block_r;
            float lr = 0.0f, li = 0.0f, rr = 0.0f, ri = 0.0f;
            unsigned n;
            for (n = 0; n < AM_BLOCK; n++) {
                float cr = r->tw_re[idx];
                float ci = r->tw_im[idx];
                lr += l[n] * cr;
                li += l[n] * ci;
                rr += q[n] * cr;
                ri += q[n] * ci;
                idx = (idx + bin) & 255u;
            }
            r->phase[s][t] = (uint16_t)idx;
            r->cir_re[slot][s][0][t] = lr;
            r->cir_im[slot][s][0][t] = li;
            r->cir_re[slot][s][1][t] = rr;
            r->cir_im[slot][s][1][t] = ri;
        }
    }
}

/* --- Sync search -------------------------------------------------------- */

static void am_fail(struct am_receiver *r, int pi)
{
    r->dec[pi].stage = AM_STAGE_FAILED;
    am_update(r);
}

/* Frame length in symbols: from the header's L once it decoded, and the
 * longest frame at the profile when it did not (the weak range then reports
 * against the largest frame the attempt could have been). */
static unsigned am_frame_symbols(int pi, const struct am_decoder *d)
{
    const struct am_profile *p = &am_profiles[pi];

    if (d->body_bytes)
        return AM_PREAMBLE_SYMBOLS + AM_HEADER_SYMBOLS + 2u * (d->body_bytes + d->nsym_body);
    return AM_PREAMBLE_SYMBOLS + AM_HEADER_SYMBOLS +
           2u * (AM_MAX_PAYLOAD + 2u + am_body_nsym(p, AM_MAX_PAYLOAD + 2u));
}

/* Frame length in milliseconds, rounded (a symbol is s*128 frames; at
 * 48 kHz that is s*8/3 ms). */
static int am_frame_ms(int pi, const struct am_decoder *d)
{
    unsigned total = am_frame_symbols(pi, d);
    return (int)((total * (unsigned)am_profiles[pi].s * 8u + 1u) / 3u);
}

/* A frame that failed with weak symbols failed for lack of level, not for
 * damage: that is TOO_QUIET. Either way the weak range says where. */
static void am_frame_failed(struct am_receiver *r, int pi)
{
    struct am_decoder *d = &r->dec[pi];
    unsigned total = am_frame_symbols(pi, d);
    int weak = 0;

    if (d->margin_count)
        weak = ((float)d->margin_count / d->margin_inv_sum) < AM_QUIET_MARGIN;
    if (d->weak_first != 0xffff) {
        r->weak_from = (int)((uint32_t)d->weak_first * 1000u / total);
        r->weak_to = (int)(((uint32_t)d->weak_last * 1000u + total - 1u) / total);
    } else {
        r->weak_from = r->weak_to = -1;
    }
    am_raise(r, weak ? AM_HINT_TOO_QUIET : AM_HINT_INCOMPLETE);
}

static void am_equalise(struct am_receiver *r, int pi)
{
    struct am_decoder *d = &r->dec[pi];
    const struct am_profile *p = &am_profiles[pi];
    float peak = 0.0f, sum = 0.0f, floor_gain, mean;
    int i;

    for (i = 0; i < AM_PREAMBLE_SYMBOLS; i++) {
        int tone = am_preamble[i];
        int w = d->origin + i * p->s;
        float e = r->energy[am_energy_slot(pi, w)][tone];
        d->gain[tone] = e;
        if (e > peak) peak = e;
    }
    floor_gain = 1e-3f * peak;
    for (i = 0; i < AM_TONES; i++) {
        if (d->gain[i] < floor_gain) d->gain[i] = floor_gain;
        sum += d->gain[i];
    }
    mean = sum / (float)AM_TONES;
    for (i = 0; i < AM_TONES; i++) d->gain[i] = mean / d->gain[i];
}

static void am_lock(struct am_receiver *r, int pi, int j)
{
    struct am_decoder *d = &r->dec[pi];
    const struct am_profile *p = &am_profiles[pi];
    struct am_sync *sy = &r->sync[pi];
    int k;

    d->stage = AM_STAGE_TRAIN;
    d->last_tone = -1;
    d->tone_confidence = 0;
    memset(d->tone_votes, 0, sizeof d->tone_votes);
    d->profile = (uint8_t)pi;
    d->sym = 0;
    d->origin = j;
    d->pos = (float)j;
    d->rate = (float)p->s;
    d->nsym_read = 0;
    d->body_bytes = 0;
    d->nsym_body = 0;
    d->corrected = 0;
    d->frame_sym = 0;
    d->weak_first = 0xffff;
    d->weak_last = 0;
    d->margin_count = 0;
    d->margin_inv_sum = 0.0f;
    for (k = 0; k < AM_TONES; k++) d->gain[k] = 1.0f;
    sy->locked = 1;
    sy->open = 0;
    /* A preamble is arriving: whatever the last attempt reported is done,
     * and the frame's own length and weak range replace it. */
    r->hint = AM_HINT_NONE;
    r->frame_ms = 0;
    r->weak_from = r->weak_to = -1;
    am_update(r);
}

static void am_score(struct am_receiver *r, int pi, int j, float value)
{
    struct am_sync *sy = &r->sync[pi];
    int k, first;
    r->score[pi][j & AM_SCORE_MASK] = value;
    if (value >= AM_SYNC_THRESHOLD) {
        sy->quiet_open = 0;
        sy->quiet_below = 0;
        if (!sy->open) {
            sy->open = 1;
            sy->start = j;
            sy->best = j;
            sy->best_score = value;
        } else if (value > sy->best_score) {
            sy->best = j;
            sy->best_score = value;
        }
        sy->end = j;
        sy->below = 0;
        return;
    }
    if (!sy->open) {
        /* Below the lock threshold: a preamble too weak to lock is still a
         * preamble. Track its event separately, and report it once it is
         * over, so one sound gives one hint. */
        if (value >= AM_SCORE_QUIET) {
            if (!sy->quiet_open) {
                sy->quiet_open = 1;
                sy->quiet_best = value;
            } else if (value > sy->quiet_best) {
                sy->quiet_best = value;
            }
            sy->quiet_below = 0;
        } else if (sy->quiet_open && ++sy->quiet_below >= 2) {
            /* Only while nothing is being received: a mismatched profile of
             * a frame that another profile is decoding is not a level
             * problem. */
            if (r->state == AM_LISTENING) am_raise_weak(r, AM_HINT_TOO_QUIET);
            sy->quiet_open = 0;
            sy->quiet_below = 0;
        }
        return;
    }
    if (++sy->below < 2) return;

    /* The event is over: the reference takes the first maximum. Inside the
     * flat top of the score the first position within 0.02 of the peak is the
     * preamble's start block. */
    first = sy->start;
    if (sy->end - first > AM_SCORE_RING - 3) first = sy->end - (AM_SCORE_RING - 3);
    for (k = first; k <= sy->end; k++) {
        float v = r->score[pi][k & AM_SCORE_MASK];
        if (v >= AM_SYNC_THRESHOLD && v >= sy->best_score - 0.02f) {
            am_lock(r, pi, k);
            return;
        }
    }
    sy->open = 0;
    sy->below = 0;
}

static void am_sync_block(struct am_receiver *r, int pi, int b, const float *energy, float total)
{
    const struct am_profile *p = &am_profiles[pi];
    uint16_t mask = am_history_mask[pi];
    float scale = (1.0f / (total + 1e-30f)) * (1.0f / 16.0f);

    if (r->dec[pi].stage != AM_STAGE_OFF) return;
    for (int i = 0; i < AM_PREAMBLE_SYMBOLS; i++) {
        int target = b - i * p->s;
        if (target < 0) break;
        float value = energy[am_preamble[i]] * scale;
        float *slot = &r->pending[pi][target & mask];
        if (i == 0) *slot = value;
        else *slot += value;
        if (i == AM_PREAMBLE_SYMBOLS - 1) am_score(r, pi, target, *slot);
    }
}

/* --- Frame decoder ------------------------------------------------------ */

static float am_dec_e(const struct am_receiver *r, const struct am_decoder *d, int block, int tone)
{
    return r->energy[am_energy_slot(d->profile, block)][tone] * d->gain[tone];
}

static void am_body(struct am_receiver *r, int pi)
{
    struct am_decoder *d = &r->dec[pi];
    unsigned nbytes = (unsigned)d->body_bytes + d->nsym_body;
    unsigned plen = (unsigned)d->body_bytes - 2;
    unsigned i;
    int corrected = 0;
    uint16_t crc;

    for (i = 0; i < nbytes; i++)
        d->code[i] = (uint8_t)((d->syms[2 * i] << 4) | d->syms[2 * i + 1]);
    if (am_rs_decode(&r->gf, d->code, (int)nbytes, d->nsym_body, &corrected) != 0) {
        am_frame_failed(r, pi);
        am_fail(r, pi);
        return;
    }
    crc = (uint16_t)(((uint16_t)d->code[plen] << 8) | d->code[plen + 1]);
    if (crc != am_crc16(d->code, plen)) {
        am_frame_failed(r, pi);
        am_fail(r, pi);
        return;
    }
    if (d->code[0] == AM_PAYLOAD_COMPACT) {
        /* Readers take TLV: expand the compact payload here, once. */
        uint8_t tlv[AM_MAX_PAYLOAD];
        const int n = am_compact_expand(d->code, plen, tlv, sizeof tlv);
        if (n > 0) {
            memcpy(d->code, tlv, (unsigned)n);
            plen = (unsigned)n;
        }
    }
    if (d->code[0] != AM_PAYLOAD_SHARE && am_tlv_valid(d->code, plen) != 0) {
        /* A whole frame, but its payload is not a recipe: report it with the
         * payload's arrival, not as damage. The caller shows "not a recipe"
         * and restarts, which it does after any frame. */
        am_raise(r, AM_HINT_NOT_RECIPE);
    } else {
        r->hint = AM_HINT_NONE; /* the recipe arrived: no complaint stands */
    }
    d->corrected += corrected;
    memcpy(r->payload, d->code, plen);
    r->payload_len = (uint16_t)plen;
    d->stage = AM_STAGE_DONE;
    am_update(r);
}

static void am_symbol(struct am_receiver *r, int pi, int tone)
{
    struct am_decoder *d = &r->dec[pi];
    const struct am_profile *p = &am_profiles[pi];

    switch (d->stage) {
    case AM_STAGE_TRAIN:
        if (++d->sym >= AM_PREAMBLE_SYMBOLS) {
            am_equalise(r, pi);
            d->stage = AM_STAGE_HEADER;
            d->sym = 0;
            d->nsym_read = 0;
        }
        break;
    case AM_STAGE_HEADER:
        d->syms[d->nsym_read++] = (uint8_t)tone;
        if (d->nsym_read == AM_HEADER_SYMBOLS) {
            int i, corrected = 0;
            for (i = 0; i < 6; i++)
                d->code[i] = (uint8_t)((d->syms[2 * i] << 4) | d->syms[2 * i + 1]);
            if (am_rs_decode(&r->gf, d->code, 6, AM_HEADER_NSYM, &corrected) != 0) {
                am_frame_failed(r, pi);
                am_fail(r, pi);
                return;
            }
            if (d->code[0] != 1) {
                /* A verified header of another format version. */
                am_raise(r, AM_HINT_NOT_RECIPE);
                am_fail(r, pi);
                return;
            }
            if (d->code[1] < 1 || d->code[1] > AM_MAX_PAYLOAD) {
                am_frame_failed(r, pi);
                am_fail(r, pi);
                return;
            }
            d->corrected += corrected;
            d->body_bytes = (uint16_t)(d->code[1] + 2);
            d->nsym_body = am_body_nsym(p, d->body_bytes);
            r->frame_ms = am_frame_ms(pi, d);
            d->stage = AM_STAGE_BODY;
            d->sym = 0;
            d->nsym_read = 0;
            am_update(r);
        }
        break;
    case AM_STAGE_BODY:
        d->syms[d->nsym_read++] = (uint8_t)tone;
        if (d->nsym_read == 2u * (d->body_bytes + d->nsym_body)) {
            am_body(r, pi);
            return;
        }
        am_update(r);
        break;
    default:
        break;
    }
}

/* One symbol's confidence: the decided tone's energy over the second best,
 * both after per-tone equalisation. Silence gives 1.0, a clean symbol tens. */
static void am_note_margin(struct am_decoder *d, float best, float second)
{
    float margin = (best + 1e-30f) / (second + 1e-30f);

    if (margin < AM_WEAK_MARGIN) {
        if (d->weak_first == 0xffff) d->weak_first = d->frame_sym;
        d->weak_last = d->frame_sym;
    }
    d->margin_inv_sum += 1.0f / margin;
    d->margin_count++;
    d->frame_sym++;
}

static void am_dec_run(struct am_receiver *r, int pi)
{
    struct am_decoder *d = &r->dec[pi];
    const struct am_profile *p = &am_profiles[pi];
    int reach = (int)p->g + 1;
    float slope = 2.0f / (float)(p->w - 1);

    for (;;) {
        int w, tone, k;
        float early, late, delta;

        if (d->stage < AM_STAGE_TRAIN || d->stage > AM_STAGE_BODY) return;
        w = am_round_half_even(d->pos);
        if (w - reach < 0) {
            am_fail(r, pi);
            return;
        }
        if (w + reach > (int)r->blocks - p->w) return; /* wait for more audio */
        {
            float best = am_dec_e(r, d, w, 0);
            float second = 0.0f;
            int best_k = 0;
            for (k = 1; k < AM_TONES; k++) {
                float v = am_dec_e(r, d, w, k);
                if (v > best) {
                    second = best;
                    best = v;
                    best_k = k;
                } else if (v > second) {
                    second = v;
                }
            }
            tone = d->stage == AM_STAGE_TRAIN ? am_preamble[d->sym] : best_k;
            d->last_tone = (int8_t)best_k;
            d->tone_confidence = (uint8_t)(255.0f * ((best - second) / (best + 1e-30f)));
            if (d->tone_confidence >= 64 && d->tone_votes[best_k] < UINT16_MAX)
                ++d->tone_votes[best_k];
            am_note_margin(d, best, second);
        }
        early = am_dec_e(r, d, w - reach, tone);
        late = am_dec_e(r, d, w + reach, tone);
        delta = (late - early) / (late + early + 1e-30f) / slope;
        if (delta > 2.0f) delta = 2.0f;
        else if (delta < -2.0f) delta = -2.0f;
        d->pos += d->rate + AM_GAIN_POS * delta;
        d->rate += AM_GAIN_RATE * delta;
        am_symbol(r, pi, tone);
        if (d->stage == AM_STAGE_FAILED || d->stage == AM_STAGE_DONE) return;
    }
}

/* --- Block boundary ------------------------------------------------------ */

static void am_finish_block(struct am_receiver *r)
{
    uint32_t b = r->blocks++;
    int c, t;
    unsigned slot = b % AM_MAX_W;

    am_correlate(r, slot);
    {
        float p = r->power * (1.0f / (2.0f * AM_BLOCK));
        r->power = 0.0f;
        if (p > r->level) r->level = p;
        else r->level *= 0.99f;
    }
    am_check_loud(r, b);
    for (int pi = 0; pi < AM_PROFILE_COUNT; ++pi) {
        if (!(r->profile_mask & (1u << pi))) continue;
        const struct am_profile *p = &am_profiles[pi];
        /* Compute energy with the last w blocks, then retire the oldest.
         * Both ultrasonic profiles read the same block correlations. */
        unsigned leaving = (slot + AM_MAX_W - p->w + 1) % AM_MAX_W;
        int j = (int)b - p->w + 1;
        float *energy = r->energy[am_energy_slot(pi, j)];
        float total = 0.0f;

        for (t = 0; t < AM_TONES; ++t) {
            float e = 0.0f;
            for (c = 0; c < 2; ++c) {
                float re = r->win_re[pi][c][t] + r->cir_re[slot][p->set][c][t];
                float im = r->win_im[pi][c][t] + r->cir_im[slot][p->set][c][t];
                r->win_re[pi][c][t] = re;
                r->win_im[pi][c][t] = im;
                if (j >= 0) {
                    e += re * re + im * im;
                    r->win_re[pi][c][t] -= r->cir_re[leaving][p->set][c][t];
                    r->win_im[pi][c][t] -= r->cir_im[leaving][p->set][c][t];
                }
            }
            if (j >= 0) {
                energy[t] = e;
                total += e;
            }
        }
        if (j < 0) continue;
        if (p->set == AM_SET_ULTRA) {
            /* Normalize the two-channel bin energy to stereo full scale. */
            float length = AM_BLOCK * (float)p->w;
            float power = total * 2.0f / (length * length);
            float *peak = &r->graph_band_peak[pi - AM_PROFILE_ULTRA];
            if (power > *peak) *peak = power;
        }
        am_sync_block(r, pi, j, energy, total);
    }
    for (int pi = 0; pi < AM_PROFILE_COUNT; ++pi)
        if (r->dec[pi].stage >= AM_STAGE_TRAIN && r->dec[pi].stage <= AM_STAGE_BODY) am_dec_run(r, pi);
    /* A failed attempt does not hold the receiver: the hint and the frame it
     * describes stay readable, everything else starts over at AM_LISTENING. */
    if (r->state == AM_FAILED) am_reset(r);
}

/* --- Interface ---------------------------------------------------------- */

void am_feed(struct am_receiver *r, const int16_t *stereo, unsigned frames)
{
    if (!r || !stereo) return;
    while (frames) {
        unsigned room = (unsigned)(AM_BLOCK - r->sample);
        unsigned take = frames < room ? frames : room;
        am_samples(r, stereo, take);
        stereo += 2 * take;
        frames -= take;
        r->sample = (uint16_t)(r->sample + take);
        if (r->sample == AM_BLOCK) {
            r->sample = 0;
            am_finish_block(r);
            if (r->state == AM_DONE) return;
        }
    }
}

int am_last_tone(const struct am_receiver *r, uint8_t *confidence)
{
    const struct am_decoder *d = r && r->profile >= 0 ? &r->dec[r->profile] : NULL;
    if (confidence) *confidence = d ? d->tone_confidence : 0;
    return d ? d->last_tone : -1;
}

int am_take_graph(struct am_receiver *r, uint8_t *band_height)
{
    int tone = -1;
    unsigned votes = 0;
    /* The long window rejects audible leakage while no ultrasonic frame
     * is locked. Use the short window if it is the only one enabled. */
    int profile = r->profile;
    if (profile < AM_PROFILE_ULTRA)
        profile = (r->profile_mask & (1u << AM_PROFILE_ULTRA_ROBUST)) ?
                  AM_PROFILE_ULTRA_ROBUST : AM_PROFILE_ULTRA;
    float peak = r->graph_band_peak[profile - AM_PROFILE_ULTRA];
    float height = (10.0f * am_log10(peak) + 60.0f) * (51.0f / 60.0f);
    if (height < 0.0f) height = 0.0f;
    if (height > 51.0f) height = 51.0f;
    *band_height = (uint8_t)(height + 0.5f);
    memset(r->graph_band_peak, 0, sizeof r->graph_band_peak);
    const struct am_decoder *d = r->profile >= 0 ? &r->dec[r->profile] : NULL;
    /* Sliding-window rounding can leave a relative winner in silence. */
    if (d && (d->profile < AM_PROFILE_ULTRA || *band_height)) {
        for (int i = 0; i < AM_TONES; ++i) {
            if (d->tone_votes[i] > votes ||
                (votes && d->tone_votes[i] == votes && i == d->last_tone)) {
                tone = i;
                votes = d->tone_votes[i];
            }
        }
    }
    for (int i = 0; i < AM_PROFILE_COUNT; ++i)
        memset(r->dec[i].tone_votes, 0, sizeof r->dec[i].tone_votes);
    return tone;
}

void am_status(const struct am_receiver *r, struct am_status *s)
{
    float db;
    unsigned age = 0;

    if (!r || !s) return;
    s->state = r->state;
    s->progress = r->progress;
    s->profile = r->profile;
    s->corrected = r->corrected;
    db = 10.0f * am_log10(r->level);
    if (db > 0.0f) db = 0.0f;
    else if (db < -96.0f) db = -96.0f;
    s->level_db = (int)db;

    s->frame_ms = r->frame_ms;
    s->weak_from = r->weak_from;
    s->weak_to = r->weak_to;
    if (r->hint != AM_HINT_NONE) age = (r->total_frames - r->hint_frames) / AM_FRAMES_PER_MS;
    if (r->hint != AM_HINT_NONE && age < AM_HINT_HOLD_MS) {
        s->hint = r->hint;
        s->hint_age_ms = age;
    } else {
        s->hint = AM_HINT_NONE;
        s->hint_age_ms = 0;
    }
}

/* One bar: peak in 0..32768 mapped over -60..0 dBFS to 0..255, rounded. */
static uint8_t am_bar_level(int peak)
{
    float db;

    if (peak <= 0) return 0;
    db = 20.0f * am_log10((float)peak * (1.0f / 32768.0f));
    db = 255.0f * (db + 60.0f) * (1.0f / 60.0f);
    if (db >= 255.0f) return 255;
    if (db <= 0.0f) return 0;
    return (uint8_t)(db + 0.5f);
}

unsigned am_envelope(const int16_t *stereo, unsigned frames, uint8_t *bars, unsigned bar_count)
{
    unsigned n, i, at = 0, base, extra;

    if (!stereo || !bars || !frames || !bar_count) return 0;
    n = frames < bar_count ? frames : bar_count;
    base = frames / n;
    extra = frames % n; /* the first `extra` bars take one frame more */
    for (i = 0; i < n; i++) {
        unsigned count = base + (i < extra ? 1u : 0u), f;
        int peak = 0;

        for (f = at; f < at + count; f++) {
            int l = stereo[2 * f], q = stereo[2 * f + 1];
            if (l < 0) l = -l; /* -32768 becomes 32768 in an int */
            if (q < 0) q = -q;
            if (l > peak) peak = l;
            if (q > peak) peak = q;
        }
        at += count;
        bars[i] = am_bar_level(peak);
    }
    return n;
}

int am_payload(const struct am_receiver *r, uint8_t *buf, unsigned cap)
{
    if (!r || !buf || r->state != AM_DONE) return -1;
    if (cap < r->payload_len) return -1;
    memcpy(buf, r->payload, r->payload_len);
    return (int)r->payload_len;
}
