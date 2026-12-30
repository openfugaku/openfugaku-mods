/* X-T3 5.11 lazy stock-order frame copy, the CPU painter's source. The publish records the tiled
 * storage of the session's pixmap surface (pixmap_surface.c) instead of copying it, and when the
 * GPU export of that surface did not fill the display pixmap, the painter of lib/xpp-osd-publish
 * (xp4/publish.c) detiles it row by row straight into the pixmap. The storage stays valid while
 * recorded: it is rewritten only by a draw, and a draw and the painter both run holding the stock
 * EGL lock (xpp-gl/gl.c FM_session_op; the stock pass between vglib_egl_lock at 0x011052f8 and the
 * unlock at 0x0110558c calls osd_present_display, which runs the painter).
 * xpp_osd_publish_set_active(0) clears the record before the session is destroyed.
 */

#include "xpp_gl_session.h"

extern const unsigned int xpp_texture_tiled_4x4_lookup[16];

/* Backing word (bytes A,B,G,R, premultiplied) to the straight RGBA bytes R,G,B,A as a
 * little-endian word. */
static inline unsigned int xpp_gl_backing_rgba_word(unsigned int word)
{
    unsigned int alpha = word & 255u, red, green, blue;
    if (alpha == 255u) return __builtin_bswap32(word);
    if (!alpha) return 0;
    red = word >> 24;
    green = (word >> 16) & 255u;
    blue = (word >> 8) & 255u;
    red = (red * 255u + alpha / 2u) / alpha;
    green = (green * 255u + alpha / 2u) / alpha;
    blue = (blue * 255u + alpha / 2u) / alpha;
    if (red > 255u) red = 255u;
    if (green > 255u) green = 255u;
    if (blue > 255u) blue = 255u;
    return red | green << 8 | blue << 16 | alpha << 24;
}

static inline void xpp_gl_backing_store_word(unsigned char *at, unsigned int word, int wide)
{
    if (wide) {
        *(unsigned int *)at = word;
    } else {
        at[0] = (unsigned char)word;
        at[1] = (unsigned char)(word >> 8);
        at[2] = (unsigned char)(word >> 16);
        at[3] = (unsigned char)(word >> 24);
    }
}

static inline void xpp_gl_backing_copy_rows(const unsigned int *texels,
    unsigned int tiles_per_row, unsigned int x, unsigned int y, unsigned int width,
    unsigned int height, unsigned char *dst, unsigned int dst_stride, int wide)
{
    unsigned int row;
    for (row = 0; row < height; ++row) {
        unsigned int source_y = y + height - 1u - row;
        unsigned char *output = dst + row * dst_stride;
        unsigned int row_base = (source_y >> 3) * tiles_per_row * 64u +
            ((source_y >> 2) & 1u) * 32u;
        const unsigned int *lookup_row =
            xpp_texture_tiled_4x4_lookup + (source_y & 3u) * 4u;
        unsigned int source_x = x, end_x = x + width;
        /* Pixels sharing source_x >> 2 share the tile and quadrant: one address per run. */
        while (source_x < end_x) {
            const unsigned int *run = texels + row_base + (source_x >> 3) * 64u +
                ((source_x >> 2) & 1u) * 16u;
            unsigned int column = source_x & 3u;
            do {
                xpp_gl_backing_store_word(output,
                    xpp_gl_backing_rgba_word(run[lookup_row[column]]), wide);
                output += 4;
                ++source_x;
            } while (++column < 4u && source_x < end_x);
        }
    }
}


/* The checks both copies share: a validated tiled backing, a source rectangle inside it, and a
 * lookup table that is a permutation of the 16 texels of a 4x4 block. */
static int xpp_gl_backing_source_valid(const struct xpp_gl_backing *backing,
    unsigned int x, unsigned int y, unsigned int width, unsigned int height)
{
    unsigned int seen = 0;
    unsigned int row;

    if (!backing || !backing->cpu || !width || !height)
        return 0;
    if (backing->bpp != 4u || backing->layout != 0xbu ||
        !backing->width || !backing->height ||
        backing->width > 2048u || backing->height > 2048u ||
        (backing->width & 7u) || (backing->height & 7u) ||
        x > backing->width || y > backing->height ||
        width > backing->width - x || height > backing->height - y)
        return 0;

    for (row = 0; row < 16u; ++row) {
        unsigned int slot = xpp_texture_tiled_4x4_lookup[row];
        unsigned int bit;
        if (slot >= 16u) return 0;
        bit = 1u << slot;
        if (seen & bit) return 0;
        seen |= bit;
    }
    return !((unsigned int)(unsigned long)backing->cpu & 3u);
}

int xpp_gl_backing_copy_rgba(const struct xpp_gl_backing *backing,
    unsigned int x, unsigned int y, unsigned int width, unsigned int height,
    unsigned char *dst, unsigned int dst_stride)
{
    if (!dst || dst_stride < width * 4u || !xpp_gl_backing_source_valid(backing, x, y, width, height))
        return XPP_GL_SESSION_COPY;
    if (!(((unsigned int)(unsigned long)dst | dst_stride) & 3u))
        xpp_gl_backing_copy_rows((const unsigned int *)backing->cpu, backing->width / 8u,
            x, y, width, height, dst, dst_stride, 1);
    else
        xpp_gl_backing_copy_rows((const unsigned int *)backing->cpu, backing->width / 8u,
            x, y, width, height, dst, dst_stride, 0);
    return 0;
}

/* What the alpha of a texel that is not fully opaque is raised to: 0xff, or 0 to keep it. */
static unsigned int xpp_gl_lazy_backing_alpha = 255u;

/* The recorded frame is a page over the live image: its texels keep their alpha, so the live image
 * shows where the page draws nothing. Under the publish lock, before the frame is recorded. */
void xpp_gl_lazy_backing_keep_alpha(unsigned int keep)
{
    xpp_gl_lazy_backing_alpha = keep ? 0u : 255u;
}

/* A texel that is not fully opaque, as the stock pixel word: the straight color of
 * xpp_gl_backing_rgba_word, byte-swapped to A,B,G,R memory order, alpha forced to 0xff unless the
 * frame keeps it. */
static __attribute__((noinline)) unsigned int xpp_gl_backing_stock_translucent(unsigned int word)
{
    return __builtin_bswap32(xpp_gl_backing_rgba_word(word)) | xpp_gl_lazy_backing_alpha;
}

/* An opaque texel already has the stock layout (memory bytes A,B,G,R, alpha in bits 0..7). */
static inline __attribute__((always_inline)) unsigned int xpp_gl_backing_stock_word(unsigned int word)
{
    return (word & 255u) == 255u ? word : xpp_gl_backing_stock_translucent(word);
}

/* The frame the session renders: the body's XP4_GL_FRAME_WIDTH x XP4_GL_FRAME_HEIGHT target facts
 * (720x480 on the X-T3, the X-T4 renders 900x600 natively). */
_Static_assert(XP4_GL_FRAME_WIDTH % 4u == 0 && XP4_GL_FRAME_HEIGHT > 0, "XP4 frame facts");

static struct xpp_gl_backing xpp_gl_lazy_backing;
static volatile unsigned int xpp_gl_lazy_backing_valid_flag;

void xpp_gl_lazy_backing_clear(void)
{
    __atomic_store_n(&xpp_gl_lazy_backing_valid_flag, 0u, __ATOMIC_RELEASE);
}

/* Record the validated backing of the frame; dst is a stub and is never written. */
int xpp_gl_backing_copy_stock_opaque(const struct xpp_gl_backing *backing,
    unsigned int x, unsigned int y, unsigned int width, unsigned int height,
    unsigned int *dst, unsigned int dst_stride_words)
{
    (void)dst_stride_words;
    if (!dst || x || y || width != XP4_GL_FRAME_WIDTH || height != XP4_GL_FRAME_HEIGHT ||
        !xpp_gl_backing_source_valid(backing, x, y, width, height))
        return XPP_GL_SESSION_COPY;
    xpp_gl_lazy_backing_clear();
    xpp_gl_lazy_backing = *backing;
    __atomic_store_n(&xpp_gl_lazy_backing_valid_flag, 1u, __ATOMIC_RELEASE);
    return 0;
}

int xpp_gl_lazy_backing_recorded(void)
{
    return (int)__atomic_load_n(&xpp_gl_lazy_backing_valid_flag, __ATOMIC_ACQUIRE);
}

static inline void xpp_gl_detile_4(const unsigned int *run, unsigned int at0, unsigned int at1,
                                   unsigned int at2, unsigned int at3, unsigned int *line)
{
    unsigned int w0 = run[at0], w1 = run[at1], w2 = run[at2], w3 = run[at3];
    if (__builtin_expect(((w0 & w1 & w2 & w3) & 255u) == 255u, 1)) {
        line[0] = w0; line[1] = w1; line[2] = w2; line[3] = w3;
    } else {
        line[0] = xpp_gl_backing_stock_word(w0);
        line[1] = xpp_gl_backing_stock_word(w1);
        line[2] = xpp_gl_backing_stock_word(w2);
        line[3] = xpp_gl_backing_stock_word(w3);
    }
}

/* Output columns [x0, x1) of one row of the recorded frame (flipped, stock word order). The
 * caller holds the EGL lock and has seen xpp_gl_lazy_backing_recorded(). */
void xpp_gl_lazy_backing_row_span(unsigned int row, unsigned int *line, unsigned int x0, unsigned int x1)
{
    const unsigned int *texels = (const unsigned int *)xpp_gl_lazy_backing.cpu;
    unsigned int source_y = XP4_GL_FRAME_HEIGHT - 1u - row;
    const unsigned int *lookup = xpp_texture_tiled_4x4_lookup + (source_y & 3u) * 4u;
    const unsigned int *base = texels +
        (source_y >> 3) * (xpp_gl_lazy_backing.width / 8u) * 64u + ((source_y >> 2) & 1u) * 32u;
    unsigned int at0 = lookup[0], at1 = lookup[1], at2 = lookup[2], at3 = lookup[3];
    const unsigned int *tile;
    unsigned int span, tiles;

    x0 &= ~7u;
    if (x1 > XP4_GL_FRAME_WIDTH) x1 = XP4_GL_FRAME_WIDTH;
    x1 = (x1 + 3u) & ~3u;
    if (x0 >= x1) return;

    span = x1 - x0;
    tiles = span >> 3;
    tile = base + (x0 >> 3) * 64u;
    line += x0;

    while (tiles--) {
        xpp_gl_detile_4(tile, at0, at1, at2, at3, line);
        xpp_gl_detile_4(tile + 16u, at0, at1, at2, at3, line + 4u);
        tile += 64u;
        line += 8u;
    }
    if (span & 4u)
        xpp_gl_detile_4(tile, at0, at1, at2, at3, line);
}

/* One 8x8 macrotile, 64 words, out of the surface. The storage is uncached: every load instruction
 * is its own bus transaction, so eight words per ldm cost about what one word per ldr does. */
static inline void xpp_gl_read_macrotile(const unsigned int *tile, unsigned int *words)
{
#if defined(__arm__)
    unsigned int left = 8u;
    __asm__ volatile(
        "1: ldm %0!, {r3, r4, r5, r6, r7, r8, r9, r10}\n"
        "   stm %1!, {r3, r4, r5, r6, r7, r8, r9, r10}\n"
        "   subs %2, %2, #1\n"
        "   bne 1b\n"
        : "+r"(tile), "+r"(words), "+r"(left) :
        : "r3", "r4", "r5", "r6", "r7", "r8", "r9", "r10", "cc", "memory");
#else
    __builtin_memcpy(words, tile, 64u * sizeof *words);
#endif
}

_Static_assert(XP4_GL_FRAME_HEIGHT % 8u == 0, "a band of output rows is one row of macrotiles");

/* The eight output rows from row 8 * band on, columns [x0, x1) widened as in
 * xpp_gl_lazy_backing_row_span, into `lines` (the first of the eight, `stride` words apart). The
 * same words as eight row spans, with every macrotile read once instead of a row at a time. */
void xpp_gl_lazy_backing_band(unsigned int band, unsigned int *lines, unsigned int stride,
                              unsigned int x0, unsigned int x1)
{
    const unsigned int *tile = (const unsigned int *)xpp_gl_lazy_backing.cpu +
        (XP4_GL_FRAME_HEIGHT / 8u - 1u - band) * (xpp_gl_lazy_backing.width / 8u) * 64u;
    unsigned int words[64] __attribute__((aligned(32)));
    unsigned int slots[16], x, row, i;

    x0 &= ~7u;
    if (x1 > XP4_GL_FRAME_WIDTH) x1 = XP4_GL_FRAME_WIDTH;
    x1 = (x1 + 3u) & ~3u;
    for (i = 0; i < 16u; ++i) slots[i] = xpp_texture_tiled_4x4_lookup[i];
    tile += (x0 >> 3) * 64u;
    for (x = x0; x < x1; x += 8u, tile += 64u) {
        unsigned int opaque = 255u;
        xpp_gl_read_macrotile(tile, words);
        for (i = 0; i < 64u; i += 4u) opaque &= words[i] & words[i + 1u] & words[i + 2u] & words[i + 3u];
        if (__builtin_expect(opaque != 255u, 0)) {
            /* A page over the live image is mostly clear, and its card one flat translucent color:
             * a texel like the one before it is converted once. A clear one reads as the raised alpha. */
            unsigned int from = 0, to = xpp_gl_lazy_backing_alpha;
            for (i = 0; i < 64u; ++i) {
                if (words[i] != from) {
                    from = words[i];
                    to = xpp_gl_backing_stock_word(from);
                }
                words[i] = to;
            }
        }
        /* Row 0 of the storage is the bottom row; two quadrants side by side, two rows of them. */
        for (row = 0; row < 8u; ++row) {
            unsigned int *line = lines + (7u - row) * stride + x;
            const unsigned int *run = words + (row >> 2) * 32u, *slot = slots + (row & 3u) * 4u;
            unsigned int at0 = slot[0], at1 = slot[1], at2 = slot[2], at3 = slot[3];
            line[0] = run[at0]; line[1] = run[at1]; line[2] = run[at2]; line[3] = run[at3];
            if (x + 4u >= x1) continue;
            run += 16u;
            line[4] = run[at0]; line[5] = run[at1]; line[6] = run[at2]; line[7] = run[at3];
        }
    }
}

/* A whole row: XP4_GL_FRAME_WIDTH words. */
void xpp_gl_lazy_backing_row(unsigned int row, unsigned int *line)
{
    xpp_gl_lazy_backing_row_span(row, line, 0u, XP4_GL_FRAME_WIDTH);
}
