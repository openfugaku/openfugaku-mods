#include "x70_vectors.h"
#include "utest.h"
#include <stdint.h>
#include <string.h>

/* Two paths, including an aligned segment count followed by its padding word.
 * The second path's paint reference catches a reader that skips that word. */
static unsigned int fixture(uint32_t *words)
{
    unsigned int i;
    uint32_t *plate, *ink;
    memset(words, 0, 512);
    words[0] = 0x46465647u;
    words[4] = 56;
    words[5] = 2;
    words[6] = 3;
    for (i = 0; i < 3; ++i) {
        uint32_t *paint = words + 14 + i * 9;
        paint[1] = 0x1b00u;
        paint[5] = 0x3f800000u;
    }
    words[14 + 2 * 9 + 2] = 0x3f800000u;
    words[14 + 2 * 9 + 3] = 0x3f800000u;
    words[14 + 2 * 9 + 4] = 0x3f800000u;
    plate = words + 41;
    plate[0] = 2;
    plate[4] = 2;
    plate[11] = 5;
    plate[12] = 32;
    ink = plate + 23;
    ink[0] = 1;
    ink[3] = 1;
    ink[11] = 4;
    ink[12] = 8;
    return (64 + 13 + 2 + 2) * 4;
}

UTEST(artwork, geometry_and_palettes)
{
    uint32_t source[128], original[128], output[128];
    unsigned int bytes = fixture(source);
    const void *prepared = 0;
    memcpy(original, source, sizeof source);
    memset(output, 0, sizeof output);
    ASSERT_EQ(0, x70_vectors_prepare_key(source, output, bytes, &prepared));
    EXPECT_TRUE(prepared == output);
    EXPECT_EQ(0x3f800000u, output[16]);
    EXPECT_EQ(0x3f800000u, output[25]);
    EXPECT_EQ(0u, output[34]);
    EXPECT_EQ(0, memcmp(source + 41, output + 41, bytes - 164));
    EXPECT_EQ(0, memcmp(original, source, sizeof source));
    ASSERT_EQ(0, x70_vectors_prepare_mask(source, output, bytes, &prepared));
    EXPECT_EQ(0u, output[41]);
    EXPECT_EQ(0, memcmp(source + 42, output + 42, bytes - 168));
    EXPECT_EQ(0x3f800000u, output[16]);
    EXPECT_EQ(0x3f800000u, output[25]);
    EXPECT_EQ(0x3f800000u, output[34]);
    EXPECT_EQ(0x3f800000u, output[19]);
    EXPECT_EQ(0, memcmp(original, source, sizeof source));
}

UTEST(artwork, mask_drops_the_red_outline)
{
    uint32_t source[128], output[128];
    unsigned int bytes = fixture(source);
    const void *prepared = 0;
    source[16] = 0x3f800000u; /* paint 0: pure red, the outline stroke */
    ASSERT_EQ(0, x70_vectors_prepare_mask(source, output, bytes, &prepared));
    EXPECT_EQ(0u, output[19]);          /* red outline: transparent */
    EXPECT_EQ(0x3f800000u, output[16]);
    EXPECT_EQ(0x3f800000u, output[28]); /* black fill: opaque white */
    EXPECT_EQ(0x3f800000u, output[25]);
}

static unsigned int float_bits(float value)
{
    union { float value; unsigned int bits; } word;
    word.value = value;
    return word.bits;
}

UTEST(artwork, paints_take_the_places_colors)
{
    uint32_t source[128], original[128], output[128];
    unsigned int bytes = fixture(source), i;
    const void *prepared = 0;
    static const struct x70_vector_paints paints = {
        .black = {1, 2, 3, 4},
        .white = {5, 6, 7, 8},
        .red = {9, 10, 11, 12},
    };
    /* The template's authored placeholders: exact black, white and red. */
    source[14 + 9 + 2] = source[14 + 9 + 3] = source[14 + 9 + 4] = 0x3f800000u;
    source[14 + 18 + 2] = 0x3f800000u;
    source[14 + 18 + 3] = source[14 + 18 + 4] = 0;
    memcpy(original, source, sizeof source);
    memset(output, 0, sizeof output);
    ASSERT_EQ(0, x70_vectors_prepare_paints(source, output, bytes, &prepared, &paints));
    EXPECT_TRUE(prepared == output);
    for (i = 0; i < 3; ++i) {
        const struct x70_vector_color *color = i == 0 ? &paints.black :
            i == 1 ? &paints.white : &paints.red;
        EXPECT_EQ(float_bits((float)color->r * (1.0f / 255.0f)), output[14 + i * 9 + 2]);
        EXPECT_EQ(float_bits((float)color->g * (1.0f / 255.0f)), output[14 + i * 9 + 3]);
        EXPECT_EQ(float_bits((float)color->b * (1.0f / 255.0f)), output[14 + i * 9 + 4]);
        EXPECT_EQ(float_bits((float)color->a * (1.0f / 255.0f)), output[14 + i * 9 + 5]);
        EXPECT_EQ(0x1b00u, output[14 + i * 9 + 1]);
    }
    /* A transparent white hides the bounds plate without touching its path. */
    const struct x70_vector_paints clear = {
        .black = {1, 2, 3, 4}, .white = {5, 6, 7, 0}, .red = {9, 10, 11, 12},
    };
    ASSERT_EQ(0, x70_vectors_prepare_paints(source, output, bytes, &prepared, &clear));
    EXPECT_EQ(0u, output[14 + 9 + 5]);
    EXPECT_EQ(2u, output[41]);
    EXPECT_EQ(0, memcmp(source + 41, output + 41, bytes - 164));
    EXPECT_EQ(0, memcmp(original, source, sizeof source));
    /* A paint with any other color is authored artwork and keeps it. */
    fixture(source);
    source[14 + 2] = 0x3f000000u;
    ASSERT_EQ(0, x70_vectors_prepare_paints(source, output, bytes, &prepared, &paints));
    EXPECT_EQ(0x3f000000u, output[14 + 2]);
    EXPECT_EQ(0u, output[14 + 3]);
    EXPECT_EQ(float_bits(2.0f * (1.0f / 255.0f)), output[14 + 9 + 3]);
    EXPECT_EQ(float_bits(6.0f * (1.0f / 255.0f)), output[14 + 18 + 3]);
}

UTEST(artwork, ink_keeps_every_path)
{
    uint32_t source[128], output[128];
    unsigned int bytes = fixture(source);
    const void *prepared = 0;
    source[16] = 0x3f800000u; /* paint 0: pure red, the outline stroke */
    ASSERT_EQ(0, x70_vectors_prepare_ink(source, output, bytes, &prepared));
    EXPECT_TRUE(prepared == output);
    EXPECT_EQ(0, memcmp(source + 41, output + 41, bytes - 164)); /* every path kept */
    EXPECT_EQ(0u, output[19]);          /* red outline: transparent */
    EXPECT_EQ(0x3f800000u, output[16]);
    EXPECT_EQ(0x3f800000u, output[28]); /* black fill: opaque white */
    EXPECT_EQ(0x3f800000u, output[25]);
}

UTEST(artwork, ink_paints_the_stock_plate_template)
{
    /* lib/resources/plate_icon.py: one even-odd path, the plate with the
     * pictogram cut out, and one black paint. The mask rejects it (its first
     * path is not the bounds plate) and the ink keeps it as the picture. */
    uint32_t source[128], output[128];
    unsigned int bytes = fixture(source);
    const void *prepared = source;
    source[5] = 1;
    source[41 + 11] = 10;
    source[16] = source[17] = source[18] = 0;
    EXPECT_EQ(-1, x70_vectors_prepare_mask(source, output, bytes, &prepared));
    ASSERT_EQ(0, x70_vectors_prepare_ink(source, output, bytes, &prepared));
    EXPECT_TRUE(prepared == output);
    EXPECT_EQ(0x3f800000u, output[16]);
    EXPECT_EQ(0x3f800000u, output[17]);
    EXPECT_EQ(0x3f800000u, output[18]);
    EXPECT_EQ(0x3f800000u, output[19]);
    prepared = source;
    EXPECT_EQ(-1, x70_vectors_prepare_ink(source, output, 32, &prepared));
    EXPECT_TRUE(prepared == source);
    source[6] = UINT32_MAX;
    EXPECT_EQ(-1, x70_vectors_prepare_ink(source, output, bytes, &prepared));
    EXPECT_EQ(-1, x70_vectors_prepare_ink(source, output, bytes, 0));
}

UTEST(artwork, rejects_truncation_and_invalid_records)
{
    uint32_t source[128], output[128];
    unsigned int bytes = fixture(source), capacity;
    const void *prepared = source;
    for (capacity = 0; capacity < bytes; ++capacity) {
        EXPECT_EQ(-1, x70_vectors_prepare_key(source, output, capacity, &prepared));
        EXPECT_EQ(-1, x70_vectors_prepare_mask(source, output, capacity, &prepared));
        EXPECT_TRUE(prepared == source);
    }
    source[64 + 11] = UINT32_MAX;
    EXPECT_EQ(-1, x70_vectors_prepare_key(source, output, sizeof output, &prepared));
    fixture(source);
    source[64 + 12] = UINT32_MAX;
    EXPECT_EQ(-1, x70_vectors_prepare_mask(source, output, sizeof output, &prepared));
    fixture(source);
    source[64 + 3] = 3;
    EXPECT_EQ(-1, x70_vectors_prepare_key(source, output, bytes, &prepared));
    fixture(source);
    source[15] = 0;
    EXPECT_EQ(-1, x70_vectors_prepare_mask(source, output, bytes, &prepared));
    fixture(source);
    source[19] = 0;
    EXPECT_EQ(-1, x70_vectors_prepare_key(source, output, bytes, &prepared));
    fixture(source);
    source[7] = 1;
    EXPECT_EQ(-1, x70_vectors_prepare_mask(source, output, bytes, &prepared));
    fixture(source);
    source[6] = UINT32_MAX;
    EXPECT_EQ(-1, x70_vectors_prepare_key(source, output, bytes, &prepared));
    fixture(source);
    source[5] = UINT32_MAX;
    EXPECT_EQ(-1, x70_vectors_prepare_mask(source, output, bytes, &prepared));
    fixture(source);
    source[41] = 4;
    EXPECT_EQ(-1, x70_vectors_prepare_key(source, output, bytes, &prepared));
    fixture(source);
    source[41] = 1;
    EXPECT_EQ(-1, x70_vectors_prepare_mask(source, output, bytes, &prepared));
    fixture(source);
    source[41 + 11] = 4;
    EXPECT_EQ(-1, x70_vectors_prepare_mask(source, output, bytes, &prepared));
    fixture(source);
    source[0] = 0;
    EXPECT_EQ(-1, x70_vectors_prepare_key(source, output, bytes, &prepared));
    EXPECT_EQ(-1, x70_vectors_prepare_key(0, output, bytes, &prepared));
    EXPECT_EQ(-1, x70_vectors_prepare_mask(source, 0, bytes, &prepared));
    EXPECT_EQ(-1, x70_vectors_prepare_key(source, output, bytes, 0));
}

UTEST_MAIN();
