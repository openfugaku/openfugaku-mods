/* Song mode (SONG.md) through the public interface: the Kodachrome 64 song
 * bits, synthesised in each of the four styles as a plain lead with a pad
 * under it, noise and opposite-phase channels, must decode to the recipe's
 * payload. The bits and candidates are the ones tools/recipe-sound/song.ts
 * produces (tests/song.test.ts checks the same vector there). */
#include <math.h>
#include <string.h>

#include "utest.h"

#include "acoustic_song.h"

static uint64_t storage[16384];
static int16_t audio[2 * 48000 * 40];

static const char kodachrome_bits[] =
    "0001110000101001001101000011001000100001000000000001110000101110100101111001101101110110"
    "001010110010100110011101111100000011101111100100000000011101010110";

static const uint8_t kodachrome_payload[] = {
    0x01, 0xb0, 0x0d, 0x4b, 0x6f, 0x64, 0x61, 0x63, 0x68, 0x72, 0x6f, 0x6d, 0x65, 0x20, 0x36, 0x34,
    0x01, 0x03, 0x02, 0x02, 0x03, 0x01, 0x05, 0x00, 0x06, 0xfd, 0x07, 0x04, 0x08, 0x02, 0x09, 0x00,
    0x0a, 0x00, 0x0b, 0xfe, 0x0d, 0x00, 0x0f, 0x00,
};

static const uint8_t scale[AS_STYLE_COUNT][10] = {
    {74, 76, 78, 81, 83, 86, 88, 90, 93, 95},
    {69, 72, 74, 76, 79, 81, 84, 86, 88, 91},
    {74, 77, 79, 81, 84, 86, 89, 91, 93, 96},
    {67, 69, 71, 74, 76, 79, 81, 83, 86, 88},
};
static const uint8_t rhythm[AS_STYLE_COUNT][7] = {
    {1, 1, 1, 1, 1, 1, 2}, {1, 1, 1, 1, 2, 1, 1}, {2, 1, 1, 1, 1, 1, 1}, {1, 1, 2, 1, 1, 1, 1},
};
static const uint8_t motif[AS_STYLE_COUNT][7] = {
    {0, 2, 4, 5, 4, 2, 1}, {5, 3, 4, 2, 1, 0, 2}, {2, 3, 4, 3, 2, 1, 0}, {0, 1, 2, 4, 5, 7, 5},
};

static uint32_t seed = 12345u;
static float noise(void)
{
    seed = seed * 1103515245u + 12345u;
    return ((int)(seed >> 16 & 0xffffu) - 32768) / 32768.0f;
}

static void tone(float *mono, unsigned frames, float start, float length, int midi, float amp)
{
    const float f = 440.0f * powf(2.0f, (midi - 69) / 12.0f);
    const unsigned a = (unsigned)(start * 48000.0f), n = (unsigned)(length * 48000.0f);
    for (unsigned i = 0; i < n && a + i < frames; ++i) {
        const float t = i / 48000.0f, env = fminf(1.0f, t / 0.02f) * fminf(1.0f, (n - i) / 960.0f);
        mono[a + i] += amp * env * (sinf(6.2831853f * f * t) + 0.1f * sinf(12.566371f * f * t));
    }
}

static float mono[48000 * 40];

/* The song of `bits` in `style`; returns the frames written. */
static unsigned synthesise(int style, const char *bits, unsigned count)
{
    const unsigned lead = 24000;
    unsigned slots[7], e = 0;
    for (unsigned k = 0; k < 7; ++k) { slots[k] = e; e += rhythm[style][k]; }
    const unsigned frames = sizeof mono / sizeof mono[0];
    memset(mono, 0, sizeof mono);
    for (unsigned k = 0; k < 7; ++k)
        tone(mono, frames, 0.5f + as_eighth_ms(style, slots[k]) / 1000.0f,
             (as_eighth_ms(style, slots[k] + rhythm[style][k]) - as_eighth_ms(style, slots[k])) / 1000.0f - 0.01f,
             scale[style][motif[style][k]], 0.3f);
    int prev = motif[style][6];
    for (unsigned j = 0; j < count / 2; ++j) {
        const unsigned bar = 1 + j / 7, slot = j % 7, at = bar * 8 + slots[slot];
        uint8_t c[4];
        as_candidates(style, prev, slot, bar, c);
        prev = c[(bits[2 * j] - '0') * 2 + (bits[2 * j + 1] - '0')];
        tone(mono, frames, 0.5f + as_eighth_ms(style, at) / 1000.0f,
             (as_eighth_ms(style, at + rhythm[style][slot]) - as_eighth_ms(style, at)) / 1000.0f - 0.01f,
             scale[style][prev], 0.3f);
    }
    const unsigned bars = count / 14, end = lead + 48 * as_eighth_ms(style, (bars + 2) * 8) + 72000;
    for (unsigned b = 0; b < bars + 2; ++b) /* a pad under the lead */
        tone(mono, frames, 0.5f + as_eighth_ms(style, 8 * b) / 1000.0f,
             (as_eighth_ms(style, 8 * b + 8) - as_eighth_ms(style, 8 * b)) / 1000.0f, 57 + (int)(b % 3), 0.08f);
    for (unsigned i = 0; i < end; ++i) {
        const float v = 32767.0f * (0.25f * mono[i] + 0.003f * noise());
        audio[2 * i] = (int16_t)v;
        audio[2 * i + 1] = (int16_t)-v;
    }
    return end;
}

static int run(int style, const char *bits, struct as_status *status, uint8_t *payload)
{
    struct as_receiver *r = (struct as_receiver *)storage;
    const unsigned frames = synthesise(style, bits, (unsigned)strlen(bits));
    as_init(r);
    for (unsigned i = 0; i < frames; i += 1111)
        as_feed(r, audio + 2 * i, frames - i < 1111 ? frames - i : 1111);
    as_status(r, status);
    return as_payload(r, payload, AS_MAX_PAYLOAD);
}

UTEST(song, storage_fits)
{
    ASSERT_LE(as_receiver_size(), sizeof storage);
}

UTEST(song, candidates_match_the_sender)
{
    /* The same calls as tools/recipe-sound/tests/song.test.ts. */
    uint8_t c[4];
    as_candidates(AS_STYLE_CHROME, 1, 0, 1, c);
    ASSERT_EQ(c[0], 1); ASSERT_EQ(c[1], 3); ASSERT_EQ(c[2], 6); ASSERT_EQ(c[3], 8);
    as_candidates(AS_STYLE_CHROME, 3, 2, 1, c);
    ASSERT_EQ(c[0], 2); ASSERT_EQ(c[1], 3); ASSERT_EQ(c[2], 4); ASSERT_EQ(c[3], 6);
    as_candidates(AS_STYLE_CHROME, 0, 1, 1, c); /* the range edge fills with nearest */
    ASSERT_EQ(c[0], 0); ASSERT_EQ(c[1], 1); ASSERT_EQ(c[2], 2); ASSERT_EQ(c[3], 3);
    as_candidates(AS_STYLE_MONO, 9, 6, 3, c);
    ASSERT_EQ(c[0], 6); ASSERT_EQ(c[1], 7); ASSERT_EQ(c[2], 8); ASSERT_EQ(c[3], 9);
}

UTEST(song, total_bits)
{
    uint8_t bits[sizeof kodachrome_bits];
    for (unsigned i = 0; i < sizeof kodachrome_bits - 1; ++i) bits[i] = (uint8_t)(kodachrome_bits[i] - '0');
    ASSERT_EQ(as_total_bits(bits, 51), 0u);
    ASSERT_EQ(as_total_bits(bits, 52), 0u); /* the name's length is not in yet */
    ASSERT_EQ(as_total_bits(bits, 56), 154u);
}

UTEST(song, every_style_decodes_kodachrome)
{
    for (int style = 0; style < AS_STYLE_COUNT; ++style) {
        struct as_status status;
        uint8_t payload[AS_MAX_PAYLOAD];
        const int length = run(style, kodachrome_bits, &status, payload);
        EXPECT_EQ(status.style, style);
        EXPECT_EQ((int)status.state, (int)AS_DONE);
        EXPECT_EQ(status.data_notes, 77u);
        EXPECT_EQ(status.notes, 86u);
        ASSERT_EQ(length, (int)sizeof kodachrome_payload);
        ASSERT_EQ(memcmp(payload, kodachrome_payload, sizeof kodachrome_payload), 0);
    }
}

UTEST(song, one_flipped_bit_fails_the_check)
{
    char bits[sizeof kodachrome_bits];
    memcpy(bits, kodachrome_bits, sizeof bits);
    bits[70] = bits[70] == '0' ? '1' : '0';
    struct as_status status;
    uint8_t payload[AS_MAX_PAYLOAD];
    ASSERT_EQ(run(AS_STYLE_MONO, bits, &status, payload), -1);
    ASSERT_EQ((int)status.state, (int)AS_FAILED);
    ASSERT_EQ((int)status.failure, (int)AS_FAIL_CHECK);
}

UTEST(song, silence_never_locks)
{
    struct as_receiver *r = (struct as_receiver *)storage;
    struct as_status status;
    as_init(r);
    for (unsigned i = 0; i < 48000 * 10; ++i) audio[2 * (i % 48000)] = audio[2 * (i % 48000) + 1] = (int16_t)(300.0f * noise());
    for (unsigned s = 0; s < 10; ++s) as_feed(r, audio, 48000);
    as_status(r, &status);
    ASSERT_EQ((int)status.state, (int)AS_LISTENING);
}

UTEST_MAIN();
