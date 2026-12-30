/* Song mode receiver (SONG.md): lead-melody pitch tracking, motif lock and
 * the four-candidate note code. */
#include <string.h>

#include "acoustic_song.h"
#include "acoustic_modem.h"


enum {
    DECIMATE = 4,      /* 48 kHz -> 12 kHz */
    HOP = 240,         /* 20 ms at 12 kHz; the window is two hops */
    BINS = 42,         /* MIDI 67 (G4) .. 108 (C8): fundamentals and 2nd harmonics */
    PITCHES = 30,      /* MIDI 67 .. 96 can be lead notes */
    LOW_MIDI = 67,
    HISTORY = 48,      /* hops of power kept for note decisions */
    EVENTS = 4,
    MAX_BITS = 2 * (AS_MAX_NOTES - 9),
};
#define HOP_S 0.02f
#define FLOOR 1e-6f    /* lead power floor, about -60 dBFS */
#define TAIL 0.2f      /* share of the pre-onset power a note must rise above */
#define NO_PRE 0xffffffffu


struct style_def {
    struct as_style_info info;
    uint8_t midi[10];
    int8_t pos[10];
    uint16_t chord[4]; /* pitch-class masks, one chord per bar */
    uint8_t rhythm[7]; /* eighths per slot */
    uint8_t motif[7];  /* scale degrees */
    uint8_t window[2]; /* read a note from/to these hundredths of its length */
};

#define PC(a, b, c) (uint16_t)((1u << (a)) | (1u << (b)) | (1u << (c)))
static const struct style_def styles[AS_STYLE_COUNT] = {
    {{"CHROME", 200, 0, 1, 2, {8, 5}},
     {74, 76, 78, 81, 83, 86, 88, 90, 93, 95}, {-1, 0, 1, 3, 4, 6, 7, 8, 10, 11},
     {PC(2, 6, 9), PC(9, 1, 4), PC(11, 2, 6), PC(7, 11, 2)},
     {1, 1, 1, 1, 1, 1, 2}, {0, 2, 4, 5, 4, 2, 1}, {25, 80}},
    {{"NEGATIVE", 230, 320, 0, 0, {0, 0}},
     {69, 72, 74, 76, 79, 81, 84, 86, 88, 91}, {3, 5, 6, 7, 9, 10, 12, 13, 14, 16},
     {PC(9, 0, 4), PC(5, 9, 0), PC(0, 4, 7), PC(7, 11, 2)},
     {1, 1, 1, 1, 2, 1, 1}, {5, 3, 4, 2, 1, 0, 2}, {25, 80}},
    {{"MONO", 250, 0, 1, -1, {4, 0}},
     {74, 77, 79, 81, 84, 86, 89, 91, 93, 96}, {-1, 1, 2, 3, 5, 6, 8, 9, 10, 12},
     {PC(2, 5, 9), PC(7, 10, 2), PC(10, 2, 5), PC(9, 1, 4)},
     {2, 1, 1, 1, 1, 1, 1}, {2, 3, 4, 3, 2, 1, 0}, {25, 80}},
    {{"SLIDE", 170, 0, 0, 1, {8, 0}},
     {67, 69, 71, 74, 76, 79, 81, 83, 86, 88}, {2, 3, 4, 6, 7, 9, 10, 11, 13, 14},
     {PC(7, 11, 2), PC(4, 7, 11), PC(0, 4, 7), PC(2, 6, 9)},
     {1, 1, 2, 1, 1, 1, 1}, {0, 1, 2, 4, 5, 7, 5}, {8, 45}}  /* plucked: read right after the strike */,
};

struct event {
    int midi;
    unsigned hop;
};

struct as_receiver {
    /* front end */
    float acc_l, acc_r;
    unsigned dec, hop_fill, hops;
    float s1[2][BINS], s2[2][BINS];
    float prev_re[2][BINS], prev_im[2][BINS];
    float history[HISTORY][BINS];
    float coef[BINS][5]; /* 2cos(w), cos(w), sin(w), cos(w*HOP), sin(w*HOP) at 12 kHz */
    float level;
    /* pitch track before the lock */
    int cand, cur;
    unsigned cand_len, cand_hop, quiet;
    struct event events[EVENTS];
    unsigned event_count;
    /* the song */
    enum as_state state;
    enum as_failure failure;
    int style;
    float t0;
    unsigned next, silent, mismatches, data_notes, total_bits, nbits, ready;
    int prev;
    uint8_t bits[MAX_BITS];
    struct as_note notes[AS_MAX_NOTES];
    unsigned note_count;
    uint8_t cadence[2];
    uint8_t payload[AS_MAX_PAYLOAD];
    unsigned payload_len;
};

unsigned as_receiver_size(void) { return sizeof(struct as_receiver); }

const struct as_style_info *as_style(int style)
{
    return style >= 0 && style < AS_STYLE_COUNT ? &styles[style].info : 0;
}

static float eighth_s(int style, unsigned e)
{
    const struct as_style_info *info = &styles[style].info;
    const unsigned q = e / 2u;
    const float beat = (float)(2u * q) + (e & 1u ? 1.0f + info->swing_permille / 1000.0f : 0.0f);
    return beat * info->eighth_ms / 1000.0f;
}

unsigned as_eighth_ms(int style, unsigned e)
{
    if (style < 0 || style >= AS_STYLE_COUNT) return 0;
    return (unsigned)(eighth_s(style, e) * 1000.0f + 0.5f);
}

static unsigned slot_start(const struct style_def *s, unsigned slot)
{
    unsigned e = 0;
    for (unsigned k = 0; k < slot; ++k) e += s->rhythm[k];
    return e;
}

static unsigned distance(int a, int b) { return (unsigned)(a > b ? a - b : b - a); }

/* The nearest degrees to `prev` first, the lower one on a tie. */
static int nearer(int a, int b, int prev)
{
    const unsigned da = distance(a, prev), db = distance(b, prev);
    return da < db || (da == db && a < b);
}

void as_candidates(int style, int prev, unsigned slot, unsigned bar, uint8_t out[4])
{
    const struct style_def *s = &styles[style];
    const unsigned start = slot_start(s, slot);
    const int chord_slot = slot == 0 || (start + s->rhythm[slot] == 8 && s->rhythm[slot] == 2);
    int list[10], count = 0, order[10];
    for (int d = 0; d < 10; ++d) order[d] = d;
    for (int i = 1; i < 10; ++i)
        for (int j = i; j > 0 && nearer(order[j], order[j - 1], prev); --j) {
            const int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t;
        }
    if (chord_slot) {
        const unsigned mask = s->chord[bar % 4u];
        for (int i = 0; i < 10 && count < 4; ++i)
            if (mask & (1u << (s->midi[order[i]] % 12u))) list[count++] = order[i];
    } else {
        static const int odd[4] = {-2, -1, 1, 2}, even[4] = {-1, 0, 1, 3};
        const int *offsets = slot & 1u ? odd : even;
        for (int i = 0; i < 4; ++i) {
            const int d = prev + offsets[i];
            if (d >= 0 && d <= 9) list[count++] = d;
        }
    }
    for (int i = 0; i < 10 && count < 4; ++i) {
        int seen = 0;
        for (int k = 0; k < count; ++k) seen |= list[k] == order[i];
        if (!seen) list[count++] = order[i];
    }
    for (int i = 1; i < 4; ++i)
        for (int j = i; j > 0 && list[j] < list[j - 1]; --j) {
            const int t = list[j]; list[j] = list[j - 1]; list[j - 1] = t;
        }
    for (int i = 0; i < 4; ++i) out[i] = (uint8_t)list[i];
}

static unsigned field(const uint8_t *bits, unsigned at, unsigned width)
{
    unsigned v = 0;
    for (unsigned i = 0; i < width; ++i) v = (v << 1) | bits[at + i];
    return v;
}

/* Base 45 bits, 7 presence flags, the present optional fields, the name. */
enum { BASE_BITS = 45, HEAD_BITS = 52 };
static const uint8_t optional_width[6] = {4, 2, 1, 7, 5, 2};

unsigned as_total_bits(const uint8_t *bits, unsigned count)
{
    if (count < HEAD_BITS) return 0;
    unsigned length = HEAD_BITS;
    for (unsigned k = 0; k < 6; ++k)
        if (bits[BASE_BITS + k]) length += optional_width[k];
    if (bits[BASE_BITS + 6]) {
        if (count < length + 4) return 0;
        length += 4 + 6u * (field(bits, length, 4) + 1u);
    }
    length += 16;
    return (length + 13u) / 14u * 14u;
}

static unsigned crc16(const uint8_t *bits, unsigned count)
{
    unsigned crc = 0xffffu;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned top = ((crc >> 15) & 1u) ^ bits[i];
        crc = (crc << 1) & 0xffffu;
        if (top) crc ^= 0x1021u;
    }
    return crc;
}

/* Bits to TLV (SPEC 4) through the shared compact core: 0, or -1 when a
 * field is out of range. */
static int build_payload(struct as_receiver *r)
{
    uint8_t packed[(MAX_BITS + 7) / 8];
    unsigned n = 0;
    memset(packed, 0, sizeof packed);
    for (unsigned i = 0; i < r->nbits && i < MAX_BITS; ++i)
        if (r->bits[i]) packed[i >> 3] |= (uint8_t)(0x80u >> (i & 7u));
    r->payload[n++] = AM_PAYLOAD_TLV;
    if (am_compact_core(packed, r->nbits, r->payload, sizeof r->payload, &n) < 0) return -1;
    r->payload_len = n;
    return 0;
}

static void reset_song(struct as_receiver *r)
{
    r->state = AS_LISTENING;
    r->failure = AS_FAIL_NONE;
    r->style = -1;
    r->next = r->silent = r->mismatches = r->data_notes = r->total_bits = 0;
    r->nbits = r->ready = r->note_count = r->payload_len = 0;
    r->event_count = 0;
    r->cur = -1;
}

/* sin and cos of x in [-pi, pi], Taylor to the 11th power (error < 1e-6). */
static void sincos_small(float x, float *s, float *c)
{
    const float x2 = x * x;
    *s = x * (1 - x2 / 6 * (1 - x2 / 20 * (1 - x2 / 42 * (1 - x2 / 72 * (1 - x2 / 110 * (1 - x2 / 156))))));
    *c = 1 - x2 / 2 * (1 - x2 / 12 * (1 - x2 / 30 * (1 - x2 / 56 * (1 - x2 / 90 * (1 - x2 / 132)))));
}

static void wrapped(float x, float *s, float *c)
{
    const float turn = 6.28318531f;
    x -= turn * (float)(int)(x / turn);
    if (x > 3.14159265f) x -= turn;
    sincos_small(x, s, c);
}

void as_init(struct as_receiver *r)
{
    memset(r, 0, sizeof *r);
    /* The semitones from G4 (392 Hz): each a twelfth-root-of-two above. */
    float w = 6.28318531f * 391.995436f / 12000.0f;
    for (unsigned b = 0; b < BINS; ++b, w *= 1.05946309f) {
        float *c = r->coef[b];
        wrapped(w, &c[2], &c[1]);
        c[0] = 2 * c[1];
        wrapped(w * HOP, &c[4], &c[3]);
    }
    r->cand = -1;
    reset_song(r);
}

void as_restart(struct as_receiver *r) { reset_song(r); }

/* Hop index range [first, last] for the middle of a note: from a quarter to
 * four fifths of its length, away from the attack and the release. */
static void note_window(const struct as_receiver *r, unsigned e, unsigned dur,
                        unsigned *first, unsigned *last)
{
    const float on = r->t0 + eighth_s(r->style, e);
    const float d = eighth_s(r->style, e + dur) - eighth_s(r->style, e);
    const uint8_t *w = styles[r->style].window;
    const float a = (on + w[0] * 0.01f * d) / HOP_S, b = (on + w[1] * 0.01f * d) / HOP_S;
    *first = a <= 0.0f ? 0u : (unsigned)a + 1u;
    *last = b <= 0.0f ? 0u : (unsigned)b;
    if (*last < *first) *last = *first;
}

static float note_power(const struct as_receiver *r, unsigned first, unsigned last, int bin)
{
    float sum = 0.0f;
    if (last + 1u >= first + HISTORY) first = last + 1u - HISTORY;
    for (unsigned h = first; h <= last; ++h) sum += r->history[h % HISTORY][bin];
    return sum / (float)(last - first + 1u);
}

/* The loudest of `count` degrees, moved down to its lower octave when that
 * one is present too (a quiet fundamental under its harmonic). With a `pre`
 * hop (the one just before the note's onset), a degree counts by how much it
 * rose: a speaker or room that favours high notes can leave the fading tail of
 * a loud note above a quiet new one, and a tail falls while a note, even a
 * repeated one, comes back up. */
static int pick(const struct as_receiver *r, const uint8_t *degrees, unsigned count,
                unsigned first, unsigned last, unsigned pre, float *power)
{
    const struct style_def *s = &styles[r->style];
    float p[10];
    unsigned best = 0;
    for (unsigned i = 0; i < count; ++i) {
        const int bin = s->midi[degrees[i]] - LOW_MIDI;
        p[i] = note_power(r, first, last, bin);
        if (pre != NO_PRE && pre + HISTORY > r->hops) p[i] -= TAIL * r->history[pre % HISTORY][bin];
        if (p[i] > p[best]) best = i;
    }
    for (unsigned i = 0; i < count; ++i)
        if (s->midi[degrees[i]] + 12 == s->midi[degrees[best]] && p[i] >= 0.25f * p[best]) {
            best = i;
            break;
        }
    *power = note_power(r, first, last, s->midi[degrees[best]] - LOW_MIDI);
    return degrees[best];
}

static void add_note(struct as_receiver *r, int degree, unsigned e, unsigned dur, unsigned role)
{
    if (r->note_count >= AS_MAX_NOTES) return;
    struct as_note *n = &r->notes[r->note_count++];
    n->pos = styles[r->style].pos[degree];
    n->dur = (uint8_t)dur;
    n->role = (uint8_t)role;
    n->e = (uint16_t)e;
}

static void fail(struct as_receiver *r, enum as_failure why)
{
    r->state = AS_FAILED;
    r->failure = why;
}

static void cadence(struct as_receiver *r)
{
    const struct style_def *s = &styles[r->style];
    const unsigned tonic = s->chord[0];
    int a = -1;
    for (int d = 0; d < 10; ++d)
        if ((tonic & (1u << (s->midi[d] % 12u))) && d != r->prev && (a < 0 || nearer(d, a, r->prev)))
            a = d;
    r->cadence[0] = (uint8_t)a;
    r->cadence[1] = (uint8_t)(nearer(0, 5, a) ? 0 : 5);
}

/* Decide every note whose window has passed by hop `h`. */
static void song_hop(struct as_receiver *r, unsigned h)
{
    const struct style_def *s = &styles[r->style];
    for (;;) {
        const unsigned i = r->next;
        unsigned e, dur, first, last;
        if (i < 7) {
            e = slot_start(s, i);
            dur = s->rhythm[i];
        } else if (!r->data_notes || i < 7 + r->data_notes) {
            const unsigned j = i - 7, bar = 1 + j / 7, slot = j % 7;
            e = bar * 8 + slot_start(s, slot);
            dur = s->rhythm[slot];
        } else {
            /* The cadence is fixed by the last data note; it is shown, not read. */
            const unsigned k = i - 7 - r->data_notes;
            const unsigned bars = r->data_notes / 7;
            if (k < 2) {
                e = (bars + 1) * 8 + 2 * k;
                if (r->t0 + eighth_s(r->style, e) + 0.05f > h * HOP_S) return;
                add_note(r, r->cadence[k], e, k ? 6 : 2, 2);
                ++r->next;
                continue;
            }
            e = (bars + 1) * 8 + 2;
            if (r->t0 + eighth_s(r->style, e) + 1.2f <= h * HOP_S) r->state = AS_DONE;
            return;
        }
        note_window(r, e, dur, &first, &last);
        if (h < last) return;
        float power;
        if (i < 7) {
            static const uint8_t all[10] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
            const int heard = pick(r, all, 10, first, last, NO_PRE, &power);
            if (heard != s->motif[i] || power < FLOOR) {
                if (++r->mismatches >= 2) {
                    reset_song(r);
                    return;
                }
            }
            add_note(r, s->motif[i], e, dur, 0);
            r->prev = s->motif[i];
        } else {
            const unsigned j = i - 7;
            uint8_t c[4];
            as_candidates(r->style, r->prev, j % 7, 1 + j / 7, c);
            const float on = (r->t0 + eighth_s(r->style, e)) / HOP_S;
            const int heard = pick(r, c, 4, first, last, on >= 2.0f ? (unsigned)on - 1u : 0u, &power);
            if (power < FLOOR) {
                if (++r->silent >= 3) {
                    fail(r, AS_FAIL_LOST);
                    return;
                }
            } else {
                r->silent = 0;
            }
            unsigned index = 0;
            while (c[index] != heard) ++index;
            if (r->nbits + 2 <= MAX_BITS) {
                r->bits[r->nbits++] = (uint8_t)(index >> 1);
                r->bits[r->nbits++] = (uint8_t)(index & 1u);
            }
            add_note(r, heard, e, dur, 1);
            r->prev = heard;
            if (!r->data_notes) {
                r->total_bits = as_total_bits(r->bits, r->nbits);
                if (r->total_bits) {
                    if (r->total_bits > MAX_BITS) {
                        fail(r, AS_FAIL_CHECK);
                        return;
                    }
                    r->data_notes = r->total_bits / 2;
                }
            }
            if (r->data_notes && r->nbits == r->total_bits) {
                const unsigned crc = field(r->bits, r->total_bits - 16, 16);
                if (crc16(r->bits, r->total_bits - 16) != crc) {
                    fail(r, AS_FAIL_CHECK);
                    return;
                }
                if (build_payload(r) < 0) {
                    fail(r, AS_FAIL_NOT_RECIPE);
                    return;
                }
                r->ready = 1;
                cadence(r);
            }
        }
        ++r->next;
    }
}

static void try_lock(struct as_receiver *r)
{
    const struct event *ev = r->events;
    for (int st = 0; st < AS_STYLE_COUNT; ++st) {
        const struct style_def *s = &styles[st];
        int ok = 1;
        for (unsigned k = 0; k < 4 && ok; ++k) {
            ok = ev[k].midi == s->midi[s->motif[k]];
            if (ok && k) {
                const float heard = (float)(ev[k].hop - ev[0].hop) * HOP_S;
                const float want = eighth_s(st, slot_start(s, k)) - eighth_s(st, 0);
                /* Room echo delays the onsets after the first by up to ~0.1 s. */
                ok = heard > want - 0.06f && heard < want + 0.12f;
            }
        }
        if (!ok) continue;
        /* Echo only delays an onset (the old note rings into the new one),
         * so the earliest of the lower two offsets sets the grid. */
        float t[4];
        for (unsigned k = 0; k < 4; ++k) {
            t[k] = ev[k].hop * HOP_S - eighth_s(st, slot_start(s, k));
            for (unsigned j = k; j > 0 && t[j] < t[j - 1]; --j) {
                const float x = t[j]; t[j] = t[j - 1]; t[j - 1] = x;
            }
        }
        r->style = st;
        r->t0 = 0.5f * (t[0] + t[1]);
        r->state = AS_SONG;
        r->note_count = 0;
        for (unsigned k = 0; k < 4; ++k) add_note(r, s->motif[k], slot_start(s, k), s->rhythm[k], 0);
        r->prev = s->motif[3];
        r->next = 4;
        r->mismatches = 0;
        return;
    }
}

static void track(struct as_receiver *r, unsigned h, const float *p)
{
    float total = 0.0f;
    unsigned m = 0;
    for (unsigned b = 0; b < PITCHES; ++b) {
        total += p[b];
        if (p[b] > p[m]) m = b;
    }
    if (m >= 12 && p[m - 12] >= 0.25f * p[m]) m -= 12;
    const int pitch = p[m] >= FLOOR && p[m] >= 0.35f * total ? (int)(LOW_MIDI + m) : -1;
    if (pitch == r->cand) {
        ++r->cand_len;
    } else {
        r->cand = pitch;
        r->cand_len = 1;
        r->cand_hop = h;
    }
    if (pitch < 0) {
        if (++r->quiet >= 3) r->cur = -1;
    } else {
        r->quiet = 0;
    }
    if (r->cand >= 0 && r->cand_len == 2 && r->cand != r->cur) {
        r->cur = r->cand;
        if (r->event_count == EVENTS) {
            memmove(r->events, r->events + 1, sizeof r->events[0] * (EVENTS - 1));
            --r->event_count;
        }
        r->events[r->event_count].midi = r->cand;
        r->events[r->event_count].hop = r->cand_hop;
        if (++r->event_count == EVENTS && r->state == AS_LISTENING) try_lock(r);
    }
}

static void end_hop(struct as_receiver *r)
{
    const unsigned h = r->hops++;
    float *p = r->history[h % HISTORY];
    float peak = 0.0f;
    for (unsigned b = 0; b < BINS; ++b) {
        const float *c = r->coef[b];
        float power = 0.0f;
        for (unsigned ch = 0; ch < 2; ++ch) {
            const float s1 = r->s1[ch][b], s2 = r->s2[ch][b];
            const float re = s1 - s2 * c[1], im = s2 * c[2];
            const float rre = re * c[3] + im * c[4], rim = im * c[3] - re * c[4];
            const float wre = r->prev_re[ch][b] + rre, wim = r->prev_im[ch][b] + rim;
            power += wre * wre + wim * wim;
            r->prev_re[ch][b] = re;
            r->prev_im[ch][b] = im;
            r->s1[ch][b] = r->s2[ch][b] = 0.0f;
        }
        p[b] = power * (1.0f / ((float)HOP * HOP));
        if (b < PITCHES && p[b] > peak) peak = p[b];
    }
    r->level = peak;
    track(r, h, p);
    if (r->state == AS_SONG) song_hop(r, h);
}

void as_feed(struct as_receiver *r, const int16_t *stereo, unsigned frames)
{
    for (unsigned i = 0; i < frames; ++i) {
        r->acc_l += stereo[2 * i];
        r->acc_r += stereo[2 * i + 1];
        if (++r->dec < DECIMATE) continue;
        const float x[2] = {r->acc_l * (1.0f / (DECIMATE * 32768.0f)),
                            r->acc_r * (1.0f / (DECIMATE * 32768.0f))};
        r->acc_l = r->acc_r = 0.0f;
        r->dec = 0;
        for (unsigned ch = 0; ch < 2; ++ch) {
            float *s1 = r->s1[ch], *s2 = r->s2[ch];
            for (unsigned b = 0; b < BINS; ++b) {
                const float s0 = x[ch] + r->coef[b][0] * s1[b] - s2[b];
                s2[b] = s1[b];
                s1[b] = s0;
            }
        }
        if (++r->hop_fill == HOP) {
            r->hop_fill = 0;
            end_hop(r);
        }
    }
}

void as_status(const struct as_receiver *r, struct as_status *out)
{
    memset(out, 0, sizeof *out);
    out->state = r->state;
    out->failure = r->failure;
    out->style = r->style;
    out->notes = r->note_count;
    out->data_notes = r->data_notes;
    out->data_heard = r->next > 7 ? r->next - 7 : 0;
    if (r->data_notes && out->data_heard > r->data_notes) out->data_heard = r->data_notes;
    out->ready = r->ready;
    if (r->state != AS_LISTENING && r->style >= 0) {
        const float t = r->hops * HOP_S - r->t0;
        out->song_ms = t > 0.0f ? (unsigned)(t * 1000.0f) : 0u;
    }
    /* dB in whole steps: level 1 is a full-scale sine, -60 dB maps to 0. */
    float v = r->level;
    int db = 0;
    while (v < 1.0f && db > -60) {
        v *= 1.2589254f;
        --db;
    }
    out->level = (unsigned)((db + 60) * 255 / 60);
}

int as_note(const struct as_receiver *r, unsigned index, struct as_note *out)
{
    if (index >= r->note_count) return -1;
    *out = r->notes[index];
    return 0;
}

int as_payload(const struct as_receiver *r, uint8_t *out, unsigned capacity)
{
    if (!r->ready || r->payload_len > capacity) return -1;
    memcpy(out, r->payload, r->payload_len);
    return (int)r->payload_len;
}
