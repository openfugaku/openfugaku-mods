/* The warp as the resize engine's scale and two shears: what the engine leaves is a shift and turn of a few pixels, which
 * a row pass (each row moved along itself) and a column pass (each column moved along itself) put right. Within a run of
 * words the row pass moves every pixel by the same amount, so a run needs one pair of weights; the column pass moves each
 * word by its own. Integer code: either core may take rows. */
#include "fm_focus_align.h"

#define ONE 65536.0f
#define LIVE_ROWS 16u
#define RUN_ERROR (1.0f / 64.0f) /* pixels a run's ends are off by at most */
/* The camera waits on DRAM in these passes (16 KiB L1, no L2): each loop preloads 4 lines ahead, and the column pass
 * goes down the picture in tiles, so the source row an output row shares with the next one is still in the L1. */
#define AHEAD 32u       /* words */
#define TILE_WORDS 512u
#define STRIP_WORDS 128u /* a multiple of a cache line */
#define RING_ROWS (FM_FOCUS_ALIGN_RING_BYTES / 2u / (STRIP_WORDS * 4u))

static float size_of(float value) { return value < 0.0f ? -value : value; }
static int fixed(float value, float one) { return (int)(value * one + (value < 0.0f ? -0.5f : 0.5f)); }

static struct FM_FocusAlignShear shear(float base, float across, float down, unsigned int width)
{
    float most = size_of(across) > 0.0f ? RUN_ERROR / size_of(across) : (float)width; /* pixels in a run */
    unsigned int words = most >= (float)width ? width / 2u : most < 2.0f ? 1u : (unsigned int)most / 2u;
    return (struct FM_FocusAlignShear){fixed(base, ONE), fixed(across, ONE * 256.0f), fixed(down, ONE * 256.0f), words};
}

struct FM_FocusAlignShears FM_FocusAlign_shears(const struct FM_FocusAlignMap *m, float scale, unsigned int width,
                                                unsigned int height)
{
    /* What the engine left, about the center: (a b, c d) x + (e, f). The column pass, last, takes source y = c x + d y + f
     * whole; the row pass before it then needs a' u + b' v + e' with b' d = b, a' + b' c = a, e' + b' f = e. */
    float a = m->xx / scale, b = m->xy / scale, c = m->yx / scale, d = m->yy / scale, e = m->shift_x / scale,
          f = m->shift_y / scale, half_x = (float)(width - 1u) * 0.5f, half_y = (float)(height - 1u) * 0.5f;
    float row_b = b / d, row_a = a - row_b * c, row_e = e - row_b * f;
    /* each as a move at pixel x of row y: base + across * x + down * y */
    struct FM_FocusAlignShears shears = {
        shear(row_e - (row_a - 1.0f) * half_x - row_b * half_y, row_a - 1.0f, row_b, width),
        shear(f - c * half_x - (d - 1.0f) * half_y, c, d - 1.0f, width)};
    return shears;
}

struct pass {
    const unsigned char *source;
    unsigned char *output;
    unsigned int pitch, width, height;
    struct FM_FocusAlignShear shear;
};

/* The move at pixel x of row y, in 1/65536 pixel. */
static int move(const struct FM_FocusAlignShear *s, unsigned int x, unsigned int y)
{
    return s->base + (int)(((long long)s->across * (int)x + (long long)s->down * (int)y) >> 8);
}

static unsigned int mix(unsigned int a, unsigned int b, unsigned int f) { return (a * (256u - f) + b * f + 128u) >> 8; }
static int clamp(int value, int last) { return value < 0 ? 0 : value > last ? last : value; }

/* Byte of luma pixel x, and of chroma sample k (Cb; Cr is the next byte). */
static unsigned int luma_at(int x, int width) { x = clamp(x, width - 1); return (unsigned int)x / 2u * 4u + (unsigned int)x % 2u; }
static unsigned int chroma_at(int k, int width) { return (unsigned int)clamp(k, width / 2 - 1) * 4u + 2u; }

/* Words [from, to) of a row moved along itself by `luma` pixels, in 1/65536, and its chroma by half as much, at the edges. */
static void row_edge(const unsigned char *in, unsigned char *out, int from, int to, int luma, int width)
{
    int n = luma >> 16, m = (luma >> 1) >> 16, w;
    unsigned int f = (unsigned int)(luma >> 8) & 255u, g = (unsigned int)((luma >> 1) >> 8) & 255u;
    for (w = from; w < to; ++w) {
        unsigned char *o = out + w * 4;
        o[0] = (unsigned char)mix(in[luma_at(2 * w + n, width)], in[luma_at(2 * w + n + 1, width)], f);
        o[1] = (unsigned char)mix(in[luma_at(2 * w + n + 1, width)], in[luma_at(2 * w + n + 2, width)], f);
        o[2] = (unsigned char)mix(in[chroma_at(w + m, width)], in[chroma_at(w + m + 1, width)], g);
        o[3] = (unsigned char)mix(in[chroma_at(w + m, width) + 1u], in[chroma_at(w + m + 1, width) + 1u], g);
    }
}

/* ARMv6 media instructions where the compiler does not choose them: bytes 0 and 2, and bytes 1 and 3, of a word as two
 * 16-bit lanes (UXTB16), and a word of two halves (PKHBT, PKHTB). */
#if defined(__arm__) && !defined(__thumb__) && \
    (defined(__ARM_ARCH_7A__) || defined(__ARM_ARCH_7R__) || (defined(__ARM_ARCH) && __ARM_ARCH >= 6))
#define EVEN_BYTES(d, x) __asm__("uxtb16 %0, %1" : "=r"(d) : "r"(x))
#define ODD_BYTES(d, x) __asm__("uxtb16 %0, %1, ror #8" : "=r"(d) : "r"(x))
#define LOW_HIGH(d, low, high, shift) __asm__("pkhbt %0, %1, %2, lsl #" #shift : "=r"(d) : "r"(low), "r"(high))
#define HIGH_LOW(d, high, low, shift) __asm__("pkhtb %0, %1, %2, asr #" #shift : "=r"(d) : "r"(high), "r"(low))
#else
#define EVEN_BYTES(d, x) ((d) = (x) & 0x00ff00ffu)
#define ODD_BYTES(d, x) ((d) = (x) >> 8 & 0x00ff00ffu)
#define LOW_HIGH(d, low, high, shift) ((d) = ((low) & 0xffffu) | ((high) << (shift) & 0xffff0000u))
#define HIGH_LOW(d, high, low, shift) ((d) = ((high) & 0xffff0000u) | ((low) >> (shift) & 0xffffu))
#endif

/* Words [first, end) of a row, all inside it, moved along itself: luma pixel 2w + n from word w + n / 2 (byte n % 2 = odd),
 * chroma sample w + n / 2 (Cb and Cr from bytes 2 and 3). Two lanes of 16 bits a multiply: luma's pixel pair, then Cb and Cr.
 * a * (256 - f) + b * f + 128 = a * 256 + 128 + (b - a) * f lies in each lane, so the borrows between them cancel. */
static inline __attribute__((always_inline)) void row_words(const unsigned char *in, unsigned char *out, int first, int end,
                                                            int half, unsigned int odd, unsigned int f, unsigned int g)
{
    const unsigned int *word = (const unsigned int *)(in + (first + half) * 4);
    unsigned int *o = (unsigned int *)(out + first * 4), now = *word++, round = 0x00800080u, chroma_now, w, t;
    HIGH_LOW(t, now, now, 8);
    ODD_BYTES(chroma_now, t);
    __asm__("" : "+r"(round)); /* kept in a register for the multiply-adds */
    for (w = (unsigned int)(end - first); w; --w) {
        unsigned int next, chroma_next, top, bottom, luma, chroma;
        __builtin_prefetch(word + AHEAD);
        next = *word++;
        HIGH_LOW(t, next, next, 8);
        ODD_BYTES(chroma_next, t);
        if (odd) { /* bytes 1 of now and 0 of next, then 0 and 1 of next */
            LOW_HIGH(t, now, next, 24);
            ODD_BYTES(top, t);
            LOW_HIGH(t, next, next, 8);
            EVEN_BYTES(bottom, t);
        } else { /* bytes 0 and 1 of now, then 1 of now and 0 of next */
            LOW_HIGH(t, now, now, 8);
            EVEN_BYTES(top, t);
            LOW_HIGH(t, now, next, 24);
            ODD_BYTES(bottom, t);
        }
        ODD_BYTES(luma, (top << 8) + round + (bottom - top) * f);
        ODD_BYTES(chroma, (chroma_now << 8) + round + (chroma_next - chroma_now) * g);
        LOW_HIGH(*o, luma | luma >> 8, chroma | chroma >> 8, 16);
        ++o, now = next, chroma_now = chroma_next;
    }
}

static void row_run(const unsigned char *in, unsigned char *out, int from, int to, int luma, int width)
{
    int n = luma >> 16, m = (luma >> 1) >> 16, half = n >> 1, last = width / 2 - 2;
    int first = from, end = to;
    unsigned int f = (unsigned int)(luma >> 8) & 255u, g = (unsigned int)((luma >> 1) >> 8) & 255u, y0 = (unsigned int)n & 1u;
    first = first < -half ? -half : first;
    first = first < -m ? -m : first;
    end = end > last - half + 1 ? last - half + 1 : end;
    end = end > last - m + 1 ? last - m + 1 : end;
    if (first >= end) {
        row_edge(in, out, from, to, luma, width);
        return;
    }
    row_edge(in, out, from, first, luma, width);
    row_edge(in, out, end, to, luma, width);
    if (y0)
        row_words(in, out, first, end, half, 1u, f, g);
    else
        row_words(in, out, first, end, half, 0u, f, g);
}

static void shift_rows(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    const struct pass *p = job;
    unsigned int y, w, words = p->width / 2u, run = p->shear.words;
    for (y = first; y < last; ++y) {
        for (w = 0; w < words; w += run) {
            unsigned int end = w + run < words ? w + run : words;
            row_run(p->source + y * p->pitch, p->output + y * p->pitch, (int)w, (int)end, move(&p->shear, w + end, y),
                    (int)p->width);
        }
        if ((y - first) % LIVE_ROWS == LIVE_ROWS - 1u && !FM_RowLane_live(lane))
            return;
    }
}

FM_ROW_WORK(shift_rows);

/* `words` words of an output row from the same two rows, each byte mixed between them by its word's own weight: bits 16-23
 * of `at`, which goes up by `step` a word. Two bytes at a time: a * (256 - f) + b * f + 128 = a * 256 + 128 + (b - a) * f
 * lies in each 16-bit lane, so the borrows between them cancel. */
static void column_run(const unsigned int *top, const unsigned int *bottom, unsigned int *out, unsigned int words,
                       unsigned int at, unsigned int step)
{
    unsigned int round = 0x00800080u;
    __asm__("" : "+r"(round)); /* kept in a register */
    while (words--) {
        unsigned int f = at >> 16 & 255u, a = *top++, b, x, z, even, odd;
        __builtin_prefetch(bottom + AHEAD);
        b = *bottom++;
        EVEN_BYTES(x, a);
        EVEN_BYTES(z, b);
        even = (x << 8) + round + (z - x) * f;
        ODD_BYTES(x, a);
        ODD_BYTES(z, b);
        odd = (x << 8) + round + (z - x) * f;
        ODD_BYTES(x, even);
        *out++ = x | (odd & 0xff00ff00u);
        at += step;
    }
}

/* Words [from, to) of output row y, each word moved down by the shear at its own pixel pair, from rows of `rows` that are
 * `stride` bytes apart (row r at (r & mask) * stride): a word's two rows change only every 1 / (2 * turn) words, so the
 * cost a word does not grow with the turn. */
static void column_words(const unsigned char *rows, unsigned int stride, unsigned int mask, int last, unsigned int *out,
                         unsigned int from, unsigned int to, const struct FM_FocusAlignShear *s, unsigned int y)
{
    /* move(s, 2w + 1, y) = base + (at + w * step) / 256, rounded down: in 1/65536 pixel and 1/256 of that */
    long long at = (long long)s->across * (int)(2u * from + 1u) + (long long)s->down * (int)y;
    int down = s->base + (int)(at >> 8), step = 2 * s->across, whole = step >> 8;
    unsigned int part = (unsigned int)at & 255u, w = from;
    while (w < to) {
        /* the words before the move can reach the next row, at most whole + 1 a word up or whole down */
        int row = down >> 16, room = whole >= 0 ? (row + 1) * 65536 - down : down - row * 65536 + 1, r = (int)y + row;
        unsigned int n = (unsigned int)room / (unsigned int)(whole >= 0 ? whole + 1 : -whole);
        unsigned int in_row = ((unsigned int)(down - row * 65536) << 8) + part; /* below 1 << 24 */
        n = n < 1u ? 1u : n > to - w ? to - w : n;
        column_run((const unsigned int *)(rows + ((unsigned int)clamp(r, last) & mask) * stride) + w,
                   (const unsigned int *)(rows + ((unsigned int)clamp(r + 1, last) & mask) * stride) + w, out + w, n, in_row,
                   (unsigned int)step);
        in_row += n * (unsigned int)step;
        down = row * 65536 + ((int)in_row >> 8), part = in_row & 255u, w += n;
    }
}

static void shift_columns(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    const struct pass *p = job;
    unsigned int y, from, words = p->width / 2u;
    for (from = 0; from < words; from += TILE_WORDS) {
        for (y = first; y < last; ++y) {
            column_words(p->source, p->pitch, ~0u, (int)p->height - 1, (unsigned int *)(p->output + y * p->pitch), from,
                         from + TILE_WORDS < words ? from + TILE_WORDS : words, &p->shear, y);
            if ((y - first) % LIVE_ROWS == LIVE_ROWS - 1u && !FM_RowLane_live(lane))
                return;
        }
    }
}

FM_ROW_WORK(shift_columns);

/* Both shears in one pass, a strip of columns at a time: the row shear's rows of the strip are made once, as the column
 * shear first needs them, into a ring that stays in the cache, so the picture is read once and written once. */
struct both {
    const unsigned char *source;
    unsigned char *output, *ring;
    unsigned int pitch;
    unsigned short width, height; /* within a 64-bit host's FM_ROW_JOB_BYTES too */
    struct FM_FocusAlignShears shears;
};

/* The rows of the ring the column shear mixes for words [from, to) of row y: the lowest, and the highest + 1. The move
 * is linear along the row, so its ends bound it. Neither goes up as y goes down, because a shear's `down` moves less than
 * a row a row. */
static void rows_mixed(const struct both *p, unsigned int from, unsigned int to, unsigned int y, int *low, int *high)
{
    int last = (int)p->height - 1, a = (int)y + (move(&p->shears.columns, 2u * from + 1u, y) >> 16),
        b = (int)y + (move(&p->shears.columns, 2u * to - 1u, y) >> 16);
    *low = clamp(a < b ? a : b, last);
    *high = clamp((a > b ? a : b) + 1, last);
}

/* The fewest ring rows, a power of two, that hold every row a strip's column runs mix (their moves differ by up to across *
 * pixels, and each mixes two rows), or 0 if more than RING_ROWS. Few rows are used again soon, so the ring stays in the
 * cache instead of going out to memory and back. */
static unsigned int ring_rows(const struct FM_FocusAlignShears *shears)
{
    unsigned long long across = (unsigned long long)(shears->columns.across < 0 ? -(long long)shears->columns.across
                                                                                : shears->columns.across);
    unsigned int need = (unsigned int)(across * 2u * (STRIP_WORDS + 2u * shears->columns.words) >> 24) + 3u, rows = 4u;
    while (rows < need)
        rows *= 2u;
    return rows <= RING_ROWS ? rows : 0u;
}

static void shift_both(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    const struct both *p = job;
    unsigned int strip, y, w, words = p->width / 2u, row_run_words = p->shears.rows.words;
    unsigned char *ring = p->ring + lane->index * RING_ROWS * STRIP_WORDS * 4u;
    unsigned int mask = ring_rows(&p->shears) - 1u;
    for (strip = first; strip < last; ++strip) {
        unsigned int from = strip * STRIP_WORDS, to = from + STRIP_WORDS < words ? from + STRIP_WORDS : words;
        int next = 0, low, high;
        for (y = 0; y < p->height; ++y) {
            unsigned int *out = (unsigned int *)(p->output + y * p->pitch);
            rows_mixed(p, from, to, y, &low, &high);
            for (next = next > low ? next : low; next <= high; ++next) {
                /* the slot as if it held the whole row, for row_run's whole-row word numbers */
                unsigned char *slot = ring + ((unsigned int)next & mask) * STRIP_WORDS * 4u - from * 4u;
                for (w = from / row_run_words * row_run_words; w < to; w += row_run_words) {
                    unsigned int end = w + row_run_words < words ? w + row_run_words : words;
                    row_run(p->source + (unsigned int)next * p->pitch, slot, (int)(w > from ? w : from), (int)(end < to ? end : to),
                            move(&p->shears.rows, w + end, (unsigned int)next), (int)p->width);
                }
            }
            column_words(ring - from * 4u, STRIP_WORDS * 4u, mask, (int)p->height - 1, out, from, to, &p->shears.columns, y);
            if (y % LIVE_ROWS == LIVE_ROWS - 1u && !FM_RowLane_live(lane))
                return;
        }
    }
}

FM_ROW_WORK(shift_both);

int FM_FocusAlign_shiftRows(const struct FM_FocusAlignShear *s, const unsigned char *source, unsigned char *output,
                            unsigned int width, unsigned int height, unsigned int pitch, const struct FM_RowCrew *crew)
{
    struct pass p = {source, output, pitch, width, height, *s};
    return crew->run(crew, shift_rows, &p, sizeof p, height);
}

int FM_FocusAlign_shiftColumns(const struct FM_FocusAlignShear *s, const unsigned char *source, unsigned char *output,
                               unsigned int width, unsigned int height, unsigned int pitch, const struct FM_RowCrew *crew)
{
    struct pass p = {source, output, pitch, width, height, *s};
    return crew->run(crew, shift_columns, &p, sizeof p, height);
}

int FM_FocusAlign_shear(const struct FM_FocusAlignShears *shears, const unsigned char *source, unsigned char *output,
                        unsigned char *ring, unsigned int width, unsigned int height, unsigned int pitch,
                        const struct FM_RowCrew *crew)
{
    struct both p = {source, output, ring, pitch, (unsigned short)width, (unsigned short)height, *shears};
    if (!ring_rows(shears))
        return -1;
    return crew->run(crew, shift_both, &p, sizeof p, (width / 2u + STRIP_WORDS - 1u) / STRIP_WORDS);
}
