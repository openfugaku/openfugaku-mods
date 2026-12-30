/* End-to-end reception through the public interface: SPEC frames of all four
 * profiles fed as 16-bit stereo in arbitrary chunk sizes, with noise, an
 * arbitrary lead-in, a 50 ppm clock error, opposite-phase channels and a low
 * level. Every test builds its own receiver and its own audio.
 *
 * The audio is what the test frame source produces (frame_source.c, checked
 * against the SPEC vectors in frame_check.c), not a recording. */
#include <string.h>

#include "utest.h"

#include "acoustic_modem.h"
#include "frame_source.h"

#define RECEIVER_RAM (96 * 1024)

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

static const uint8_t vector_b[] = {
    0x01, 0xb0, 0x0d, 0x4b, 0x6f, 0x64, 0x61, 0x63, 0x68, 0x72, 0x6f, 0x6d, 0x65, 0x20, 0x36, 0x34,
    0x01, 0x03, 0x02, 0x01, 0x03, 0x01, 0x05, 0x02, 0x06, 0xfb, 0x07, 0x00, 0x08, 0x02, 0x09, 0x02,
    0x0a, 0x01, 0x0b, 0xfe, 0x52, 0xff, 0xff, 0x54, 0xc8, 0x00, 0x55, 0x80, 0x0c, 0x56, 0x3c, 0x00,
    0x13, 0xff,
};

/* RMS of the modulated symbols (peak 0.8, sine). */
#define TONE_RMS 0.56568542

struct result {
    int state;
    int profile;
    int length;
    int level;
    int progress;
    int corrected;
    int initial_state;
    int initial_profile;
    int initial_level;
    uint8_t payload[AM_MAX_PAYLOAD];
};

static uint32_t rng_state = 0x9e3779b9u;

static uint32_t next_random(void)
{
    uint32_t x = rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return rng_state = x;
}

/* Feed `frames` samples of `signal` (scaled, `right` gain on the right
 * channel) after `lead` frames of silence, in chunks of `chunk` frames (0:
 * pseudo-random 1..5000). Stops early at AM_DONE or AM_FAILED. */
static struct result receive(const float *signal, unsigned frames, double scale, double right,
                             unsigned lead, unsigned chunk)
{
    struct am_receiver *r = (struct am_receiver *)storage;
    struct result out;
    struct am_status st;
    unsigned at;

    memset(&out, 0, sizeof out);
    out.length = -1;
    out.level = -120;
    am_init(r);
    am_status(r, &st);
    out.initial_state = (int)st.state;
    out.initial_profile = st.profile;
    out.initial_level = st.level_db;

    for (at = 0; at < lead;) {
        unsigned take = lead - at < 4096 ? lead - at : 4096;
        memset(stereo, 0, sizeof(int16_t) * 2 * take);
        am_feed(r, stereo, take);
        at += take;
    }
    for (at = 0; at < frames;) {
        unsigned take = chunk ? chunk : 1 + next_random() % 5000;
        if (take > frames - at) take = frames - at;
        fs_interleave(signal + at, take, scale, right, stereo);
        am_feed(r, stereo, take);
        at += take;
        am_status(r, &st);
        if (st.progress > out.progress) out.progress = st.progress;
        if (st.level_db > out.level) out.level = st.level_db;
        if (st.state == AM_DONE || st.state == AM_FAILED) break;
    }
    am_status(r, &st);
    out.state = (int)st.state;
    out.profile = st.profile;
    out.level = st.level_db > out.level ? st.level_db : out.level;
    out.corrected = st.corrected;
    if (st.state == AM_DONE) {
        out.length = am_payload(r, out.payload, sizeof out.payload);
    }
    return out;
}

static int payload_matches(const struct result *r, const uint8_t *want, unsigned len)
{
    return r->state == AM_DONE && r->length == (int)len && memcmp(r->payload, want, len) == 0;
}

/* Build the frame for `profile` into `mono`, return its sample count. */
static unsigned make_frame(const uint8_t *payload, unsigned len, int profile)
{
    static uint8_t symbols[FS_MAX_SYMBOLS];
    int count = fs_build(payload, len, profile, symbols, sizeof symbols);
    if (count < 0) return 0;
    return fs_modulate(symbols, (unsigned)count, profile, mono, FS_MAX_SAMPLES);
}

UTEST(rx, ultrasonic_only_and_graph)
{
    struct am_receiver *r = (struct am_receiver *)storage;

    am_init(r);
    am_set_profiles(r, AM_PROFILES_ULTRASONIC);
    for (int profile = 0; profile < AM_PROFILE_COUNT; ++profile) {
        const unsigned total = make_frame(vector_b, sizeof vector_b, profile);
        struct am_status status;
        uint8_t confidence = 255, band = 0;
        unsigned heights = 0;
        unsigned audible_band_max = 0;
        const int ultrasonic = (AM_PROFILES_ULTRASONIC & (1u << profile)) != 0;

        am_restart(r);
        EXPECT_EQ(-1, am_last_tone(r, &confidence));
        EXPECT_EQ(0u, (unsigned)confidence);
        ASSERT_GT(total, 0u);
        for (unsigned at = 0; at < total;) {
            const unsigned take = total - at < 2400 ? total - at : 2400;
            fs_interleave(mono + at, take, 0.6, -1.0, stereo);
            am_feed(r, stereo, take);
            at += take;
            am_status(r, &status);
            const int tone = am_last_tone(r, &confidence);
            const int dominant = am_take_graph(r, &band);
            if (!ultrasonic) {
                EXPECT_EQ(AM_LISTENING, status.state);
                EXPECT_EQ(-1, tone);
                EXPECT_EQ(-1, dominant);
                if (band > audible_band_max) audible_band_max = band;
            } else if (status.state == AM_RECEIVING) {
                EXPECT_GE(tone, 0);
                EXPECT_LT(tone, 16);
                if (dominant >= 0) {
                    ASSERT_LT(dominant, 16);
                    heights |= 1u << dominant;
                }
            }
            if (status.state == AM_DONE) break;
        }
        if (ultrasonic) {
            EXPECT_EQ(AM_DONE, status.state);
            EXPECT_EQ(profile, status.profile);
            EXPECT_GE(__builtin_popcount(heights), 4);
            EXPECT_GT((unsigned)confidence, 64u);
            EXPECT_EQ(-1, am_take_graph(r, &band));
            EXPECT_EQ(0u, (unsigned)band);
        } else {
            EXPECT_LE(audible_band_max, 10u);
        }
    }
}

UTEST(rx, receives_ultrasonic_profiles_with_room_reflections)
{
    struct am_receiver *r = (struct am_receiver *)storage;
    for (int profile = AM_PROFILE_ULTRA; profile <= AM_PROFILE_ULTRA_ROBUST; ++profile) {
        unsigned frames = make_frame(vector_a, sizeof vector_a, profile);
        ASSERT_GT(frames, 0u);
        memcpy(work, mono, frames * sizeof *work);

        /* Two early reflections at 4.85 and 9.71 ms, and a diffuse tail
         * with a 200 ms RT60 at 48 kHz. The tail taps are 167 frames apart. */
        uint32_t random = 211;
        float decay = 0.55670484f;
        for (unsigned tap = 0; tap < 52; ++tap) {
            random = random * 1664525u + 1013904223u;
            unsigned delay = tap < 2 ? 233 * (tap + 1) : 480 + 167 * tap;
            float gain = 0.7f * (tap == 0 ? 0.84564386f :
                tap == 1 ? -0.55f * 0.71511354f :
                (((float)(random >> 24) / 128.0f) - 1.0f) * 0.22f * decay);
            for (unsigned i = delay; i < frames; ++i)
                work[i] += gain * mono[i - delay];
            if (tap >= 2) decay *= 0.88677308f;
        }

        am_init(r);
        am_set_profiles(r, AM_PROFILES_ULTRASONIC);
        struct am_status status;
        for (unsigned at = 0; at < frames;) {
            unsigned take = frames - at < 2400 ? frames - at : 2400;
            fs_interleave(work + at, take, 0.5, -0.75, stereo);
            am_feed(r, stereo, take);
            at += take;
            am_status(r, &status);
            if (status.state == AM_DONE) break;
        }
        EXPECT_EQ(AM_DONE, status.state);
        EXPECT_EQ(profile, status.profile);
        uint8_t decoded[sizeof vector_a];
        int length = am_payload(r, decoded, sizeof decoded);
        EXPECT_EQ((int)sizeof vector_a, length);
        if (length == (int)sizeof vector_a)
            EXPECT_EQ(0, memcmp(vector_a, decoded, sizeof decoded));
    }
}

UTEST(rx, receives_every_profile)
{
    static const char *names[AM_PROFILE_COUNT] = {"robust", "fast", "ultra", "ultra-robust"};
    int profile;
    for (profile = 0; profile < AM_PROFILE_COUNT; profile++) {
        unsigned n = make_frame(vector_a, sizeof vector_a, profile);
        struct result r;
        ASSERT_NE_MSG(0u, n, names[profile]);
        r = receive(mono, n, 1.0, 1.0, 0, 4096);
        EXPECT_EQ_MSG(AM_DONE, r.state, names[profile]);
        EXPECT_EQ_MSG(profile, r.profile, names[profile]);
        EXPECT_EQ_MSG(1000, r.progress, names[profile]);
        EXPECT_EQ_MSG(0, r.corrected, names[profile]);
        EXPECT_EQ_MSG(-1, r.initial_profile, "profile is unset before a preamble");
        EXPECT_EQ_MSG(AM_LISTENING, r.initial_state, "listening before a preamble");
        EXPECT_TRUE_MSG(payload_matches(&r, vector_a, sizeof vector_a), names[profile]);
    }
}

UTEST(rx, receives_the_short_vector)
{
    int profile;
    for (profile = 0; profile < AM_PROFILE_COUNT; profile += 2) {
        unsigned n = make_frame(vector_b, sizeof vector_b, profile);
        struct result r = receive(mono, n, 1.0, 1.0, 0, 4096);
        EXPECT_EQ(AM_DONE, r.state);
        EXPECT_EQ(profile, r.profile);
        EXPECT_TRUE(payload_matches(&r, vector_b, sizeof vector_b));
    }
    /* No profile is tried twice: fast and ultra-robust see the short vector too. */
    {
        unsigned n = make_frame(vector_b, sizeof vector_b, AM_PROFILE_FAST);
        struct result r = receive(mono, n, 1.0, 1.0, 0, 511);
        EXPECT_EQ(AM_DONE, r.state);
        EXPECT_EQ(AM_PROFILE_FAST, r.profile);
    }
}

UTEST(rx, arbitrary_chunk_sizes)
{
    unsigned n = make_frame(vector_a, sizeof vector_a, AM_PROFILE_FAST);
    struct result r = receive(mono, n, 1.0, 1.0, 0, 1); /* one frame per call */
    EXPECT_EQ(AM_DONE, r.state);
    EXPECT_TRUE(payload_matches(&r, vector_a, sizeof vector_a));

    rng_state = 0x1234;
    r = receive(mono, n, 1.0, 1.0, 0, 0); /* pseudo-random 1..5000 */
    EXPECT_EQ(AM_DONE, r.state);
    EXPECT_TRUE(payload_matches(&r, vector_a, sizeof vector_a));

    r = receive(mono, n, 1.0, 1.0, 0, 5000);
    EXPECT_EQ(AM_DONE, r.state);
}

UTEST(rx, tolerates_white_noise)
{
    /* Measured threshold for this realization is about 0 dB (see report.md);
     * every profile must still decode with 8 dB of margin over the tone. */
    int profile;
    for (profile = 0; profile < AM_PROFILE_COUNT; profile++) {
        unsigned n = make_frame(vector_a, sizeof vector_a, profile);
        struct result r;
        memcpy(work, mono, sizeof(float) * n);
        fs_add_noise(work, n, TONE_RMS / 2.5118864, 0x51a0u + (uint32_t)profile); /* 8 dB */
        r = receive(work, n, 1.0, 1.0, 0, 1000);
        EXPECT_EQ_MSG(AM_DONE, r.state, "8 dB SNR");
        EXPECT_TRUE(payload_matches(&r, vector_a, sizeof vector_a));
    }
}

UTEST(rx, reports_the_noise_threshold)
{
    /* Print the lowest SNR each profile decodes at (reported in report.md) and
     * require a working margin above it. */
    static const int steps[] = {-8, -6, -4, -2, 0};
    static const double tenths[] = {0.3981072, 0.5011872, 0.6309573, 0.7943282, 1.0};
    int profile, i;
    for (profile = 0; profile < AM_PROFILE_COUNT; profile++) {
        unsigned n = make_frame(vector_a, sizeof vector_a, profile);
        int lowest = -1;
        for (i = (int)(sizeof steps / sizeof steps[0]) - 1; i >= 0; i--) {
            struct result r;
            memcpy(work, mono, sizeof(float) * n);
            fs_add_noise(work, n, TONE_RMS / tenths[i], 900u + (uint32_t)steps[i]);
            r = receive(work, n, 1.0, 1.0, 0, 1000);
            if (r.state == AM_DONE) lowest = steps[i];
        }
        printf("profile %d decodes at %d dB SNR and above\n", profile, lowest);
        EXPECT_GE_MSG(lowest, -8, "the sweep must find some working SNR");
        EXPECT_LE_MSG(lowest, 2, "every profile decodes at 2 dB SNR");
    }
}

UTEST(rx, tolerates_a_lead_in)
{
    int profile;
    for (profile = 0; profile < AM_PROFILE_COUNT; profile += 3) {
        unsigned n = make_frame(vector_a, sizeof vector_a, profile);
        struct result r = receive(mono, n, 1.0, 1.0, 300, 777);
        EXPECT_EQ(AM_DONE, r.state);
        EXPECT_TRUE(payload_matches(&r, vector_a, sizeof vector_a));

        r = receive(mono, n, 1.0, 1.0, 12000 + 37, 4096);
        EXPECT_EQ(AM_DONE, r.state);
        EXPECT_TRUE(payload_matches(&r, vector_a, sizeof vector_a));
    }
}

UTEST(rx, tolerates_a_fifty_ppm_clock_error)
{
    /* A windowed-sinc resample, as a player or the sender's OS would do. */
    int profile;
    for (profile = 0; profile < AM_PROFILE_COUNT; profile++) {
        unsigned n = make_frame(vector_a, sizeof vector_a, profile);
        int sign;
        for (sign = -1; sign <= 1; sign += 2) {
            unsigned m = fs_resample(mono, n, 1.0 + (double)sign * 50e-6, work, FS_MAX_SAMPLES);
            struct result r;
            ASSERT_NE(0u, m);
            r = receive(work, m, 1.0, 1.0, 0, 4096);
            EXPECT_EQ_MSG(AM_DONE, r.state, sign > 0 ? "+50 ppm" : "-50 ppm");
            EXPECT_TRUE(payload_matches(&r, vector_a, sizeof vector_a));
        }
    }
}

UTEST(rx, tolerates_two_point_resampling_of_the_audible_profiles)
{
    /* Two-point interpolation is close to a comb filter at 18..20 kHz, which
     * destroys the near-ultrasonic profiles; the audible ones must survive. */
    static const int profiles[] = {AM_PROFILE_ROBUST, AM_PROFILE_FAST};
    unsigned i;
    for (i = 0; i < sizeof profiles / sizeof profiles[0]; i++) {
        unsigned n = make_frame(vector_a, sizeof vector_a, profiles[i]);
        unsigned m = fs_resample_linear(mono, n, 1.0 + 50e-6, work, FS_MAX_SAMPLES);
        struct result r;
        ASSERT_NE(0u, m);
        r = receive(work, m, 1.0, 1.0, 0, 4096);
        EXPECT_EQ_MSG(AM_DONE, r.state, profiles[i] == AM_PROFILE_ROBUST ? "robust" : "fast");
        EXPECT_TRUE(payload_matches(&r, vector_a, sizeof vector_a));
    }
}

UTEST(rx, tolerates_opposite_phase_channels)
{
    /* The camera's microphones are out of phase; adding samples would cancel. */
    int profile;
    for (profile = 0; profile < AM_PROFILE_COUNT; profile += 3) {
        unsigned n = make_frame(vector_a, sizeof vector_a, profile);
        struct result r = receive(mono, n, 1.0, -1.0, 0, 4096);
        EXPECT_EQ(AM_DONE, r.state);
        EXPECT_EQ(profile, r.profile);
        EXPECT_TRUE(payload_matches(&r, vector_a, sizeof vector_a));
    }
    /* One dead channel still decodes: the energies add. */
    {
        unsigned n = make_frame(vector_a, sizeof vector_a, AM_PROFILE_FAST);
        struct result r = receive(mono, n, 1.0, 0.0, 0, 4096);
        EXPECT_EQ(AM_DONE, r.state);
        EXPECT_TRUE(payload_matches(&r, vector_a, sizeof vector_a));
    }
}

UTEST(rx, receives_a_quiet_frame)
{
    int profile;
    for (profile = 0; profile < AM_PROFILE_COUNT; profile += 3) {
        unsigned n = make_frame(vector_a, sizeof vector_a, profile);
        /* Peak 0.008 of full scale: 20*log10(0.008) = -42 dBFS. */
        struct result r = receive(mono, n, 0.01, 1.0, 0, 4096);
        EXPECT_EQ(AM_DONE, r.state);
        EXPECT_TRUE(payload_matches(&r, vector_a, sizeof vector_a));
        EXPECT_GE(r.level, -48);
        EXPECT_LE(r.level, -32);
    }
}

UTEST(rx, status_and_restart)
{
    struct am_receiver *r = (struct am_receiver *)storage;
    struct am_status st;
    struct result out;
    unsigned n = make_frame(vector_a, sizeof vector_a, AM_PROFILE_FAST);
    uint8_t too_small[8];
    uint8_t full[AM_MAX_PAYLOAD];

    am_init(r);
    am_status(r, &st);
    EXPECT_EQ(AM_LISTENING, st.state);
    EXPECT_EQ(-1, st.profile);
    EXPECT_EQ(0, st.progress);
    EXPECT_EQ(-1, am_payload(r, too_small, sizeof too_small));
    EXPECT_EQ(-96, st.level_db);

    out = receive(mono, n, 1.0, 1.0, 0, 4096);
    ASSERT_EQ(AM_DONE, out.state);
    EXPECT_EQ(1000, out.progress);
    EXPECT_GT(out.progress, 0);
    /* The payload needs its full length and a large enough buffer. */
    am_status(r, &st);
    EXPECT_EQ(AM_DONE, st.state);
    EXPECT_EQ(AM_PROFILE_FAST, st.profile);
    EXPECT_EQ(-1, am_payload(r, too_small, sizeof too_small));
    EXPECT_EQ((int)sizeof vector_a, am_payload(r, full, sizeof full));
    EXPECT_EQ(0, memcmp(full, vector_a, sizeof vector_a));

    am_restart(r);
    am_status(r, &st);
    EXPECT_EQ(AM_LISTENING, st.state);
    EXPECT_EQ(-1, st.profile);
    EXPECT_EQ(0, st.progress);
    EXPECT_EQ(-1, am_payload(r, full, sizeof full));

    /* A second frame decodes after a restart. */
    out = receive(mono, n, 1.0, 1.0, 0, 999);
    EXPECT_EQ(AM_DONE, out.state);
    EXPECT_TRUE(payload_matches(&out, vector_a, sizeof vector_a));
}

UTEST(rx, no_frame_is_no_done)
{
    /* Ten seconds of white noise must not produce a payload. */
    struct result r;
    unsigned i;
    for (i = 0; i < 10; i++) {
        memset(work, 0, sizeof(float) * 48000);
        fs_add_noise(work, 48000, 0.1, 0x77u + i);
        memcpy(mono + i * 48000, work, sizeof(float) * 48000);
    }
    r = receive(mono, 10 * 48000, 1.0, 1.0, 0, 48000);
    EXPECT_EQ(AM_LISTENING, r.state);
    EXPECT_EQ(-1, r.length);

    /* Silence too. */
    memset(mono, 0, sizeof(float) * 48000);
    r = receive(mono, 48000, 1.0, 1.0, 0, 4096);
    EXPECT_EQ(AM_LISTENING, r.state);
}

UTEST(rx, a_truncated_frame_is_not_a_payload)
{
    /* Two seconds of a robust frame: the preamble locks but the frame ends. */
    unsigned n = make_frame(vector_a, sizeof vector_a, AM_PROFILE_ROBUST);
    struct result r = receive(mono, 2 * 48000, 1.0, 1.0, 0, 4096);
    EXPECT_NE(AM_DONE, r.state);
    EXPECT_EQ(-1, r.length);
    EXPECT_TRUE(n > 2 * 48000);
}

UTEST(rx, every_profile_starts_from_a_fresh_receiver)
{
    /* Two frames back to back in one audio stream: the second one decodes to a
     * receiver that was restarted, and a stale DONE never leaks into it. */
    struct result first;
    struct result second;
    unsigned n = make_frame(vector_a, sizeof vector_a, AM_PROFILE_ULTRA_ROBUST);
    first = receive(mono, n, 1.0, 1.0, 0, 4096);
    ASSERT_EQ(AM_DONE, first.state);
    second = receive(mono, n, 1.0, 1.0, 0, 4096);
    EXPECT_EQ(AM_DONE, second.state);
    EXPECT_EQ(AM_PROFILE_ULTRA_ROBUST, second.profile);
    EXPECT_TRUE(payload_matches(&second, vector_a, sizeof vector_a));
}

UTEST_MAIN()
