/* The test frame source against the SPEC section 6 vectors: frame symbols for
 * all four profiles and both example payloads, the header and body parity, and
 * the waveform spot values of SPEC 1.4. When these match, the receiver is
 * being fed exactly what the reference produces. */
#include <string.h>

#include "utest.h"

#include "acoustic_modem.h"
#include "frame_source.h"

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

/* SPEC 6.2, vector A. */
static const char *frame_a[AM_PROFILE_COUNT] = {
    "289c4eafd763b15001408456b92a01b00d4b6f64616368726f6d65203634b10c"
    "50686f746f67726170686572010302010301050206fb0700080209020a010bfe"
    "52ffff54c80055800c563c0013ffe051877a60b6b6d6d36fd8dfcb862773ad43"
    "7f72",
    "289c4eafd763b15001408456b92a01b00d4b6f64616368726f6d65203634b10c"
    "50686f746f67726170686572010302010301050206fb0700080209020a010bfe"
    "52ffff54c80055800c563c0013ffe05140a4bb2a4d617199259e",
    "289c4eafd763b15001408456b92a01b00d4b6f64616368726f6d65203634b10c"
    "50686f746f67726170686572010302010301050206fb0700080209020a010bfe"
    "52ffff54c80055800c563c0013ffe05133b1c756053836069302f772",
    "289c4eafd763b15001408456b92a01b00d4b6f64616368726f6d65203634b10c"
    "50686f746f67726170686572010302010301050206fb0700080209020a010bfe"
    "52ffff54c80055800c563c0013ffe05133b1c756053836069302f772",
};

/* SPEC 6.3, vector B. */
static const char *frame_b[AM_PROFILE_COUNT] = {
    "289c4eafd763b150013270f24afb01b00d4b6f64616368726f6d652036340103"
    "02010301050206fb0700080209020a010bfe52ffff54c80055800c563c0013ff"
    "1fc0a858c38916eec174d6736b9c014a",
    "289c4eafd763b150013270f24afb01b00d4b6f64616368726f6d652036340103"
    "02010301050206fb0700080209020a010bfe52ffff54c80055800c563c0013ff"
    "1fc043bc7be688afb61d",
    "289c4eafd763b150013270f24afb01b00d4b6f64616368726f6d652036340103"
    "02010301050206fb0700080209020a010bfe52ffff54c80055800c563c0013ff"
    "1fc056c683005024b5ef36e5",
    "289c4eafd763b150013270f24afb01b00d4b6f64616368726f6d652036340103"
    "02010301050206fb0700080209020a010bfe52ffff54c80055800c563c0013ff"
    "1fc056c683005024b5ef36e5",
};

/* SPEC 2.4 and 6.2/6.3: symbols and samples per profile. */
static const unsigned symbols_a[AM_PROFILE_COUNT] = {196, 180, 184, 184};
static const unsigned samples_b[AM_PROFILE_COUNT] = {310720, 137664, 140736, 296384};
static const unsigned symbols_b[AM_PROFILE_COUNT] = {160, 148, 152, 152};

static uint8_t symbols[FS_MAX_SYMBOLS];
static float waveform[FS_MAX_SAMPLES];

/* 0 when the built frame matches the SPEC symbol string, else the first
 * mismatching symbol (1-based) or -1. */
static int frame_matches(const uint8_t *payload, unsigned len, int profile, const char *hex,
                         unsigned expected)
{
    int count = fs_build(payload, len, profile, symbols, sizeof symbols);
    if (count < 0 || (unsigned)count != expected) return -1;
    return fs_symbols_match(symbols, (unsigned)count, hex);
}

UTEST(frame, vector_a_symbols)
{
    int profile;
    for (profile = 0; profile < AM_PROFILE_COUNT; profile++) {
        EXPECT_EQ_MSG(0, frame_matches(vector_a, sizeof vector_a, profile, frame_a[profile],
                                       symbols_a[profile]),
                      "vector A frame symbols");
    }
}

UTEST(frame, vector_b_symbols)
{
    int profile;
    for (profile = 0; profile < AM_PROFILE_COUNT; profile++) {
        EXPECT_EQ_MSG(0, frame_matches(vector_b, sizeof vector_b, profile, frame_b[profile],
                                       symbols_b[profile]),
                      "vector B frame symbols");
    }
}

UTEST(frame, samples_and_durations)
{
    int profile;
    for (profile = 0; profile < AM_PROFILE_COUNT; profile++) {
        int count = fs_build(vector_b, sizeof vector_b, profile, symbols, sizeof symbols);
        unsigned total;
        ASSERT_EQ((int)symbols_b[profile], count);
        total = fs_modulate(symbols, (unsigned)count, profile, waveform, FS_MAX_SAMPLES);
        EXPECT_EQ(samples_b[profile], total);
        EXPECT_EQ((unsigned)FS_LEAD * 2 +
                      symbols_b[profile] * fs_profiles[profile].symbol_blocks * 128,
                  total);
    }
}

UTEST(frame, header_codewords)
{
    static const uint8_t header_a[6] = {0x01, 0x40, 0x84, 0x56, 0xb9, 0x2a};
    static const uint8_t header_b[6] = {0x01, 0x32, 0x70, 0xf2, 0x4a, 0xfb};
    uint8_t codeword[8];
    uint8_t header[2] = {1, (uint8_t)sizeof vector_a};
    ASSERT_EQ(0, fs_rs_encode(header, 2, 4, codeword));
    EXPECT_MEMEQ(header_a, codeword, 6);
    header[1] = (uint8_t)sizeof vector_b;
    ASSERT_EQ(0, fs_rs_encode(header, 2, 4, codeword));
    EXPECT_MEMEQ(header_b, codeword, 6);
}

UTEST(frame, body_parity_bytes)
{
    static const uint8_t robust_a[] = {0x87, 0x7a, 0x60, 0xb6, 0xb6, 0xd6, 0xd3, 0x6f,
                                       0xd8, 0xdf, 0xcb, 0x86, 0x27, 0x73, 0xad, 0x43,
                                       0x7f, 0x72};
    static const uint8_t fast_a[] = {0x40, 0xa4, 0xbb, 0x2a, 0x4d, 0x61, 0x71, 0x99, 0x25, 0x9e};
    static const uint8_t ultra_a[] = {0x33, 0xb1, 0xc7, 0x56, 0x05, 0x38, 0x36, 0x06, 0x93, 0x02, 0xf7, 0x72};
    static const uint8_t robust_b[] = {0xa8, 0x58, 0xc3, 0x89, 0x16, 0xee, 0xc1,
                                       0x74, 0xd6, 0x73, 0x6b, 0x9c, 0x01, 0x4a};
    uint8_t body[sizeof vector_a + 2];
    uint8_t codeword[sizeof body + 18];
    uint16_t crc = fs_crc16(vector_a, sizeof vector_a);
    unsigned n = sizeof vector_a + 2;

    memcpy(body, vector_a, sizeof vector_a);
    body[sizeof vector_a] = (uint8_t)(crc >> 8);
    body[sizeof vector_a + 1] = (uint8_t)crc;
    ASSERT_EQ(0, fs_rs_encode(body, (int)n, 18, codeword));
    EXPECT_MEMEQ(robust_a, codeword + n, 18);
    ASSERT_EQ(0, fs_rs_encode(body, (int)n, 10, codeword));
    EXPECT_MEMEQ(fast_a, codeword + n, 10);
    ASSERT_EQ(0, fs_rs_encode(body, (int)n, 12, codeword));
    EXPECT_MEMEQ(ultra_a, codeword + n, 12);

    crc = fs_crc16(vector_b, sizeof vector_b);
    n = sizeof vector_b + 2;
    memcpy(body, vector_b, sizeof vector_b);
    body[sizeof vector_b] = (uint8_t)(crc >> 8);
    body[sizeof vector_b + 1] = (uint8_t)crc;
    ASSERT_EQ(0, fs_rs_encode(body, (int)n, 14, codeword));
    EXPECT_MEMEQ(robust_b, codeword + n, 14);
}

UTEST(frame, preamble_is_the_costas_array)
{
    int profile;
    ASSERT_EQ(180, fs_build(vector_a, sizeof vector_a, AM_PROFILE_FAST, symbols, sizeof symbols));
    EXPECT_EQ(2, symbols[0]);
    EXPECT_EQ(8, symbols[1]);
    EXPECT_EQ(9, symbols[2]);
    EXPECT_EQ(12, symbols[3]);
    EXPECT_EQ(0, symbols[15]);
    for (profile = 1; profile < AM_PROFILE_COUNT; profile++) {
        ASSERT_EQ((int)symbols_a[profile],
                  fs_build(vector_a, sizeof vector_a, profile, symbols, sizeof symbols));
        EXPECT_EQ(2, symbols[0]);
        EXPECT_EQ(15, symbols[7]);
        EXPECT_EQ(0, symbols[15]);
    }
}

UTEST(frame, waveform_spot_values)
{
    static const unsigned at[] = {12000, 12001, 12002, 12048, 12095, 12096, 12769};
    static const double fast[] = {0.0, 0.000062169, 0.000475807, 0.4,
                                  0.232165573, 0.0, 0.000118984};
    static const double ultra[] = {0.0, 0.000151438, -0.000856431, 0.0,
                                   -0.565533987, 0.0, 0.000127578};
    unsigned i;

    ASSERT_EQ(180, fs_build(vector_a, sizeof vector_a, AM_PROFILE_FAST, symbols, sizeof symbols));
    ASSERT_EQ(162240u, fs_modulate(symbols, 180, AM_PROFILE_FAST, waveform, FS_MAX_SAMPLES));
    for (i = 0; i < sizeof at / sizeof at[0]; i++)
        EXPECT_NEAR_MSG(fast[i], (double)waveform[at[i]], 1e-6, "fast spot value");

    ASSERT_EQ(184, fs_build(vector_a, sizeof vector_a, AM_PROFILE_ULTRA, symbols, sizeof symbols));
    ASSERT_EQ(165312u, fs_modulate(symbols, 184, AM_PROFILE_ULTRA, waveform, FS_MAX_SAMPLES));
    for (i = 0; i < sizeof at / sizeof at[0]; i++)
        EXPECT_NEAR_MSG(ultra[i], (double)waveform[at[i]], 1e-6, "ultra spot value");
}

UTEST(frame, waveform_energy)
{
    double sum = 0.0;
    unsigned n, i;
    ASSERT_EQ(180, fs_build(vector_a, sizeof vector_a, AM_PROFILE_FAST, symbols, sizeof symbols));
    n = fs_modulate(symbols, 180, AM_PROFILE_FAST, waveform, FS_MAX_SAMPLES);
    for (i = 0; i < n; i++) sum += (double)waveform[i] * (double)waveform[i];
    EXPECT_NEAR_MSG(37267.127341, sum, 0.05, "fast energy");
    ASSERT_EQ(184, fs_build(vector_a, sizeof vector_a, AM_PROFILE_ULTRA, symbols, sizeof symbols));
    n = fs_modulate(symbols, 184, AM_PROFILE_ULTRA, waveform, FS_MAX_SAMPLES);
    sum = 0.0;
    for (i = 0; i < n; i++) sum += (double)waveform[i] * (double)waveform[i];
    EXPECT_NEAR_MSG(38095.350743, sum, 0.05, "ultra energy");
}

UTEST(frame, silence_edges_and_symbol_length)
{
    ASSERT_EQ(180, fs_build(vector_a, sizeof vector_a, AM_PROFILE_FAST, symbols, sizeof symbols));
    ASSERT_EQ(162240u, fs_modulate(symbols, 180, AM_PROFILE_FAST, waveform, FS_MAX_SAMPLES));
    /* 0.25 s of silence, then the faded symbols, then 0.25 s again. */
    EXPECT_EQ(0.0f, waveform[0]);
    EXPECT_EQ(0.0f, waveform[12000 - 1]);
    EXPECT_EQ(0.0f, waveform[12000 - 2]);
    EXPECT_EQ(0.0f, waveform[12000]);
    EXPECT_NE(0.0f, waveform[12048]);
    EXPECT_EQ(0.0f, waveform[12096]); /* first sample of symbol 1: sin(0) */
    EXPECT_NE(0.0f, waveform[12097]);
    EXPECT_EQ(0.0f, waveform[12000 + 767]); /* symbol 0 ends on ramp[0] */
    EXPECT_EQ(0.0f, waveform[162240 - 1]);
    EXPECT_EQ(0.0f, waveform[12000 + 180 * 768 - 1]); /* last symbol ends on ramp[0] */
}

UTEST_MAIN()
