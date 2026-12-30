#include "fm_rgba_tiles.h"
#include <stdint.h>

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#endif

#ifndef FM_TILES_RESOLVE_SKIP_STRAIGHT
#define FM_TILES_RESOLVE_SKIP_STRAIGHT 0
#endif
#ifndef FM_TILES_RESOLVE_SIMD
#define FM_TILES_RESOLVE_SIMD 1
#endif


enum {
    TILE_EDGE = 8, QUADRANT_EDGE = 4, PIXEL_BYTES = 4,
    MACROTILE_PIXELS = TILE_EDGE * TILE_EDGE,
    QUADRANT_PIXELS = QUADRANT_EDGE * QUADRANT_EDGE
};

static unsigned int straighten(unsigned int channel, unsigned int alpha)
{
    unsigned int straight = (channel * 255u + alpha / 2u) / alpha;
    return straight > 255u ? 255u : straight;
}

/* Keep the partial-alpha arithmetic out of the opaque pixel loop. */
static __attribute__((noinline)) uint32_t straight_partial(uint32_t abgr, unsigned int alpha)
{
    return straighten(abgr >> 24, alpha)
        | (straighten((abgr >> 16) & 255u, alpha) << 8)
        | (straighten((abgr >> 8) & 255u, alpha) << 16)
        | (alpha << 24);
}

/* One packed ABGR word to the straight RGBA bytes as a little-endian word. */
static uint32_t straight_rgba_word(uint32_t abgr)
{
    unsigned int alpha = abgr & 255u;
    if (alpha == 255u) return __builtin_bswap32(abgr);
    if (!alpha) return 0;
    return straight_partial(abgr, alpha);
}

/* One 4x4 quadrant occupies 16 consecutive words, ordered as 2x2 blocks of
 * 2x2 pixels: word (i) holds pixel (px, py) with px = (i & 1) | ((i >> 1) & 2)
 * and py = ((i >> 1) & 1) | ((i >> 2) & 2). */
static unsigned int quadrant_x(unsigned int index)
{
    return (index & 1u) | ((index >> 1) & 2u);
}

static unsigned int quadrant_y(unsigned int index)
{
    return ((index >> 1) & 1u) | ((index >> 2) & 2u);
}

/* The graphics pool is normal non-cacheable memory: every CPU access is its
 * own bus round trip, so a quadrant moves in four 16-byte NEON runs instead of
 * sixteen per-pixel loads. The alignment guard in each caller keeps a word-misaligned
 * backing on the word path. */
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
static void load_quadrant(uint32_t words[QUADRANT_PIXELS],
    const unsigned char *source)
{
    const uint32_t *at = __builtin_assume_aligned(source, PIXEL_BYTES);
    vst1q_u32(words, vld1q_u32(at));
    vst1q_u32(words + 4, vld1q_u32(at + 4));
    vst1q_u32(words + 8, vld1q_u32(at + 8));
    vst1q_u32(words + 12, vld1q_u32(at + 12));
}

static void store_quadrant(unsigned char *destination,
    const uint32_t words[QUADRANT_PIXELS])
{
    uint32_t *at = __builtin_assume_aligned(destination, PIXEL_BYTES);
    vst1q_u32(at, vld1q_u32(words));
    vst1q_u32(at + 4, vld1q_u32(words + 4));
    vst1q_u32(at + 8, vld1q_u32(words + 8));
    vst1q_u32(at + 12, vld1q_u32(words + 12));
}
#else
static void load_quadrant(uint32_t words[QUADRANT_PIXELS],
    const unsigned char *source)
{
    const uint32_t *words_in = __builtin_assume_aligned(source, PIXEL_BYTES);
    __builtin_memcpy(words, words_in, QUADRANT_PIXELS * PIXEL_BYTES);
}

static void store_quadrant(unsigned char *destination,
    const uint32_t words[QUADRANT_PIXELS])
{
    uint32_t *words_out = __builtin_assume_aligned(destination, PIXEL_BYTES);
    __builtin_memcpy(words_out, words, QUADRANT_PIXELS * PIXEL_BYTES);
}
#endif

static void resolve_quadrant(unsigned char quadrant[QUADRANT_PIXELS * PIXEL_BYTES],
    unsigned int x, unsigned int row, unsigned int left, unsigned int right,
    unsigned int row_first, unsigned int row_last, int burst, int full_width)
{
    uint32_t before[QUADRANT_PIXELS];
    uint32_t after[QUADRANT_PIXELS];
    unsigned int changed = 0;
    unsigned int index;
    const int whole = x >= left && x + QUADRANT_EDGE <= right &&
        row >= row_first && row + QUADRANT_EDGE <= row_last;

    if (burst) load_quadrant(before, quadrant);
    else
        for (index = 0; index < QUADRANT_PIXELS; ++index)
            __builtin_memcpy(&before[index], quadrant + index * PIXEL_BYTES,
                PIXEL_BYTES);
#if FM_TILES_RESOLVE_SKIP_STRAIGHT && (defined(__ARM_NEON) || defined(__ARM_NEON__))
    if (burst && whole && full_width) {
        /* Cleared and fully opaque pixels already use the scanout encoding.
         * Test the complete quadrant before entering the per-pixel loop. */
        const uint32x4_t alpha_mask = vdupq_n_u32(255u);
        const uint32x4_t zero = vdupq_n_u32(0u);
        uint32x4_t straight = vdupq_n_u32(~0u);
        for (index = 0; index < QUADRANT_PIXELS; index += 4) {
            const uint32x4_t words = vld1q_u32(before + index);
            const uint32x4_t opaque = vceqq_u32(vandq_u32(words, alpha_mask), alpha_mask);
            straight = vandq_u32(straight, vorrq_u32(opaque, vceqq_u32(words, zero)));
        }
        uint32x2_t both = vand_u32(vget_low_u32(straight), vget_high_u32(straight));
        if (vget_lane_u32(both, 0) & vget_lane_u32(both, 1)) return;
    }
#else
    (void)full_width;
#endif
    for (index = 0; index < QUADRANT_PIXELS; ++index) {
        const uint32_t abgr = before[index];
        uint32_t word = abgr;
        if (whole ||
            (x + quadrant_x(index) >= left && x + quadrant_x(index) < right &&
             row + quadrant_y(index) >= row_first &&
             row + quadrant_y(index) < row_last)) {
            const unsigned int alpha = abgr & 255u;
            /* Opaque pixels are already straight and cleared pixels are
             * already zero: the export consumes both in place. */
            if (!(alpha == 255u || !abgr))
                word = alpha ? __builtin_bswap32(straight_partial(abgr, alpha)) : 0;
        }
        after[index] = word;
        if (word != abgr) changed |= 1u << index;
    }
    if (!changed) return;
    if (changed == 0xffffu) {
        if (burst) store_quadrant(quadrant, after);
        else
            for (index = 0; index < QUADRANT_PIXELS; ++index)
                __builtin_memcpy(quadrant + index * PIXEL_BYTES, &after[index],
                    PIXEL_BYTES);
        return;
    }
    for (index = 0; index < QUADRANT_PIXELS; ++index)
        if (changed & (1u << index))
            __builtin_memcpy(quadrant + index * PIXEL_BYTES, &after[index], PIXEL_BYTES);
}

#if FM_TILES_RESOLVE_SIMD && (defined(__ARM_NEON) || defined(__ARM_NEON__))
static inline uint32x4_t straighten_four(uint32x4_t channel, uint32x4_t alpha,
    float32x4_t inverse)
{
    const uint32x4_t one = vdupq_n_u32(1u);
    const uint32x4_t numerator =
        vaddq_u32(vmulq_n_u32(channel, 255u), vshrq_n_u32(alpha, 1));
    uint32x4_t quotient = vcvtq_u32_f32(vmulq_f32(vcvtq_f32_u32(numerator), inverse));
    const uint32x4_t product = vmulq_u32(quotient, alpha);
    /* For 1 <= alpha <= 255, VRECPE starts within 2^-8 relative error.
     * After two refinements and the binary32 product the relative error
     * is below 2^-20, so numerator <= 65152 gives less than one unit
     * of absolute error. Correct the candidate with exact integer tests. */
    quotient = vsubq_u32(quotient, vandq_u32(vcgtq_u32(product, numerator), one));
    quotient = vaddq_u32(quotient,
        vandq_u32(vcleq_u32(vaddq_u32(product, alpha), numerator), one));
    return vminq_u32(quotient, vdupq_n_u32(255u));
}

static void resolve_tiles(unsigned char *data, unsigned int words)
{
    uint32_t *pixels = __builtin_assume_aligned(data, 16);
    const uint32x4_t byte_mask = vdupq_n_u32(255u);
    const uint32x4_t one = vdupq_n_u32(1u);
    const uint32x4_t zero = vdupq_n_u32(0u);
    for (unsigned int i = 0; i < words; i += 4) {
        const uint32x4_t abgr = vld1q_u32(pixels + i);
        const uint32x4_t alpha = vandq_u32(abgr, byte_mask);
        const uint32x4_t opaque = vceqq_u32(alpha, byte_mask);
        /* Opaque pixels and black pixels (including cleared words) already
         * have straight color. Skip both the arithmetic and the store. */
        const uint32x4_t straight = vorrq_u32(opaque, vcleq_u32(abgr, byte_mask));
        const uint32x2_t both = vand_u32(vget_low_u32(straight), vget_high_u32(straight));
        if (vget_lane_u32(both, 0) & vget_lane_u32(both, 1)) continue;

        const uint32x4_t denominator = vmaxq_u32(alpha, one);
        const float32x4_t divisor = vcvtq_f32_u32(denominator);
        float32x4_t inverse = vrecpeq_f32(divisor);
        inverse = vmulq_f32(inverse, vrecpsq_f32(divisor, inverse));
        inverse = vmulq_f32(inverse, vrecpsq_f32(divisor, inverse));

        const uint32x4_t blue = straighten_four(vandq_u32(vshrq_n_u32(abgr, 8), byte_mask),
                                                 denominator, inverse);
        const uint32x4_t green = straighten_four(vandq_u32(vshrq_n_u32(abgr, 16), byte_mask),
                                                  denominator, inverse);
        const uint32x4_t red = straighten_four(vshrq_n_u32(abgr, 24), denominator, inverse);
        uint32x4_t resolved = vorrq_u32(vshlq_n_u32(red, 24), vshlq_n_u32(green, 16));
        resolved = vorrq_u32(resolved, vorrq_u32(vshlq_n_u32(blue, 8), alpha));
        resolved = vbslq_u32(opaque, abgr, resolved);
        vst1q_u32(pixels + i, vbicq_u32(resolved, vceqq_u32(alpha, zero)));
    }
}
#endif

void FM_Tiles_resolve(const FM_TileSurface *backing, unsigned int view_height,
    unsigned int left, unsigned int top, unsigned int right, unsigned int bottom)
{
    unsigned int row_first, row_last, column_first, column_last, block, column;
    unsigned int tiles_per_row;
    int burst;

    if (!backing || !backing->cpu || left >= right || top >= bottom || bottom > view_height)
        return;
    /* Rows ascend from the GL bottom row; walk the damaged rect from its
     * highest backing row (view bottom) to its lowest (view top). */
    row_first = view_height - bottom;
    row_last = view_height - top;
#if FM_TILES_RESOLVE_SIMD && (defined(__ARM_NEON) || defined(__ARM_NEON__))
    const int vector_tiles = !((uintptr_t)backing->cpu & 15u) &&
        !(backing->width % TILE_EDGE) && right <= backing->width &&
        row_last <= backing->height && backing->bpp == PIXEL_BYTES && backing->layout == 0xbu;
    /* A complete tile row is contiguous in memory. The order of its pixels
     * is immaterial because straightening uses only that pixel's alpha. */
    if (vector_tiles && !left && right == backing->width &&
        !((row_first | row_last) % TILE_EDGE)) {
        resolve_tiles(backing->cpu + row_first * right * PIXEL_BYTES,
                      (row_last - row_first) * right);
        return;
    }
    const unsigned int vector_first = left / TILE_EDGE + (left % TILE_EDGE != 0);
    const unsigned int vector_end = right / TILE_EDGE;
#endif
    column_first = left / TILE_EDGE;
    column_last = (right - 1u) / TILE_EDGE;
    tiles_per_row = backing->width / TILE_EDGE;
    burst = !((uintptr_t)backing->cpu & (PIXEL_BYTES - 1));

    for (block = row_first / TILE_EDGE; block * TILE_EDGE < row_last; ++block) {
        const unsigned int block_row = block * TILE_EDGE;
        unsigned char *tile = backing->cpu +
            (block * tiles_per_row + column_first) * MACROTILE_PIXELS * PIXEL_BYTES;
        for (column = column_first; column <= column_last;) {
#if FM_TILES_RESOLVE_SIMD && (defined(__ARM_NEON) || defined(__ARM_NEON__))
            /* The visible LCD rows end before the backing's padding. Resolve
             * only the interior tile run, leaving the clipped edges scalar. */
            if (vector_tiles && column == vector_first && column < vector_end &&
                block_row >= row_first && block_row + TILE_EDGE <= row_last) {
                const unsigned int words = (vector_end - column) * MACROTILE_PIXELS;
                resolve_tiles(tile, words);
                tile += words * PIXEL_BYTES;
                column = vector_end;
                continue;
            }
#endif
            const unsigned int block_column = column * TILE_EDGE;
            unsigned int quadrant;
            for (quadrant = 0; quadrant < 4u; ++quadrant) {
                const unsigned int quadrant_column = block_column +
                    (quadrant & 1u) * QUADRANT_EDGE;
                const unsigned int quadrant_row = block_row +
                    (quadrant >> 1) * QUADRANT_EDGE;
                resolve_quadrant(tile + quadrant * QUADRANT_PIXELS * PIXEL_BYTES,
                    quadrant_column, quadrant_row, left, right, row_first,
                    row_last, burst, !left && right == backing->width);
            }
            ++column;
            tile += MACROTILE_PIXELS * PIXEL_BYTES;
        }
    }
}

int FM_Tiles_copy(const unsigned int lookup[16], const FM_TileSurface *backing,
    unsigned int x, unsigned int y, unsigned int width, unsigned int height,
    unsigned char *dst, unsigned int dst_stride)
{
    unsigned int seen = 0;
    unsigned int row;
    unsigned int tiles_per_row, column_first, column_last, block, column;
    int burst;

    if (!lookup || !backing || !backing->cpu || !dst || !width || !height)
        return FM_TILES_INVALID;
    if (backing->bpp != PIXEL_BYTES || backing->layout != 0xbu ||
        !backing->width || !backing->height ||
        backing->width > 2048u || backing->height > 2048u ||
        (backing->width % TILE_EDGE) || (backing->height % TILE_EDGE) ||
        x > backing->width || y > backing->height ||
        width > backing->width - x || height > backing->height - y ||
        dst_stride < width * PIXEL_BYTES)
        return FM_TILES_INVALID;

    for (row = 0; row < 16u; ++row) {
        unsigned int slot = lookup[row];
        unsigned int bit;
        if (slot >= 16u) return FM_TILES_INVALID;
        bit = 1u << slot;
        if (seen & bit) return FM_TILES_INVALID;
        seen |= bit;
    }

    /* Walk the source in backing order: each 4x4 quadrant of a macrotile is
     * one burst load, and its pixels land in four destination rows. */
    tiles_per_row = backing->width / TILE_EDGE;
    burst = !((uintptr_t)backing->cpu & (PIXEL_BYTES - 1));
    column_first = x / TILE_EDGE;
    column_last = (x + width - 1u) / TILE_EDGE;
    for (block = (y + height - 1u) / TILE_EDGE;; --block) {
        const unsigned int block_row = block * TILE_EDGE;
        const unsigned char *tile = backing->cpu +
            (block * tiles_per_row + column_first) * MACROTILE_PIXELS * PIXEL_BYTES;
        for (column = column_first; column <= column_last; ++column,
             tile += MACROTILE_PIXELS * PIXEL_BYTES) {
            const unsigned int block_column = column * TILE_EDGE;
            unsigned int quadrant;
            for (quadrant = 0; quadrant < 4u; ++quadrant) {
                uint32_t texels[QUADRANT_PIXELS];
                const unsigned int quadrant_column = block_column +
                    (quadrant & 1u) * QUADRANT_EDGE;
                const unsigned int quadrant_row = block_row +
                    (quadrant >> 1) * QUADRANT_EDGE;
                unsigned int index;
                if (burst)
                    load_quadrant(texels,
                        tile + quadrant * QUADRANT_PIXELS * PIXEL_BYTES);
                else
                    for (index = 0; index < QUADRANT_PIXELS; ++index)
                        __builtin_memcpy(&texels[index],
                            tile + quadrant * QUADRANT_PIXELS * PIXEL_BYTES +
                                index * PIXEL_BYTES, PIXEL_BYTES);
                for (index = 0; index < QUADRANT_PIXELS; ++index) {
                    const unsigned int source_x = quadrant_column +
                        quadrant_x(index);
                    const unsigned int source_y = quadrant_row +
                        quadrant_y(index);
                    if (source_x < x || source_x >= x + width ||
                        source_y < y || source_y >= y + height) continue;
                    {
                        const unsigned int output_row = y + height - 1u - source_y;
                        unsigned char *output = dst + output_row * dst_stride +
                            (source_x - x) * PIXEL_BYTES;
                        const uint32_t rgba = straight_rgba_word(texels[index]);
                        __builtin_memcpy(output, &rgba, sizeof rgba);
                    }
                }
            }
        }
        if (block == y / TILE_EDGE) break;
    }
    return 0;
}
