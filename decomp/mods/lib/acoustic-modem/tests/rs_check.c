/* Reed-Solomon: GF(256) tables, the SPEC 3 generator polynomials and worked
 * example, and decoding with up to nsym/2 byte errors. The encoder and the
 * syndrome check here come from the test frame source, not from the library. */
#include <string.h>

#include "utest.h"

#include "../am_private.h"
#include "frame_source.h"

static struct am_gf gf;

static void setup(void) { am_gf_init(&gf); }

static uint32_t rng_state = 0x12345678u;

static uint32_t next_random(void)
{
    uint32_t x = rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return rng_state = x;
}

/* 0 when the encoder's generator polynomial matches the SPEC hex string. */
static int generator_matches(const char *hex, int nsym)
{
    uint8_t want[20];
    uint8_t got[20];
    unsigned n = 0, i;
    const char *p = hex;
    int hi = -1;
    while (*p) {
        int d;
        char c = *p++;
        if (c == ' ') continue;
        d = (c <= '9') ? c - '0' : c - 'a' + 10;
        if (hi < 0) hi = d;
        else {
            want[n++] = (uint8_t)((hi << 4) | d);
            hi = -1;
        }
    }
    if (n != (unsigned)nsym + 1) return -1;
    if (fs_generator(nsym, got) != 0) return -2;
    for (i = 0; i < n; i++)
        if (want[i] != got[i]) return (int)i + 1;
    return 0;
}

UTEST(rs, gf_tables)
{
    int i;
    setup();
    EXPECT_EQ(1, gf.exp[0]);
    EXPECT_EQ(2, gf.exp[1]);
    EXPECT_EQ(4, gf.exp[2]);
    EXPECT_EQ(0x1d, gf.exp[8]);
    EXPECT_EQ(0x3a, gf.exp[9]);
    EXPECT_EQ(142, gf.exp[254]);
    for (i = 0; i < 255; i++) EXPECT_EQ(i, gf.log[gf.exp[i]]);
}

UTEST(rs, generator_polynomials_match_spec)
{
    EXPECT_EQ(0, generator_matches("01 0f 36 78 40", 4));
    EXPECT_EQ(0, generator_matches("01 3f 01 da 20 e3 26", 6));
    EXPECT_EQ(0, generator_matches("01 ff 0b 51 36 ef ad c8 18", 8));
    EXPECT_EQ(0, generator_matches("01 d8 c2 9f 6f c7 5e 5f 71 9d c1", 10));
    EXPECT_EQ(0, generator_matches("01 44 77 43 76 dc 1f 07 54 5c 7f d5 61", 12));
    EXPECT_EQ(0, generator_matches("01 0e 36 72 46 ae 97 2b 9e c3 7f a6 d2 ea a3", 14));
    EXPECT_EQ(0, generator_matches("01 ef fb b7 71 95 af c7 d7 f0 dc 49 52 ad 4b 20 43 d9 92", 18));
}

UTEST(rs, spec_worked_example)
{
    static const uint8_t message[2] = {0x01, 0x32};
    static const uint8_t codeword[6] = {0x01, 0x32, 0x70, 0xf2, 0x4a, 0xfb};
    uint8_t got[6];
    int corrected = -1;
    setup();
    ASSERT_EQ(0, fs_rs_encode(message, 2, 4, got));
    EXPECT_MEMEQ(codeword, got, sizeof codeword);
    ASSERT_EQ(0, am_rs_decode(&gf, got, 6, 4, &corrected));
    EXPECT_MEMEQ(message, got, 2);
    EXPECT_EQ(0, corrected);
}

UTEST(rs, decodes_the_spec_header_codewords)
{
    uint8_t a[6] = {0x01, 0x40, 0x84, 0x56, 0xb9, 0x2a};
    uint8_t b[6] = {0x01, 0x32, 0x70, 0xf2, 0x4a, 0xfb};
    int corrected = -1;
    setup();
    ASSERT_EQ(0, am_rs_decode(&gf, a, 6, 4, &corrected));
    EXPECT_EQ(0x01, a[0]);
    EXPECT_EQ(64, a[1]);
    EXPECT_EQ(0, corrected);
    ASSERT_EQ(0, am_rs_decode(&gf, b, 6, 4, &corrected));
    EXPECT_EQ(0x01, b[0]);
    EXPECT_EQ(50, b[1]);
    EXPECT_EQ(0, corrected);
}

UTEST(rs, accepts_a_clean_codeword)
{
    uint8_t message[66];
    uint8_t codeword[84];
    int corrected = -1;
    unsigned i;
    setup();
    for (i = 0; i < sizeof message; i++) message[i] = (uint8_t)(i * 7 + 1);
    ASSERT_EQ(0, fs_rs_encode(message, 66, 18, codeword));
    ASSERT_EQ(0, am_rs_decode(&gf, codeword, 84, 18, &corrected));
    EXPECT_EQ(0, corrected);
    EXPECT_MEMEQ(message, codeword, sizeof message);
}

UTEST(rs, corrects_up_to_half_the_parity)
{
    static const int nsyms[] = {4, 6, 8, 10, 12, 14, 18};
    unsigned s;
    setup();
    for (s = 0; s < sizeof nsyms / sizeof nsyms[0]; s++) {
        int nsym = nsyms[s];
        int message_bytes = 84 - nsym;
        int errors, trial;
        for (trial = 0; trial < 8; trial++) {
            uint8_t message[84];
            uint8_t codeword[84];
            uint8_t synd[18];
            int corrected = -1;
            int i;
            unsigned seed = rng_state;
            for (i = 0; i < message_bytes; i++) message[i] = (uint8_t)next_random();
            ASSERT_EQ(0, fs_rs_encode(message, message_bytes, nsym, codeword));
            for (errors = 1; errors <= nsym / 2; errors++) {
                uint8_t trial_word[84];
                int places[18];
                int used = 0;
                rng_state = seed + (uint32_t)(errors * 7919) + (uint32_t)trial;
                memcpy(trial_word, codeword, (size_t)(message_bytes + nsym));
                while (used < errors) {
                    int at = (int)(next_random() % (uint32_t)(message_bytes + nsym));
                    uint8_t value = (uint8_t)(next_random() | 1);
                    int k, seen = 0;
                    for (k = 0; k < used; k++)
                        if (places[k] == at) seen = 1;
                    if (seen) continue;
                    places[used++] = at;
                    trial_word[at] ^= value;
                }
                corrected = -1;
                ASSERT_EQ_MSG(0, am_rs_decode(&gf, trial_word, message_bytes + nsym, nsym, &corrected),
                              "decode must succeed within capacity");
                EXPECT_EQ(errors, corrected);
                EXPECT_MEMEQ(message, trial_word, (unsigned)message_bytes);
                fs_syndromes(trial_word, message_bytes + nsym, nsym, synd);
                for (i = 0; i < nsym; i++) EXPECT_EQ(0, synd[i]);
            }
        }
    }
}

UTEST(rs, a_successful_decode_always_has_zero_syndromes)
{
    /* Beyond nsym/2 the decoder may fail; if it reports success the word must
     * at least be a valid codeword, never a silently broken one. */
    int nsym, trial;
    setup();
    for (nsym = 4; nsym <= 18; nsym += 2) {
        int message_bytes = 84 - nsym;
        for (trial = 0; trial < 40; trial++) {
            uint8_t message[84];
            uint8_t codeword[84];
            uint8_t synd[18];
            int corrected = -1;
            int i;
            for (i = 0; i < message_bytes; i++) message[i] = (uint8_t)next_random();
            ASSERT_EQ(0, fs_rs_encode(message, message_bytes, nsym, codeword));
            for (i = 0; i < nsym / 2 + 1; i++)
                codeword[next_random() % (uint32_t)(message_bytes + nsym)] ^= (uint8_t)(next_random() | 1);
            if (am_rs_decode(&gf, codeword, message_bytes + nsym, nsym, &corrected) == 0) {
                fs_syndromes(codeword, message_bytes + nsym, nsym, synd);
                for (i = 0; i < nsym; i++) EXPECT_EQ(0, synd[i]);
            }
        }
    }
}

UTEST(rs, rejects_a_truncated_codeword)
{
    uint8_t codeword[6] = {0x01, 0x32, 0x70, 0xf2, 0x4a, 0xfb};
    int corrected = -1;
    setup();
    EXPECT_NE(0, am_rs_decode(&gf, codeword, 4, 4, &corrected));
    EXPECT_NE(0, am_rs_decode(&gf, codeword, 6, 0, &corrected));
    EXPECT_NE(0, am_rs_decode(&gf, codeword, 6, 19, &corrected));
}

UTEST_MAIN()
