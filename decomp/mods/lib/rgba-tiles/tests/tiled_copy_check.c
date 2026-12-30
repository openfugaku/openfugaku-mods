#include "fm_rgba_tiles.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

enum { WIDTH = 32, HEIGHT = 16, PIXEL_BYTES = 4, PADDING = 3 };
static const unsigned int permutation[16] = {
    0, 1, 4, 5, 2, 3, 6, 7, 8, 9, 12, 13, 10, 11, 14, 15
};

static void source_pixel(unsigned int x, unsigned int y, unsigned char pixel[4])
{
    static const unsigned char alphas[] = {0, 1, 17, 127, 254, 255};
    pixel[0] = alphas[(x + y) % sizeof alphas];
    pixel[1] = (unsigned char)(x + 5u * y);
    pixel[2] = (unsigned char)(3u * x + y);
    pixel[3] = (unsigned char)(7u * x + 2u * y);
}

static unsigned char expected_channel(unsigned int channel, unsigned int alpha)
{
    unsigned int result;
    if (!alpha) return 0;
    result = (channel * 255u + alpha / 2u) / alpha;
    return (unsigned char)(result > 255u ? 255u : result);
}

static void check_crop(const FM_TileSurface *backing, unsigned int x,
                       unsigned int y, unsigned int width, unsigned int height)
{
    unsigned char buffer[1 + HEIGHT * (WIDTH * PIXEL_BYTES + PADDING)];
    unsigned char *output = buffer + 1;
    const unsigned int stride = width * PIXEL_BYTES + PADDING;
    unsigned int row, col;

    memset(buffer, 0xdb, sizeof buffer);
    assert(FM_Tiles_copy(permutation, backing, x, y, width, height, output, stride) == 0);
    assert(buffer[0] == 0xdb);
    for (row = 0; row < height; ++row) {
        const unsigned char *line = output + row * stride;
        for (col = 0; col < width; ++col) {
            const unsigned char *actual = line + col * PIXEL_BYTES;
            unsigned char source[4];
            unsigned int channel;
            source_pixel(x + col, y + height - row - 1, source);
            for (channel = 0; channel < 3; ++channel)
                assert(actual[channel] == expected_channel(source[3 - channel], source[0]));
            assert(actual[3] == source[0]);
        }
        for (col = width * PIXEL_BYTES; col < stride; ++col) assert(line[col] == 0xdb);
    }
    for (col = height * stride + 1; col < sizeof buffer; ++col) assert(buffer[col] == 0xdb);
}

/* The per-pixel walk this resolve replaces, kept as the arithmetic and
 * write-set reference for random comparisons. */
static uint32_t reference_partial(uint32_t abgr, unsigned int alpha)
{
    unsigned int channels[3] = {abgr >> 24, (abgr >> 16) & 255u, (abgr >> 8) & 255u};
    uint32_t word = alpha << 24;
    for (unsigned int channel = 0; channel < 3; ++channel) {
        unsigned int straight = (channels[channel] * 255u + alpha / 2u) / alpha;
        if (straight > 255u) straight = 255u;
        word |= straight << (8u * channel);
    }
    return word;
}

static void reference_resolve_alpha(const FM_TileSurface *backing,
    unsigned int view_height, unsigned int left, unsigned int top,
    unsigned int right, unsigned int bottom)
{
    for (unsigned int y = top; y < bottom; ++y) {
        const unsigned int row = view_height - y - 1u;
        const unsigned int base = row / 8 * backing->width * 8;
        const unsigned int tile_y = row % 8;
        const unsigned int *lookup = permutation +
            tile_y % 4 * 4;
        for (unsigned int x = left; x < right; ++x) {
            const unsigned int tile_x = x % 8;
            const unsigned int quadrant = 2u * (tile_y / 4) + tile_x / 4;
            const unsigned int index = base + x / 8 * 8 * 8 +
                quadrant * 4 * 4 + lookup[tile_x % 4];
            unsigned char *pixel = backing->cpu + index * PIXEL_BYTES;
            uint32_t abgr;
            __builtin_memcpy(&abgr, pixel, sizeof abgr);
            const unsigned int alpha = abgr & 255u;
            if (alpha == 255u || !abgr) continue;
            const uint32_t word = alpha
                ? __builtin_bswap32(reference_partial(abgr, alpha)) : 0;
            __builtin_memcpy(pixel, &word, sizeof word);
        }
    }
}

static unsigned int random_word = 0x2545f491u;

static unsigned int next_random(void)
{
    random_word = random_word * 1664525u + 1013904223u;
    return random_word >> 8;
}

static void random_resolve_checks(void)
{
    enum { RW = 64, RH = 24, PIXELS = RW * RH };
    static unsigned char reference[PIXELS * PIXEL_BYTES];
    static unsigned char candidate[PIXELS * PIXEL_BYTES];
    static unsigned int texels[PIXELS];
    FM_TileSurface a = {.cpu = reference, .width = RW, .height = RH,
        .bpp = PIXEL_BYTES, .layout = 0xb};
    FM_TileSurface b = {.cpu = candidate, .width = RW, .height = RH,
        .bpp = PIXEL_BYTES, .layout = 0xb};
    unsigned int x, y, pass;

    /* Every alpha value appears; the channels are random, including zero RGB
     * under zero alpha and nonzero RGB under zero alpha. */
    for (y = 0; y < RH; ++y)
        for (x = 0; x < RW; ++x) {
            const unsigned int alpha = y * RW + x;
            texels[y * RW + x] = alpha | (next_random() & 0xffffffu);
        }
    for (y = 0; y < RH; ++y)
        for (x = 0; x < RW; ++x) {
            const unsigned int tile = (y / 8) * (RW / 8) + x / 8;
            const unsigned int quadrant = ((y / 4) & 1u) * 2u + ((x / 4) & 1u);
            const unsigned int slot = tile * 64 + quadrant * 16
                + permutation[(y % 4) * 4 + x % 4];
            __builtin_memcpy(reference + slot * PIXEL_BYTES,
                &texels[y * RW + x], PIXEL_BYTES);
        }

    for (pass = 0; pass < 256u; ++pass) {
        unsigned int left, top, right, bottom;
        if (pass == 0) { left = 0; top = 0; right = RW; bottom = RH; }
        else if (pass == 1) { left = 3; top = 1; right = 23; bottom = 10; }
        else if (pass == 2) { left = 5; top = 2; right = 6; bottom = 3; }
        else if (pass == 3) { left = 7; top = 0; right = 9; bottom = 1; }
        else if (pass == 4) { left = 0; top = 0; right = 1; bottom = RH; }
        else if (pass == 5) { left = RW - 1; top = RH - 1; right = RW; bottom = RH; }
        else {
            left = next_random() % RW;
            top = next_random() % RH;
            right = left + 1u + next_random() % (RW - left);
            bottom = top + 1u + next_random() % (RH - top);
        }
        memcpy(candidate, reference, sizeof reference);
        reference_resolve_alpha(&a, RH, left, top, right, bottom);
        FM_Tiles_resolve(&b, RH, left, top, right, bottom);
        assert(memcmp(reference, candidate, sizeof reference) == 0);
    }

    /* A second pass over already resolved texels behaves the same in both
     * walks, whether or not the rectangle starts inside a macrotile. */
    reference_resolve_alpha(&a, RH, 2, 2, 61, 21);
    FM_Tiles_resolve(&b, RH, 2, 2, 61, 21);
    assert(memcmp(reference, candidate, sizeof reference) == 0);
}

int main(void)
{
    unsigned char storage[1 + WIDTH * HEIGHT * PIXEL_BYTES];
    FM_TileSurface backing = {
        .cpu = storage + 1, .width = WIDTH, .height = HEIGHT, .bpp = PIXEL_BYTES, .layout = 0xb
    };
    unsigned int x, y;
    for (y = 0; y < HEIGHT; ++y) {
        for (x = 0; x < WIDTH; ++x) {
            unsigned int tile = (y / 8) * (WIDTH / 8) + x / 8;
            unsigned int quadrant = ((y / 4) & 1u) * 2u + ((x / 4) & 1u);
            unsigned int slot = tile * 64 + quadrant * 16
                + permutation[(y % 4) * 4 + x % 4];
            source_pixel(x, y, backing.cpu + slot * PIXEL_BYTES);
        }
    }

    check_crop(&backing, 0, 0, WIDTH, HEIGHT);
    check_crop(&backing, 3, 1, 19, 13);
    check_crop(&backing, 7, 7, 2, 2);
    check_crop(&backing, WIDTH - 1, HEIGHT - 1, 1, 1);
    assert(FM_Tiles_copy(permutation, &backing, WIDTH - 1, 0, 2, 1, storage, 8)
           == FM_TILES_INVALID);
    assert(FM_Tiles_copy(permutation, &backing, 0, 0, 2, 1, storage, 7)
           == FM_TILES_INVALID);

    /* Resolve a partial tile in place. Verify untouched neighbors and the
     * cases of clear, opaque, and partially transparent pixels. */
    memset(backing.cpu + (WIDTH / 8 * 64 + 16) * PIXEL_BYTES, 0, PIXEL_BYTES);
    unsigned char expected[sizeof storage];
    memcpy(expected, storage, sizeof expected);
    for (y = 1; y < 10; ++y) {
        const unsigned int row = HEIGHT - 1 - y;
        for (x = 3; x < 23; ++x) {
            const unsigned int tile = (row / 8) * (WIDTH / 8) + x / 8;
            const unsigned int quadrant = ((row / 4) & 1u) * 2u + ((x / 4) & 1u);
            const unsigned int slot = tile * 64 + quadrant * 16
                + permutation[(row % 4) * 4 + x % 4];
            unsigned char *pixel = expected + 1 + slot * PIXEL_BYTES;
            for (unsigned int channel = 1; channel < PIXEL_BYTES; ++channel)
                pixel[channel] = expected_channel(pixel[channel], pixel[0]);
        }
    }
    FM_Tiles_resolve(&backing, HEIGHT, 3, 1, 23, 10);
    assert(memcmp(storage, expected, sizeof storage) == 0);

    /* The backing-order resolve must keep the arithmetic and the write set of
     * the per-pixel walk it replaces. Compare both over random texels and
     * rectangles, including partial macrotiles at every edge. */
    random_resolve_checks();
    return 0;
}
