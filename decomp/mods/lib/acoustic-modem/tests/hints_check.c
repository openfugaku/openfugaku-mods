/* Hints and the envelope helper, through the public interface: each hint from
 * a constructed signal (a quiet preamble, weak body symbols, a clipped
 * input, a damaged frame, a foreign frame or payload), the weak range over an
 * injected noise burst, and the waveform bars for a tone and for silence.
 *
 * The signals are built with the test-only frame source (frame_source.c) and
 * with noise from fs_add_noise, the same building blocks tests/rx_check.c
 * uses. Nothing here is a recording. */
#include <string.h>

#include "utest.h"

#include "acoustic_modem.h"
#include "frame_source.h"

#define RECEIVER_RAM (96 * 1024)

/* RMS of a frame's symbols at amplitude 0.8 (SPEC 1.4: sine). */
#define TONE_RMS 0.56568542

/* Noise over tone RMS for a given SNR, 10^(-snr/20). */
#define NOISE_14_DB 5.0118723  /* -14 dB: the preamble scores, but under 0.45 */
#define NOISE_25_DB 17.782794  /* -25 dB: a burst that takes the tones out */

static uint64_t storage[RECEIVER_RAM / 8];
static float mono[FS_MAX_SAMPLES];
static float work[FS_MAX_SAMPLES];
static int16_t stereo[2 * FS_MAX_SAMPLES];

static const uint8_t vector_a[] = {
    0x01, 0xb0, 0x0d, 0x4b, 0x6f, 0x64, 0x61, 0x63, 0x68, 0x72, 0x6f, 0x6d, 0x65, 0x20, 0x36, 0x34,
    0xb1, 0x0c, 0x50, 0x68, 0x6f, 0x74, 0x6f, 0x67, 0x72, 0x61, 0x70, 0x68, 0x65, 0x72, 0x01, 0x03,
    0x02, 0x01, 0x03, 0x01, 0x05, 0x02, 0x06, 0xfb, 0x07, 0x00, 0x08, 0x02, 0x09, 0x02, 0x0a, 0x01,
    0x0b, 0xfe, 0x52, 0xff, 0xff, 0x54, 0xc8, 0x00, 0x55, 0x80, 0x0c, 0x56, 0x3c, 0x00, 0x13, 0xff,
};

/* What one run through the receiver showed. */
struct run {
    int state;
    int progress;
    int level;
    unsigned hints; /* 1u << hint for every hint that was readable */
    unsigned age;   /* age of the last hint that was readable */
    int frame_ms;
    int weak_from;
    int weak_to;
};

static struct am_receiver *r = (struct am_receiver *)storage;

static void take_status(struct run *out, const struct am_status *st)
{
    out->state = (int)st->state;
    out->progress = st->progress;
    out->level = st->level_db;
    out->frame_ms = st->frame_ms;
    out->weak_from = st->weak_from;
    out->weak_to = st->weak_to;
    if (st->hint != AM_HINT_NONE) {
        out->hints |= 1u << (unsigned)st->hint;
        out->age = st->hint_age_ms;
    }
}

/* Feed `frames` interleaved from `signal` (NULL: silence) in `chunk`-frame
 * pieces, polling the status after every piece. Stops early at AM_DONE. */
static void feed(const float *signal, unsigned frames, unsigned chunk, double scale,
                 unsigned *clipped, struct run *out)
{
    struct am_status st;
    unsigned done = 0;

    while (done < frames) {
        unsigned take = frames - done < chunk ? frames - done : chunk;
        unsigned i;
        if (signal) fs_interleave(signal + done, take, scale, 1.0, stereo);
        else memset(stereo, 0, sizeof(int16_t) * 2 * take);
        if (clipped) {
            for (i = 0; i < 2 * take; i++)
                if (stereo[i] >= 32767 || stereo[i] <= -32768) (*clipped)++;
        }
        am_feed(r, stereo, take);
        done += take;
        am_status(r, &st);
        take_status(out, &st);
        if (st.state == AM_DONE) return;
    }
}

/* Fresh receiver, the whole signal, polling every 128 frames. */
static struct run receive(const float *signal, unsigned frames)
{
    struct run out;
    memset(&out, 0, sizeof out);
    am_init(r);
    feed(signal, frames, 128, 1.0, 0, &out);
    return out;
}

/* Scale the float waveform so its peak is 0.9: a low-SNR mixture must not
 * clip, or the input would report TOO_LOUD instead of the hint under test. */
static void fit(unsigned frames)
{
    float peak = 0.0f;
    unsigned i;

    for (i = 0; i < frames; i++) {
        float v = mono[i] < 0.0f ? -mono[i] : mono[i];
        if (v > peak) peak = v;
    }
    if (peak <= 0.0f) return;
    for (i = 0; i < frames; i++) mono[i] = mono[i] * (0.9f / peak);
}

static unsigned make_frame(const uint8_t *payload, unsigned len, int profile, int version)
{
    static uint8_t symbols[FS_MAX_SYMBOLS];
    int count = fs_build_version(payload, len, profile, version, symbols, sizeof symbols);
    if (count < 0) return 0;
    return fs_modulate(symbols, (unsigned)count, profile, mono, FS_MAX_SAMPLES);
}

/* sin(x) reduced to a quarter turn, so a tone's phase can run over many
 * seconds without losing the waveform (the test links no libm). */
static double tsin(double x)
{
    const double half_pi = 1.57079632679489661923;
    double q = x / half_pi;
    double qi = q >= 0.0 ? (double)(long long)(q + 0.5) : (double)(long long)(q - 0.5);
    double y = x - qi * half_pi;
    double y2 = y * y;
    double s = y * (1.0 - y2 / 6.0 * (1.0 - y2 / 20.0 * (1.0 - y2 / 42.0)));
    double c = 1.0 - y2 / 2.0 * (1.0 - y2 / 12.0 * (1.0 - y2 / 30.0 * (1.0 - y2 / 56.0)));
    switch ((int)qi & 3) {
    case 0: return s;
    case 1: return c;
    case 2: return -s;
    default: return -c;
    }
}

/* A 1 kHz tone (no profile's tone set, so it never scores) at `amplitude`
 * full scale, `frames` long, into mono. */
static void make_tone(float amplitude, unsigned frames)
{
    unsigned i;
    for (i = 0; i < frames; i++)
        mono[i] = (float)((double)amplitude * tsin(2.0 * 3.14159265358979323846 * 1000.0 *
                                                   (double)i / 48000.0));
}

UTEST(hints, clean_frame_reports_nothing)
{
    unsigned n = make_frame(vector_a, sizeof vector_a, AM_PROFILE_FAST, 1);
    struct run out;

    ASSERT_NE(0u, n);
    out = receive(mono, n);
    EXPECT_EQ(AM_DONE, out.state);
    EXPECT_EQ(1000, out.progress);
    EXPECT_EQ(0u, out.hints);
    EXPECT_EQ(2880, out.frame_ms);
    EXPECT_EQ(-1, out.weak_from); /* nothing weak on a clean frame */
    EXPECT_EQ(-1, out.weak_to);
}

UTEST(hints, too_quiet_from_a_weak_preamble)
{
    /* -14 dB SNR: the preamble scores, but never reaches 0.45. */
    unsigned n = make_frame(vector_a, sizeof vector_a, AM_PROFILE_FAST, 1);
    struct run out;

    ASSERT_NE(0u, n);
    fs_add_noise(mono, n, TONE_RMS * NOISE_14_DB, 0x51a0u);
    fit(n);
    out = receive(mono, n);
    EXPECT_NE(AM_DONE, out.state);
    EXPECT_TRUE_MSG((out.hints & (1u << AM_HINT_TOO_QUIET)) != 0, "a weak preamble is TOO_QUIET");
    EXPECT_EQ(1u << AM_HINT_TOO_QUIET, out.hints); /* and nothing else */
    EXPECT_LT(out.age, 2000u);                     /* still readable when polled */
    EXPECT_EQ(AM_LISTENING, out.state);            /* it kept listening */
}

UTEST(hints, too_quiet_from_weak_symbols)
{
    /* A loud clean preamble and header, then the body drowned in noise: the
     * frame locks and its header decodes, but its symbol margins are low, so
     * the failure is a level problem and not damage. */
    unsigned n = make_frame(vector_a, sizeof vector_a, AM_PROFILE_FAST, 1);
    unsigned ns = fs_profiles[AM_PROFILE_FAST].symbol_blocks * 128;
    unsigned from = FS_LEAD + 28 * ns; /* the first body symbol */
    struct run out;

    ASSERT_NE(0u, n);
    fs_add_noise(mono + from, n - from - FS_LEAD, TONE_RMS * NOISE_25_DB, 0x77u);
    fit(n);
    out = receive(mono, n);
    EXPECT_NE(AM_DONE, out.state);
    EXPECT_TRUE_MSG((out.hints & (1u << AM_HINT_TOO_QUIET)) != 0, "weak symbols are TOO_QUIET");
    EXPECT_EQ(0u, out.hints & (1u << AM_HINT_INCOMPLETE)); /* not a damage report */
    EXPECT_EQ(2880, out.frame_ms);                         /* the header decoded */
    EXPECT_GT(out.weak_from, 100);                         /* the body, not the start */
}

UTEST(hints, incomplete_and_the_weak_range_over_a_noise_burst)
{
    /* A burst across symbols 60..79 of 180: the frame arrived, but damaged,
     * so it is INCOMPLETE and the weak range covers the burst. */
    unsigned n = make_frame(vector_a, sizeof vector_a, AM_PROFILE_FAST, 1);
    unsigned ns = fs_profiles[AM_PROFILE_FAST].symbol_blocks * 128;
    struct run out;

    ASSERT_NE(0u, n);
    fs_add_noise(mono + FS_LEAD + 60 * ns, 20 * ns, TONE_RMS * NOISE_25_DB, 0x77u);
    fit(n);
    out = receive(mono, n);
    EXPECT_NE(AM_DONE, out.state);
    EXPECT_TRUE_MSG((out.hints & (1u << AM_HINT_INCOMPLETE)) != 0, "a damaged frame is INCOMPLETE");
    EXPECT_EQ(0u, out.hints & (1u << AM_HINT_TOO_QUIET)); /* not a level report */
    /* Symbols 60..79 of 180 are 333..439 permille; a neighbour either side
     * may be weak too, so allow a margin instead of an exact range. */
    EXPECT_GE(out.weak_from, 273);
    EXPECT_LE(out.weak_from, 340);
    EXPECT_GE(out.weak_to, 432);
    EXPECT_LE(out.weak_to, 500);
    EXPECT_EQ(2880, out.frame_ms);
}

UTEST(hints, too_loud_from_a_clipped_input)
{
    /* The same frame at four times its scale clips 60 % of its samples. The
     * tones survive, so the frame still decodes and the finished frame clears
     * the hint: TOO_LOUD while receiving, NONE afterwards. */
    unsigned n = make_frame(vector_a, sizeof vector_a, AM_PROFILE_FAST, 1);
    unsigned clipped = 0;
    struct run out;
    struct am_status st;

    ASSERT_NE(0u, n);
    memset(&out, 0, sizeof out);
    am_init(r);
    feed(mono, n, 128, 4.0, &clipped, &out);
    EXPECT_GT(clipped, 2 * n / 10); /* the input really clips */
    EXPECT_TRUE_MSG((out.hints & (1u << AM_HINT_TOO_LOUD)) != 0, "a clipped input is TOO_LOUD");
    am_status(r, &st);
    EXPECT_EQ(AM_DONE, st.state);
    EXPECT_EQ(AM_HINT_NONE, st.hint); /* the frame arrived: no complaint stands */

    /* Just under full scale there is nothing to report. */
    out = receive(mono, n);
    EXPECT_EQ(AM_DONE, out.state);
    EXPECT_EQ(0u, out.hints);
}

UTEST(hints, silence_never_hints)
{
    struct run out;
    memset(&out, 0, sizeof out);
    am_init(r);
    feed(0, 48000, 4096, 1.0, 0, &out); /* one second of silence */
    EXPECT_EQ(AM_LISTENING, out.state);
    EXPECT_EQ(0u, out.hints);
    EXPECT_EQ(0, out.frame_ms);
}

UTEST(hints, not_recipe_from_an_unknown_version)
{
    unsigned n = make_frame(vector_a, sizeof vector_a, AM_PROFILE_FAST, 2);
    struct run out;

    ASSERT_NE(0u, n);
    out = receive(mono, n);
    EXPECT_NE(AM_DONE, out.state);
    EXPECT_TRUE_MSG((out.hints & (1u << AM_HINT_NOT_RECIPE)) != 0, "version 2 is not a recipe");
    EXPECT_EQ(0u, out.hints & (1u << AM_HINT_INCOMPLETE)); /* its header verified */
    EXPECT_EQ(0, out.frame_ms);                            /* no length it could use */
}

UTEST(hints, not_recipe_from_a_payload_that_does_not_parse)
{
    /* Whole, CRC-clean frames whose payload is not a TLV recipe: the wrong
     * payload version byte, then a film index outside the table. The frame
     * still arrives (DONE, and its bytes are there), with NOT_RECIPE. */
    static const uint8_t wrong_version[] = {0x02, 0x01, 0x03, 0x02};
    static const uint8_t bad_value[] = {0x01, 0x01, 0x63}; /* film_simulation 99 */
    unsigned n = make_frame(wrong_version, sizeof wrong_version, AM_PROFILE_FAST, 1);
    struct run out;
    uint8_t payload[AM_MAX_PAYLOAD];

    ASSERT_NE(0u, n);
    out = receive(mono, n);
    EXPECT_EQ(AM_DONE, out.state);
    EXPECT_TRUE_MSG((out.hints & (1u << AM_HINT_NOT_RECIPE)) != 0, "payload version 2");
    EXPECT_EQ(0u, out.hints & (1u << AM_HINT_INCOMPLETE));
    EXPECT_EQ((int)sizeof wrong_version, am_payload(r, payload, sizeof payload));

    n = make_frame(bad_value, sizeof bad_value, AM_PROFILE_FAST, 1);
    ASSERT_NE(0u, n);
    out = receive(mono, n);
    EXPECT_EQ(AM_DONE, out.state);
    EXPECT_TRUE_MSG((out.hints & (1u << AM_HINT_NOT_RECIPE)) != 0, "film index 99");
    EXPECT_EQ(0u, out.hints & (1u << AM_HINT_INCOMPLETE)); /* the frame itself was fine */
}

UTEST(hints, share_payload_handed_on_unchanged)
{
    /* Version 3 (AM_PAYLOAD_SHARE): the receiver hands the payload on as-is,
     * with no NOT_RECIPE hint, and am_payload_fields does not parse it. */
    static const uint8_t share[] = {0x03, 0xbd, 0xc8, 0xad, 0xd6, 0x1b, 0x42};
    unsigned n = make_frame(share, sizeof share, AM_PROFILE_FAST, 1);
    struct run out;
    uint8_t payload[AM_MAX_PAYLOAD];
    struct am_field fields[4];

    ASSERT_NE(0u, n);
    out = receive(mono, n);
    EXPECT_EQ(AM_DONE, out.state);
    EXPECT_EQ(0u, out.hints);
    EXPECT_EQ((int)sizeof share, am_payload(r, payload, sizeof payload));
    EXPECT_EQ(0, memcmp(payload, share, sizeof share));
    EXPECT_EQ(-1, am_payload_fields(payload, sizeof share, fields, 4));
}

UTEST(hints, keeps_listening_after_a_failed_frame)
{
    /* A damaged frame followed immediately by a clean one in one stream: the
     * receiver restarts itself and decodes the second frame without help. */
    unsigned ns = fs_profiles[AM_PROFILE_FAST].symbol_blocks * 128;
    unsigned bad = make_frame(vector_a, sizeof vector_a, AM_PROFILE_FAST, 1);
    unsigned good;
    struct run out;
    uint8_t payload[AM_MAX_PAYLOAD];

    ASSERT_NE(0u, bad);
    fs_add_noise(mono + FS_LEAD + 60 * ns, 20 * ns, TONE_RMS * NOISE_25_DB, 0x77u);
    fit(bad);
    memcpy(work, mono, sizeof(float) * bad);

    {
        static float clean[FS_MAX_SAMPLES];
        good = make_frame(vector_a, sizeof vector_a, AM_PROFILE_FAST, 1);
        ASSERT_NE(0u, good);
        memcpy(clean, mono, sizeof(float) * good);
        memcpy(mono, work, sizeof(float) * bad); /* damaged frame, then the clean one */
        memcpy(mono + bad, clean, sizeof(float) * good);
    }

    memset(&out, 0, sizeof out);
    am_init(r);
    feed(mono, bad + good, 128, 1.0, 0, &out);
    EXPECT_TRUE_MSG((out.hints & (1u << AM_HINT_INCOMPLETE)) != 0, "the first frame was damaged");
    EXPECT_EQ(AM_DONE, out.state);
    EXPECT_EQ(1000, out.progress);
    EXPECT_EQ((int)sizeof vector_a, am_payload(r, payload, sizeof payload));
    EXPECT_EQ(0, memcmp(payload, vector_a, sizeof vector_a));
}

UTEST(hints, hint_expires_and_restart_drops_it)
{
    /* A clipped tone raises TOO_LOUD; it stays readable for about two seconds
     * of audio after the clipping stops, then reads NONE. */
    struct am_status st;
    struct run out;

    memset(&out, 0, sizeof out);
    am_init(r);
    make_tone(2.5f, 9600); /* 0.2 s, clipping */
    feed(mono, 9600, 128, 1.0, 0, &out);
    am_status(r, &st);
    EXPECT_EQ(AM_HINT_TOO_LOUD, st.hint);
    EXPECT_EQ(0u, st.hint_age_ms);

    make_tone(0.1f, 48000); /* 1 s, quiet: the hint ages */
    feed(mono, 48000, 128, 1.0, 0, &out);
    am_status(r, &st);
    EXPECT_EQ(AM_HINT_TOO_LOUD, st.hint);
    EXPECT_GE(st.hint_age_ms, 900u);
    EXPECT_LT(st.hint_age_ms, 1200u);

    feed(mono, 60000, 128, 1.0, 0, &out); /* 1.25 s more: past the 2 s hold */
    am_status(r, &st);
    EXPECT_EQ(AM_HINT_NONE, st.hint);
    EXPECT_EQ(0u, st.hint_age_ms);

    /* am_restart drops a visible hint and the frame it described. */
    make_tone(2.5f, 9600);
    feed(mono, 9600, 128, 1.0, 0, &out);
    am_status(r, &st);
    ASSERT_EQ(AM_HINT_TOO_LOUD, st.hint);
    am_restart(r);
    am_status(r, &st);
    EXPECT_EQ(AM_HINT_NONE, st.hint);
    EXPECT_EQ(0, st.frame_ms);
    EXPECT_EQ(-1, st.weak_from);
    EXPECT_EQ(-1, st.weak_to);
}

UTEST(hints, frame_length_once_the_header_decoded)
{
    /* No length before the header; the header's L gives it exactly: 180
     * symbols of 6 blocks (16 ms) is 2880 ms for fast, 196 of 14 blocks
     * (37.333 ms) is 7317 ms for robust. */
    static const int profiles[] = {AM_PROFILE_FAST, AM_PROFILE_ROBUST};
    static const int expected[] = {2880, 7317};
    unsigned i;

    for (i = 0; i < 2; i++) {
        struct am_status st;
        struct run out;
        unsigned n = make_frame(vector_a, sizeof vector_a, profiles[i], 1);
        ASSERT_NE(0u, n);
        memset(&out, 0, sizeof out);
        am_init(r);
        am_status(r, &st);
        EXPECT_EQ(0, st.frame_ms);
        feed(mono, n, 128, 1.0, 0, &out);
        am_status(r, &st);
        EXPECT_EQ_MSG(expected[i], st.frame_ms, profiles[i] == AM_PROFILE_FAST ? "fast" : "robust");
        EXPECT_EQ(AM_DONE, st.state);
    }
}

UTEST(envelope, bars_for_a_tone_and_silence)
{
    uint8_t bars[40];
    unsigned i;

    EXPECT_EQ(0u, am_envelope(stereo, 0, bars, 40)); /* nothing to draw */

    make_tone(0.5f, 2400); /* 50 ms at half scale: -6 dBFS */
    fs_interleave(mono, 2400, 1.0, 1.0, stereo);
    EXPECT_EQ(40u, am_envelope(stereo, 2400, bars, 40));
    for (i = 0; i < 40; i++) {
        EXPECT_GE(bars[i], 226);
        EXPECT_LE(bars[i], 232);
    }

    memset(stereo, 0, sizeof(int16_t) * 2 * 2400);
    am_envelope(stereo, 2400, bars, 40);
    for (i = 0; i < 40; i++) EXPECT_EQ(0, bars[i]);

    /* Silence then a tone: the bars follow the waveform, oldest first. */
    memset(mono, 0, sizeof(float) * 2400);
    make_tone(0.5f, 1200);
    memcpy(mono + 1200, mono, sizeof(float) * 1200); /* source and target disjoint */
    memset(mono, 0, sizeof(float) * 1200);           /* silence, then the tone */
    fs_interleave(mono, 2400, 1.0, 1.0, stereo);
    am_envelope(stereo, 2400, bars, 40);
    for (i = 0; i < 20; i++) EXPECT_EQ(0, bars[i]);
    for (i = 20; i < 40; i++) EXPECT_GT(bars[i], 200);
}

UTEST(envelope, scales_and_small_buffers)
{
    uint8_t bars[8];
    unsigned written, i;

    /* Full scale reads 255, -20 dB about 170, -60 dB zero. */
    make_tone(1.0f, 480);
    fs_interleave(mono, 480, 1.0, 1.0, stereo);
    EXPECT_EQ(8u, am_envelope(stereo, 480, bars, 8));
    for (i = 0; i < 8; i++) {
        EXPECT_GE(bars[i], 253);
        EXPECT_LE(bars[i], 255);
    }

    make_tone(0.1f, 480);
    fs_interleave(mono, 480, 1.0, 1.0, stereo);
    am_envelope(stereo, 480, bars, 8);
    for (i = 0; i < 8; i++) {
        EXPECT_GE(bars[i], 168);
        EXPECT_LE(bars[i], 172);
    }

    make_tone(0.001f, 480); /* -60 dBFS */
    fs_interleave(mono, 480, 1.0, 1.0, stereo);
    am_envelope(stereo, 480, bars, 8);
    for (i = 0; i < 8; i++) EXPECT_LE(bars[i], 2);

    /* One channel silent: the peak of either channel is used. */
    make_tone(0.5f, 480);
    fs_interleave(mono, 480, 1.0, 0.0, stereo);
    am_envelope(stereo, 480, bars, 8);
    for (i = 0; i < 8; i++) {
        EXPECT_GE(bars[i], 226);
        EXPECT_LE(bars[i], 232);
    }

    /* Fewer frames than bars: one bar per frame, and nothing past them. */
    memset(bars, 0xaa, sizeof bars);
    written = am_envelope(stereo, 3, bars, 8);
    EXPECT_EQ(3u, written);
    EXPECT_EQ(0xaa, bars[3]);

    EXPECT_EQ(0u, am_envelope(stereo, 480, 0, 8));
    EXPECT_EQ(0u, am_envelope(0, 480, bars, 8));
    EXPECT_EQ(0u, am_envelope(stereo, 480, bars, 0));
}

UTEST_MAIN()
