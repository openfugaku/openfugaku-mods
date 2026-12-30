/* Focus merge: edge energy at 2, 4 and 8 pixels, less what noise gives, compared over four area sizes. Where a block
 * has too little detail of its own, wider and wider surroundings decide, and where all of those are blurred, such as in
 * front of and behind a short series, what is left of the coarse detail: the least blurred picture has the most. Near a
 * clipped highlight a brighter picture is the blurred one, because defocus spreads a lamp's light outward, and is not
 * taken.
 *
 * Every step works on a strip of columns from the first row to the last, so that the rows it needs stay in a 16 KiB
 * cache. A lane writes its own rows and reads a few beyond them, which an earlier step wrote. */
#include "fm_focus_merge.h"
#include "fm_pixel_lanes.h"

#define SCALES 3u
#define AREAS 4u
#define BLOCK 8u            /* pixels */
#define STRIP 104           /* blocks, a multiple of 8 */
#define LOOK 64             /* blocks of a strip whose edges are found, a multiple of 8: its rows stay in the data cache */
#define GROUP 8u            /* block rows handed out together: a cell of the most reduced map */

#define CLIPPED 245
#define CLIP_REACH 2        /* pixels of the scale */
#define CLIP_ROWS (2 * CLIP_REACH + 1)
#define LAMP_REACH 15       /* blocks */
#define SPILL 6.0f          /* levels */
#define NOISE_SHARE 0.56f
#define NOISE_FLOOR 0.01f
#define DETAIL 1.3f
#define GATE 1.5f
#define COARSE_GATE 0.1f    /* levels squared */
#define COARSE_LIMIT 25.0f  /* keeps one strong edge from deciding for its whole area */
#define LOG_SURE 0.0295588f /* ln 1.03 */
#define LOG_HOLD 0.1823216f /* ln 1.2 */
#define PLAIN_AREAS 2u      /* a block is plain when it and its nearest surroundings have no detail */

/* Noise levels: 16 brightness bands, energies in 16 steps per octave from 2^-12. */
#define BANDS 16u
#define LEVELS 512u
#define BAND_BLOCKS 500u

static const float scale_gain[SCALES] = {1.0f, 0.3f, 0.07f};
#define SCALE_GAIN_SUM 1.37f
static const float area_gain[AREAS] = {1.0f, 0.5f, 0.25f, 0.12f};

/* Symmetric filters, the middle weight first. The first five are boxes of these widths one after the other, whose
 * variances add up to the Gaussian's they stand for. */
struct filter { int radius; float weight[8]; };
static const struct filter sigma_1 = {2, {3 / 9.0f, 2 / 9.0f, 1 / 9.0f}};                                   /* 3 3 */
static const struct filter sigma_2 = {5, {13 / 75.0f, 12 / 75.0f, 9 / 75.0f, 6 / 75.0f, 3 / 75.0f, 1 / 75.0f}}; /* 5 5 3 */
static const struct filter sigma_3 = {7, {19 / 147.0f, 18 / 147.0f, 15 / 147.0f, 12 / 147.0f, 9 / 147.0f, 6 / 147.0f,
                                          3 / 147.0f, 1 / 147.0f}};                                         /* 7 7 3 */
static const struct filter sigma_7 = {4, {9 / 45.0f, 8 / 45.0f, 6 / 45.0f, 3 / 45.0f, 1 / 45.0f}};          /* 3 5 3, of 4 */
static const struct filter sigma_22 = {6, {15 / 105.0f, 14 / 105.0f, 12 / 105.0f, 9 / 105.0f, 6 / 105.0f, 3 / 105.0f,
                                           1 / 105.0f}};                                                    /* 7 5 3, of 8 */
static const struct filter sigma_coarse = {4, {0.2270270f, 0.1945946f, 0.1216216f, 0.0540541f, 0.0162162f}};
static const struct filter mean_9 = {4, {1 / 9.0f, 1 / 9.0f, 1 / 9.0f, 1 / 9.0f, 1 / 9.0f}};
#define REACH 8             /* columns a filter may need beyond the strip, a multiple of 4 */

/* A scale's rows while its edges are found, as words of two pixels. Luma is in steps of 1/2 level at half size and of
 * 1/8 below; smoothed it is in steps of 1/32. */
#define MARGIN 4            /* blocks beyond the strip */
#define ROW_WORDS(scale) (((LOOK + 2 * MARGIN) * 2) >> (scale))
struct rows {
    unsigned int *across[3], *smooth[4], *keep[CLIP_ROWS]; /* a row i is at i % their count */
    unsigned int clipped[CLIP_ROWS];                       /* the row has clipped pixels: keep is 0 near them, else all ones */
    unsigned int sums[LOOK];
    int first, end;                                /* rows whose edges count */
};

struct lane {
    struct rows rows[SCALES];
    unsigned int luma[SCALES][2][ROW_WORDS(0)];
    unsigned int storage[(7 + CLIP_ROWS) * (ROW_WORDS(0) + ROW_WORDS(1) + ROW_WORDS(2))];
    unsigned int kept[ROW_WORDS(0)];
    float line[STRIP + 5 * REACH];
    float value[4][STRIP + 8];
    float smooth[5][STRIP + 8];
    unsigned int noise[SCALES][5][STRIP + 8];
    unsigned int weight[3][STRIP + 8];
    int index[STRIP + 4];                          /* brightness of a row, 2 columns more on each side */
    unsigned char count[1024], lit[1024];          /* the largest picture's columns; rows with lamps */
};

struct small { float *map; int pitch, columns, rows; };

struct FM_FocusMerge {
    int columns, rows;                             /* blocks */
    int pitch, byte_pitch;
    float *best[AREAS], *uncertainty;              /* sharpness seen so far, over four area sizes */
    float *brightness, *coarse;                    /* of the stack; detail of 16 pixels and more */
    float *seen, *energy[SCALES];                  /* of this picture: brightness, edges per scale */
    float *sharpness, *unsure, *detail;            /* what stands out of the noise, what noise could be, the clear part */
    float *win, *spill, *plain;                    /* in the place of the energies, which are not needed by then */
    float *lit;                                    /* 1 near a clipped highlight of the stack or the picture */
    unsigned char *lamp;                           /* the stack is near one */
    unsigned char *wide, *near;                    /* so is the picture: in its row, and in all rows */
    struct small detail_4, detail_8, coarse_4, win_4, work;
    unsigned int *histogram;
    struct lane *lane[FM_ROW_LANES];
    float gain[SCALES];                            /* of each scale's energies, from learn_noise */
    float (*noise)[256];                           /* SCALES of them: times gain, by brightness. Not in here: the
                                                    * tables would be 3 KiB of a caller's stack in FM_FocusMerge_bytes */
};

/* What a lane needs to know, for every step. */
struct work {
    struct FM_FocusMerge *merge;
    const unsigned char *pixels;
    unsigned char *mask;
    unsigned int pitch, mask_pitch, border, skip_clipped;
};

union number { float f; unsigned int u; int i; };

static int at(int value, int count) { return value < 0 ? 0 : value < count ? value : count - 1; }
static int lower(int a, int b) { return a < b ? a : b; }
static int upper(int a, int b) { return a > b ? a : b; }
static float clamp01(float value) { return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value; }
static float maximum(float a, float b) { return a > b ? a : b; }

/* value / 2^down as a float's bits, rounded like the conversion it stands for. Core 1 has no floating point (fm_core_jobs.h). */
static unsigned int float_bits(unsigned int value, unsigned int down)
{
    unsigned int zeros, top;
    if (!value)
        return 0;
    zeros = (unsigned int)__builtin_clz(value);
    top = value << zeros;
    return ((157u - down - zeros) << 23) + (top >> 8) + (top >> 7 & ((top & 0x7fu ? 1u : 0u) | top >> 8) & 1u);
}

/* Natural logarithm of a positive number, within 1e-6 of the mantissa's. */
static float logarithm(float value)
{
    union number v = {value};
    float exponent = (float)((int)(v.u >> 23) - 127), m;
    v.u = (v.u & 0x7fffffu) | 0x3f800000u;
    m = v.f - 1.0f;
    return 0.6931472f * exponent +
           m * (0.9999964f + m * (-0.4998741f + m * (0.3317990f + m * (-0.2407338f + m * (0.1676541f +
           m * (-0.0953294f + m * (0.0360884f + m * -0.0064535f)))))));
}

/* The workspace, part by part. */
struct parts { unsigned char *next; };

static void *part(struct parts *p, unsigned int bytes)
{
    void *start = p->next;
    p->next += (bytes + 31u) & ~31u;
    return start;
}

static struct small small_map(struct parts *p, unsigned int columns, unsigned int rows, unsigned int reduce)
{
    struct small s;
    s.columns = (int)((columns + reduce - 1u) / reduce);
    s.rows = (int)((rows + reduce - 1u) / reduce);
    s.pitch = (s.columns + 7) & ~7;
    s.map = part(p, (unsigned int)(s.pitch * s.rows) * 4u);
    return s;
}

/* A map's pitch in floats: at least `columns`, and a whole number of cache lines with which a strip of the 11 rows a
 * filter of radius 5 reads (16 lines each) lands on no cache set more than twice in a 4 KB way, the EXR II data cache's. */
#define WAY_LINES 128u
#define STRIP_LINES 16u
static unsigned int spread_pitch(unsigned int columns)
{
    unsigned char sets[WAY_LINES];
    unsigned int lines = (columns + 7u) / 8u, i, k, most;
    for (;; ++lines) {
        for (i = 0; i < WAY_LINES; ++i)
            sets[i] = 0;
        for (most = 0, k = 0; k < 11u; ++k)
            for (i = 0; i < STRIP_LINES; ++i) {
                unsigned int set = (k * lines + i) % WAY_LINES;
                if (++sets[set] > most)
                    most = sets[set];
            }
        if (most <= 2u)
            return lines * 8u;
    }
}

/* Fills m, which may lie at the start of the workspace, and moves p to its end. */
static struct FM_FocusMerge *lay_out(struct parts *p, unsigned int width, unsigned int height, struct FM_FocusMerge *m)
{
    unsigned int columns = width / BLOCK, rows = height / BLOCK, pitch = spread_pitch(columns), bytes = pitch * rows * 4u;
    unsigned int byte_pitch = (columns + 31u) & ~31u, i;
    (void)part(p, sizeof *m);
    m->columns = (int)columns;
    m->rows = (int)rows;
    m->pitch = (int)pitch;
    m->byte_pitch = (int)byte_pitch;
    for (i = 0; i < AREAS; ++i)
        m->best[i] = part(p, bytes);
    m->uncertainty = part(p, bytes);
    m->brightness = part(p, bytes);
    m->coarse = part(p, bytes);
    m->seen = part(p, bytes);
    for (i = 0; i < SCALES; ++i)
        m->energy[i] = part(p, bytes);
    m->win = m->energy[0];
    m->spill = m->energy[1];
    m->plain = m->energy[2];
    m->sharpness = part(p, bytes);
    m->unsure = part(p, bytes);
    m->detail = part(p, bytes);
    m->lit = part(p, bytes);
    m->lamp = part(p, byte_pitch * rows);
    m->wide = part(p, byte_pitch * rows);
    m->near = part(p, byte_pitch * rows);
    m->detail_4 = small_map(p, columns, rows, 4u);
    m->detail_8 = small_map(p, columns, rows, 8u);
    m->coarse_4 = small_map(p, columns, rows, 4u);
    m->win_4 = small_map(p, columns, rows, 4u);
    m->work = small_map(p, columns, rows, 4u);
    m->histogram = part(p, BANDS * LEVELS * 4u);
    m->noise = part(p, SCALES * sizeof *m->noise);
    for (i = 0; i < FM_ROW_LANES; ++i)
        m->lane[i] = part(p, sizeof(struct lane));
    return m;
}

unsigned int FM_FocusMerge_bytes(unsigned int width, unsigned int height)
{
    struct FM_FocusMerge m;
    struct parts p = {(unsigned char *)32};
    if (width % BLOCK || height % BLOCK || width < 128u || height < 128u || width > 8192u || height > 8192u)
        return 0;
    lay_out(&p, width, height, &m);
    return (unsigned int)(unsigned long)p.next - 32u;
}

/* Half-size luma of one row, `words` words from pixel `x` on: a source word is one pixel there. Columns outside the
 * picture repeat its edge. */
static void luma_row(const struct work *w, int columns, int rows, int x, int y, int words, unsigned int *out)
{
    const unsigned int *a = (const unsigned int *)(w->pixels + (unsigned int)at(y, rows) * 2u * w->pitch);
    const unsigned int *b = (const unsigned int *)((const unsigned char *)a + w->pitch);
    unsigned int *end = out + lower(words, (columns - x) / 2), *last = out + words, *start = out + upper(-x, 0) / 2, *edge;
    a += upper(x, 0);
    b += upper(x, 0);
    edge = start;
    out = start;
    while (out < end) {
        unsigned int top0 = a[0], top1 = a[1], low0 = b[0], low1 = b[1];
        out[0] = (add_bytes(pack(low0, low1), add_bytes(pack(top0, top1), 0x10001u)) >> 1) & 0x1ff01ffu;
        top0 = a[2], top1 = a[3], low0 = b[2], low1 = b[3];
        out[1] = (add_bytes(pack(low0, low1), add_bytes(pack(top0, top1), 0x10001u)) >> 1) & 0x1ff01ffu;
        a += 4;
        b += 4;
        out += 2;
    }
    for (; out < last; ++out)
        *out = (end[-1] >> 16) * 0x10001u;
    while (edge > last - words)
        *--edge = (start[0] & 0xffffu) * 0x10001u;
}

/* The next smaller scale's row from two rows of 11 bits (from half size: 9, whose sum needs no rounding). */
static void halve(const unsigned int *a, const unsigned int *b, int words, unsigned int shift, unsigned int *out)
{
    unsigned int round = shift ? 0x20002u : 0u, *end = out + words;
    for (; out < end; a += 2, b += 2) {
        unsigned int left = a[0] + b[0], right = a[1] + b[1];
        left += left >> 16;
        right += right >> 16;
        *out++ = ((pack(left, right) + round) >> shift) & 0x7ff07ffu;
    }
}

static void across(const unsigned int *p, int words, unsigned int *out)
{
    const unsigned int *end = p + words - 1;
    unsigned int before = *p++, here = *p++, next;
    for (++out; p <= end; before = here, here = next) {
        next = *p++;
        *out++ = (before >> 16 | here << 16) + 2u * here + (here >> 16 | next << 16);
    }
}

static void down(const unsigned int *a, const unsigned int *b, const unsigned int *c, int words, unsigned int shift,
                 unsigned int *out)
{
    unsigned int *end = out + words;
    if (shift)
        for (; out < end; ++out)
            *out = ((*a++ + 2u * *b++ + *c++) >> 2) & 0x3fff3fffu;
    else
        for (; out < end; out += 2, a += 2, b += 2, c += 2) {
            out[0] = a[0] + 2u * b[0] + c[0];
            out[1] = a[1] + 2u * b[1] + c[1];
        }
}

/* Add a row's squared edges to its blocks' sums; `keep` is 0 for pixels that do not count. */
static inline __attribute__((always_inline)) void add_edges(const unsigned int *a, const unsigned int *b, const unsigned int *c,
                                                            const unsigned int *keep, unsigned int scale, unsigned int *sums)
{
    unsigned int before = b[-1], here = b[0], next, *end = sums + LOOK, edge, i;
#define EDGE(i) \
    next = b[(i) + 1]; \
    edge = sub16(a[i] + c[i] + (before >> 16 | here << 16) + (here >> 16 | next << 16), here << 2); \
    if (keep) \
        edge &= keep[i]; \
    before = here; \
    here = next
    if (scale == 2u)
        for (i = 0; sums < end; ++i, sums += 2) {
            EDGE(i);
            sums[0] = add_squares(edge & 0xffffu, sums[0]);
            sums[1] = add_squares(edge >> 16, sums[1]);
        }
    else if (scale == 1u)
        for (i = 0; sums < end; ++i, ++sums) {
            EDGE(i);
            *sums = add_squares(edge, *sums);
        }
    else
        for (; sums < end; ++sums, a += 2, b += 2, c += 2) {
            unsigned int sum = *sums;
            EDGE(0);
            sum = add_squares(edge, sum);
            EDGE(1);
            *sums = add_squares(edge, sum);
            if (keep)
                keep += 2;
        }
#undef EDGE
}

/* Whether a row has a pixel over the limit; if so `keep` is 0 for pixels within CLIP_REACH of one, else all ones. */
static unsigned int find_clipped(const unsigned int *luma, int words, unsigned int limit, unsigned int *keep)
{
    unsigned int over = 0, bias = (0x7fffu - limit) * 0x10001u;
    unsigned short *kept = (unsigned short *)keep;
    int x, i;
    for (x = 0; x < words; x += 2)
        over |= (luma[x] + bias) | (luma[x + 1] + bias);
    if (!(over & 0x80008000u))
        return 0;
    for (x = 0; x < words; ++x)
        keep[x] = ~0u;
    for (x = 0; x < 2 * words; ++x)
        if ((luma[x / 2] >> (x % 2 * 16) & 0xffffu) > limit)
            for (i = at(x - CLIP_REACH, 2 * words); i <= at(x + CLIP_REACH, 2 * words); ++i)
                kept[i] = 0;
    return 1;
}

/* Take row y of a scale; the edges of row y - CLIP_REACH are then known. */
static void enter_row(struct lane *l, unsigned int scale, int y, const unsigned int *luma, unsigned int clip)
{
    struct rows *r = &l->rows[scale];
    const unsigned int *keep = 0, *a, *b, *c;
    int words = ROW_WORDS(scale), edge = y - CLIP_REACH, margin = (2 * MARGIN) >> scale, i, x;
    if (y < r->first - CLIP_REACH || y >= r->end + CLIP_REACH)
        return;
    r->clipped[(unsigned int)(y + CLIP_ROWS) % CLIP_ROWS] = clip && find_clipped(luma, words, scale ? CLIPPED * 8 : CLIPPED * 2,
                                                                  r->keep[(unsigned int)(y + CLIP_ROWS) % CLIP_ROWS]);
    across(luma, words, r->across[(unsigned int)(y + 3) % 3u]);
    if (y > r->first - CLIP_REACH + 1)
        down(r->across[(unsigned int)(y + 1) % 3u], r->across[(unsigned int)(y + 2) % 3u], r->across[(unsigned int)(y + 3) % 3u],
             words, scale, r->smooth[(unsigned int)(y + 3) % 4u]);
    if (edge < r->first)
        return;
    for (i = 0; i < CLIP_ROWS; ++i)
        if (r->clipped[i]) {
            for (x = margin; x < words - margin; ++x)
                l->kept[x] = keep ? l->kept[x] & r->keep[i][x] : r->keep[i][x];
            keep = l->kept + margin;
        }
    a = r->smooth[(unsigned int)(edge + 3) % 4u] + margin;
    b = r->smooth[(unsigned int)(edge + 4) % 4u] + margin;
    c = r->smooth[(unsigned int)(edge + 5) % 4u] + margin;
    if (scale == 0u)
        keep ? add_edges(a, b, c, keep, 0u, r->sums) : add_edges(a, b, c, 0, 0u, r->sums);
    else if (scale == 1u)
        keep ? add_edges(a, b, c, keep, 1u, r->sums) : add_edges(a, b, c, 0, 1u, r->sums);
    else
        keep ? add_edges(a, b, c, keep, 2u, r->sums) : add_edges(a, b, c, 0, 2u, r->sums);
}

static void start_rows(struct lane *l, int first, int end)
{
    unsigned int scale, i, *next = l->storage;
    for (scale = 0; scale < SCALES; ++scale) {
        struct rows *r = &l->rows[scale];
        for (i = 0; i < 3u; ++i, next += ROW_WORDS(scale))
            r->across[i] = next;
        for (i = 0; i < 4u; ++i, next += ROW_WORDS(scale))
            r->smooth[i] = next;
        for (i = 0; i < CLIP_ROWS; ++i, next += ROW_WORDS(scale)) {
            r->keep[i] = next;
            r->clipped[i] = 0;
        }
        for (i = 0; i < LOOK; ++i)
            r->sums[i] = 0;
        r->first = first * (4 >> scale);
        r->end = end * (4 >> scale);
    }
}

/* The blocks within LAMP_REACH columns of a clipped one, for some rows. */
static void find_wide(struct FM_FocusMerge *m, int first, int end)
{
    unsigned int clipped = float_bits(CLIPPED, 0);
    int columns = m->columns, x, y, until;
    for (y = first; y < end; ++y) {
        const union number *seen = (const union number *)m->seen + y * m->pitch;
        unsigned char *out = m->wide + y * m->byte_pitch;
        for (x = 0, until = -1; x < columns; ++x) { /* a lamp to the left or here, then one to the right */
            if (seen[x].u > clipped)
                until = x + LAMP_REACH;
            out[x] = x <= until;
        }
        for (x = columns - 1, until = columns; x >= 0; --x) {
            if (seen[x].u > clipped)
                until = x - LAMP_REACH;
            out[x] |= x >= until;
        }
    }
}

/* Brightness and the mean squared Laplacian of the smoothed picture per scale, for some block rows of
 * one strip. With clip, pixels within CLIP_REACH of a clipped one count as 0: where a blurred lamp reaches white there
 * is a kink, not detail. */
static int measure_pixels(const struct work *w, struct lane *l, int strip, int first, int end, const struct FM_RowLane *lane)
{
    struct FM_FocusMerge *m = w->merge;
    int half_columns = m->columns * 4, half_rows = m->rows * 4, width = lower(LOOK, m->columns - strip), y, x;
    unsigned int scale;
    start_rows(l, first, end);
    for (y = 4 * (first - CLIP_REACH); y < 4 * (end + CLIP_REACH); ++y) {
        unsigned int *half = l->luma[0][y & 1], *quarter, *eighth;
        luma_row(w, half_columns, half_rows, 4 * (strip - MARGIN), y, ROW_WORDS(0), half);
        enter_row(l, 0u, y, half, w->skip_clipped);
        if (y & 1) {
            quarter = l->luma[1][y >> 1 & 1];
            halve(l->luma[0][0], half, ROW_WORDS(1), 0u, quarter);
            enter_row(l, 1u, y >> 1, quarter, w->skip_clipped);
        }
        if ((y & 3) == 3) {
            int row = y >> 2;
            eighth = l->luma[2][0];
            halve(l->luma[1][0], l->luma[1][1], ROW_WORDS(2), 2u, eighth);
            enter_row(l, 2u, row, eighth, w->skip_clipped);
            if (row >= first && row < end) {
                const unsigned short *value = (const unsigned short *)eighth + MARGIN;
                union number *seen = (union number *)m->seen + row * m->pitch + strip;
                for (x = 0; x < width; ++x)
                    seen[x].u = float_bits(value[x], 3u);
            }
        }
        for (scale = 0; scale < SCALES; ++scale) { /* a block row ends with the row entered CLIP_REACH after its last */
            int per_block = 4 >> scale, last = (y >> scale) - CLIP_REACH, row;
            unsigned int *sums = l->rows[scale].sums;
            union number *energy;
            if (((y + 1) & ((1 << scale) - 1)) || ((last + 1) & (per_block - 1)) || last < l->rows[scale].first || last >= l->rows[scale].end)
                continue;
            row = last / per_block;
            energy = (union number *)m->energy[scale] + row * m->pitch + strip;
            for (x = 0; x < width; ++x) {
                energy[x].u = float_bits(sums[x], 14u - 2u * scale); /* sums of squares in steps of 1/32 level */
                sums[x] = 0;
            }
            for (; x < LOOK; ++x)
                sums[x] = 0;
        }
        if ((y & 3) == 3 && !FM_RowLane_live(lane))
            return 0;
    }
    return 1;
}

/* Columns x0 to x1 of a map's row y, filtered down and across. Rows and columns outside the map repeat its edge.
 * x0 is a multiple of 4; up to 3 values past x1 are written too. The taps are written out for the radii of
 * sigma_2 and sigma_1, most of the work, so weights and offsets stay in registers; every sum adds the same terms in
 * the same order as filter_any's. */
#define TAP_DOWN(n) \
    b = a - above[n]; c = a + below[n]; \
    s0 += w##n * (b[0] + c[0]); s1 += w##n * (b[1] + c[1]); s2 += w##n * (b[2] + c[2]); s3 += w##n * (b[3] + c[3]);
#define TAP_ACROSS(n) \
    s0 += w##n * (a[-(n)] + a[n]); s1 += w##n * (a[1 - (n)] + a[1 + (n)]); \
    s2 += w##n * (a[2 - (n)] + a[2 + (n)]); s3 += w##n * (a[3 - (n)] + a[3 + (n)]);
#define TAPS_2(T) T(1) T(2)
#define TAPS_5(T) T(1) T(2) T(3) T(4) T(5)
#define FILTER(R) \
static void filter_##R(const float *map, int pitch, int columns, int rows, int y, int x0, int x1, const struct filter *f, \
                       float *line, float *out) \
{ \
    const float w0 = f->weight[0], w1 = f->weight[1], w2 = f->weight[2], w3 = f->weight[3], w4 = f->weight[4], \
                w5 = f->weight[5]; \
    int from = upper(x0 - ((R + 3) & ~3), 0), to = lower(x1 + 3 + R, columns), x, n, above[8], below[8]; \
    float *l = line + 2 * REACH - x0; \
    const float *row = map + y * pitch; \
    (void)w3; (void)w4; (void)w5; \
    above[0] = below[0] = 0; \
    for (n = 1; n <= R; ++n) { \
        above[n] = above[n - 1] + (y - n >= 0 ? pitch : 0); \
        below[n] = below[n - 1] + (y + n < rows ? pitch : 0); \
    } \
    for (x = from; x < to; x += 4) { \
        const float *a = row + x, *b, *c; \
        float s0 = w0 * a[0], s1 = w0 * a[1], s2 = w0 * a[2], s3 = w0 * a[3]; \
        TAPS_##R(TAP_DOWN) \
        l[x] = s0; l[x + 1] = s1; l[x + 2] = s2; l[x + 3] = s3; \
    } \
    for (x = from ? x0 - REACH - 1 : -1; x >= x0 - REACH; --x) \
        l[x] = l[0]; \
    for (x = to < columns ? x1 + REACH : to; x < x1 + REACH; ++x) \
        l[x] = l[columns - 1]; \
    for (x = x0; x < x1; x += 4, out += 4) { \
        const float *a = l + x; \
        float s0 = w0 * a[0], s1 = w0 * a[1], s2 = w0 * a[2], s3 = w0 * a[3]; \
        TAPS_##R(TAP_ACROSS) \
        out[0] = s0; out[1] = s1; out[2] = s2; out[3] = s3; \
    } \
}
FILTER(2)
FILTER(5)

static void filter_any(const float *map, int pitch, int columns, int rows, int y, int x0, int x1, const struct filter *f,
                       float *line, float *out)
{
    int radius = f->radius, from = upper(x0 - REACH, 0), to = lower(x1 + REACH, columns), x, n, above[8], below[8];
    float *l = line + 2 * REACH - x0;
    const float *row = map + y * pitch;
    for (n = 1; n <= radius; ++n) {
        above[n] = y - n >= 0 ? pitch : 0;
        below[n] = y + n < rows ? pitch : 0;
    }
    for (x = from; x < to; x += 4) {
        const float *a = row + x, *b = a, *c = a;
        float k = f->weight[0], s0 = k * a[0], s1 = k * a[1], s2 = k * a[2], s3 = k * a[3];
        for (n = 1; n <= radius; ++n) {
            b -= above[n];
            c += below[n];
            k = f->weight[n];
            s0 += k * (b[0] + c[0]);
            s1 += k * (b[1] + c[1]);
            s2 += k * (b[2] + c[2]);
            s3 += k * (b[3] + c[3]);
        }
        l[x] = s0;
        l[x + 1] = s1;
        l[x + 2] = s2;
        l[x + 3] = s3;
    }
    for (x = from - 1; x >= x0 - REACH; --x)
        l[x] = l[0];
    for (x = to; x < x1 + REACH; ++x)
        l[x] = l[columns - 1];
    for (x = x0; x < x1; x += 4, out += 4) {
        const float *a = l + x;
        float k = f->weight[0], s0 = k * a[0], s1 = k * a[1], s2 = k * a[2], s3 = k * a[3];
        for (n = 1; n <= radius; ++n) {
            const float *b = a - n, *c = a + n;
            k = f->weight[n];
            s0 += k * (b[0] + c[0]);
            s1 += k * (b[1] + c[1]);
            s2 += k * (b[2] + c[2]);
            s3 += k * (b[3] + c[3]);
        }
        out[0] = s0;
        out[1] = s1;
        out[2] = s2;
        out[3] = s3;
    }
}

static void filter(const float *map, int pitch, int columns, int rows, int y, int x0, int x1, const struct filter *f,
                   float *line, float *out)
{
    switch (f->radius) {
    case 2: filter_2(map, pitch, columns, rows, y, x0, x1, f, line, out); break;
    case 5: filter_5(map, pitch, columns, rows, y, x0, x1, f, line, out); break;
    default: filter_any(map, pitch, columns, rows, y, x0, x1, f, line, out); break;
    }
}

static void filter_row(const struct FM_FocusMerge *m, const float *map, int y, int x0, int x1, const struct filter *f,
                       struct lane *l, float *out)
{
    filter(map, m->pitch, m->columns, m->rows, y, x0, x1, f, l->line, out);
}

/* A whole reduced map, in place. */
static void filter_small(struct small *s, struct small *work, const struct filter *f, struct lane *l)
{
    int x, y;
    for (y = 0; y < s->rows; ++y)
        for (x = 0; x < s->columns; x += STRIP)
            filter(s->map, s->pitch, s->columns, s->rows, y, x, lower(x + STRIP, s->columns), f, l->line, work->map + y * s->pitch + x);
    for (y = 0; y < s->rows * s->pitch; ++y)
        s->map[y] = work->map[y];
}

/* Columns x0 to x1 of row y of a map `reduce` times as large, between the middles of the reduced map's cells. */
static void enlarge(const struct small *s, int shift, int y, int x0, int x1, float *out)
{
    int reduce = 1 << shift, cell = 2 * reduce; /* in half columns */
    int v = 2 * y + 1 - reduce, row = v < 0 ? 0 : v >> (shift + 1), x = x0;
    float fraction = v < 0 ? 0.0f : (float)(v - row * cell) / (float)cell, step = 1.0f / (float)reduce;
    const float *a = s->map + row * s->pitch, *b = s->map + at(row + 1, s->rows) * s->pitch;
    while (x < x1) {
        int u = 2 * x + 1 - reduce, column = u >> (shift + 1), end = lower(column * reduce + reduce + reduce / 2, x1);
        int left = at(column, s->columns), right = at(column + 1, s->columns);
        float here = a[left] + (b[left] - a[left]) * fraction, slope = (a[right] + (b[right] - a[right]) * fraction - here) * step;
        here += slope * ((float)(u - column * cell) * 0.5f);
        for (; x < end; ++x, here += slope)
            *out++ = here;
    }
}

/* A row's brightness as an index of the noise tables, for the columns of a strip and 2 more on each side. */
static void enter_brightness(const struct FM_FocusMerge *m, int y, int x0, int x1, int *index)
{
    const float *seen = m->seen + at(y, m->rows) * m->pitch;
    int count = x1 - x0, x;
    for (x = 0; x < count; ++x)
        index[x] = (int)(seen[x0 + x] + 0.5f);
    for (x = 1; x <= 2; ++x) {
        index[-x] = x0 ? (int)(seen[x0 - x] + 0.5f) : index[0];
        index[count + x - 1] = x1 < m->columns ? (int)(seen[at(x1 + x - 1, m->columns)] + 0.5f) : index[count - 1];
    }
}

/* This picture's noise by brightness at one scale, the largest of the 5 columns around each, as numbers' bits: they
 * compare like the numbers. */
static void enter_noise(const struct FM_FocusMerge *m, unsigned int scale, const int *index, int count, unsigned int *out)
{
    const unsigned int *table = (const unsigned int *)m->noise[scale];
    unsigned int a = table[index[-2]], b = table[index[-1]], c = table[index[0]], d = table[index[1]], pair, last;
    int x;
    last = a > b ? a : b;
    pair = b > c ? b : c;
    for (x = 0; x < count; ++x) { /* pairs (x - 2, x - 1), (x - 1, x) and (x, x + 1), then x + 2 */
        unsigned int next = c > d ? c : d, top = last > next ? last : next;
        c = d;
        d = table[index[x + 2]];
        out[x] = top > d ? top : d;
        last = pair;
        pair = next;
    }
}

static void largest_of_5(unsigned int (*rows)[STRIP + 8], int count, unsigned int *out)
{
    const unsigned int *a = rows[0], *b = rows[1], *c = rows[2], *d = rows[3], *e = rows[4], *end = a + count;
    while (a < end) {
        unsigned int top = *a++, v = *b++;
        top = v > top ? v : top;
        v = *c++;
        top = v > top ? v : top;
        v = *d++;
        top = v > top ? v : top;
        v = *e++;
        *out++ = v > top ? v : top;
    }
}

/* Edges of the smoothed brightness, squared, for the reduced map: how much detail of 16 pixels and more there is. */
static void add_coarse(const struct FM_FocusMerge *m, struct lane *l, int y, int x0, int x1)
{
    const float *above = l->smooth[(unsigned int)(y + 3) % 5u], *here = l->smooth[(unsigned int)(y + 5) % 5u];
    const float *below = l->smooth[(unsigned int)(y + 7) % 5u];
    float *cell = m->coarse_4.map + y / 4 * m->coarse_4.pitch + x0 / 4;
    int x, rows = lower(4, m->rows - (y & ~3)), end;
    for (x = x0; x < x1; x = end, ++cell) {
        float sum = 0.0f;
        for (end = lower(x + 4, x1); x < end; ++x) {
            int i = x - x0 + 4;
            float edge = above[i] + below[i] + here[i - 2] + here[i + 2] - 4.0f * here[i];
            edge *= edge;
            sum += edge < COARSE_LIMIT ? edge : COARSE_LIMIT;
        }
        sum *= 1.0f / (float)(rows * (end - ((end - 1) & ~3)));
        *cell = (y & 3) ? *cell + sum : sum;
    }
}

/* A strip's smoothed brightness with 4 columns more on each side, of which 2 are used. */
static void enter_smooth(const struct FM_FocusMerge *m, struct lane *l, int y, int x0, int x1)
{
    float *out = l->smooth[(unsigned int)(y + 5) % 5u];
    int from = upper(x0 - 4, 0), to = lower(x1 + 4, m->columns), x;
    filter_row(m, m->seen, at(y, m->rows), from, to, &sigma_coarse, l, out + 4 + from - x0);
    for (x = from - x0 + 3; x >= 0; --x)
        out[x] = out[x + 1];
    for (x = to - x0 + 4; x < x1 - x0 + 8; ++x)
        out[x] = out[x - 1];
}

/* One scale's edges over the noise of a strip's rows, added into sharpness and unsure. A scale at a time, so one
 * energy map's filter window stays in the data cache. */
static int add_scale(const struct work *w, struct lane *l, unsigned int scale, int strip, int x1, int first, int end,
                     const struct FM_RowLane *lane)
{
    struct FM_FocusMerge *m = w->merge;
    int count = x1 - strip, x, y;
    float *energy = l->value[0], gain = m->gain[scale];
    union number *noise = (union number *)l->value[2];
    for (y = first - 2; y < first + 2; ++y) {
        enter_brightness(m, y, strip, x1, l->index + 2);
        enter_noise(m, scale, l->index + 2, count, l->noise[scale][(unsigned int)(y + 5) % 5u]);
    }
    for (y = first; y < end; ++y) {
        int i = y * m->pitch + strip;
        float *total = m->sharpness + i, *sure = m->unsure + i;
        enter_brightness(m, y + 2, strip, x1, l->index + 2);
        enter_noise(m, scale, l->index + 2, count, l->noise[scale][(unsigned int)(y + 7) % 5u]);
        largest_of_5(l->noise[scale], count, &noise[0].u);
        filter_row(m, m->energy[scale], y, strip, x1, &sigma_2, l, energy);
        for (x = 0; x < count; ++x) {
            union number over;
            float floor = noise[x].f;
            over.f = energy[x] * gain - NOISE_SHARE * floor;
            over.i &= ~(over.i >> 31);
            total[x] = scale ? total[x] + over.f : over.f;
            sure[x] = scale ? sure[x] + floor : floor;
        }
        if (!FM_RowLane_live(lane))
            return 0;
    }
    return 1;
}

/* Sharpness, uncertainty and clear detail of one strip, and the reduced maps. */
static int measure_sharpness(const struct work *w, struct lane *l, int strip, int first, int end, const struct FM_RowLane *lane)
{
    struct FM_FocusMerge *m = w->merge;
    int x1 = lower(strip + STRIP, m->columns), count = x1 - strip, x, y;
    unsigned int scale;
    for (scale = 0; scale < SCALES; ++scale)
        if (!add_scale(w, l, scale, strip, x1, first, end, lane))
            return 0;
    for (y = first - 2; y < first + 2; ++y)
        enter_smooth(m, l, y, strip, x1);
    for (y = first; y < end; ++y) {
        int i = y * m->pitch + strip;
        float *sharpness = m->sharpness + i, *unsure = m->unsure + i, *detail = m->detail + i, *cell, sum;
        const float *uncertainty = m->uncertainty + i;
        int rows = lower(4, m->rows - (y & ~3)), stop;
        enter_smooth(m, l, y + 2, strip, x1);
        add_coarse(m, l, y, strip, x1);
        for (x = 0; x < count; ++x) {
            float own = sharpness[x], doubt = maximum(unsure[x] * (1.0f / SCALE_GAIN_SUM), uncertainty[x]);
            float gate = DETAIL * doubt;
            unsure[x] = doubt;
            detail[x] = own <= gate ? 0.0f : own >= 2.0f * gate ? own : own * (own / gate - 1.0f);
        }
        for (x = 0, cell = m->detail_4.map + y / 4 * m->detail_4.pitch + strip / 4; x < count; ++cell) {
            for (sum = 0.0f, stop = lower(x + 4, count); x < stop; ++x)
                sum += detail[x];
            sum *= 1.0f / (float)(rows * (stop - ((stop - 1) & ~3)));
            *cell = (y & 3) ? *cell + sum : sum;
        }
        if (!FM_RowLane_live(lane))
            return 0;
    }
    return 1;
}

static void look(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    const struct work *w = job;
    struct FM_FocusMerge *m = w->merge;
    int start = (int)(first * GROUP), end = lower((int)(last * GROUP), m->rows), strip;
    for (strip = 0; strip < m->columns; strip += LOOK)
        if (!measure_pixels(w, m->lane[lane->index], strip, start, end, lane))
            return;
    find_wide(m, start, end);
}

/* The blocks within LAMP_REACH rows of a wide one, for some rows, and those where the stack's are added. */
static void find_lamps(struct FM_FocusMerge *m, int first, int end, unsigned char *count)
{
    int columns = m->columns, rows = m->rows, pitch = m->byte_pitch, x, y;
    for (x = 0; x < columns; ++x)
        count[x] = 0;
    for (y = upper(first - LAMP_REACH, 0); y < lower(first + LAMP_REACH, rows); ++y)
        for (x = 0; x < columns; ++x)
            count[x] = (unsigned char)(count[x] + m->wide[y * pitch + x]);
    for (y = first; y < end; ++y) {
        const unsigned char *enters = m->wide + (y + LAMP_REACH) * pitch, *leaves = m->wide + (y - LAMP_REACH) * pitch;
        const unsigned char *lamp = m->lamp + y * pitch;
        unsigned char *near = m->near + y * pitch;
        float *lit = m->lit + y * m->pitch;
        if (y + LAMP_REACH < rows)
            for (x = 0; x < columns; ++x)
                count[x] = (unsigned char)(count[x] + enters[x]);
        for (x = 0; x < columns; ++x) {
            near[x] = count[x] != 0;
            lit[x] = near[x] | lamp[x] ? 1.0f : 0.0f;
        }
        if (y >= LAMP_REACH)
            for (x = 0; x < columns; ++x)
                count[x] = (unsigned char)(count[x] - leaves[x]);
    }
}

static void measure(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    const struct work *w = job;
    struct FM_FocusMerge *m = w->merge;
    struct lane *l = m->lane[lane->index];
    int start = (int)(first * GROUP), end = lower((int)(last * GROUP), m->rows), strip;
    for (strip = 0; strip < m->columns; strip += STRIP)
        if (!measure_sharpness(w, l, strip, start, end, lane))
            return;
    find_lamps(m, start, end, l->count);
}

/* Energy of noise alone at one scale by brightness: the 10th percentile of the blocks as bright, after a 9 x 9 mean. */
static void learn_noise(struct FM_FocusMerge *m, unsigned int scale)
{
    float level[BANDS], *noise = m->noise[scale], top = NOISE_FLOOR;
    unsigned int *histogram = m->histogram, i, band, known = 0, centers[BANDS];
    struct lane *l = m->lane[0];
    int x, y, strip;
    for (i = 0; i < BANDS * LEVELS; ++i)
        histogram[i] = 0;
    for (strip = 0; strip < m->columns; strip += STRIP)
        for (y = 0; y < m->rows; ++y) {
            const float *seen = m->seen + y * m->pitch + strip;
            int count = lower(STRIP, m->columns - strip);
            filter_row(m, m->energy[scale], y, strip, strip + count, &mean_9, l, l->value[0]);
            for (x = 0; x < count; ++x) {
                union number v = {l->value[0][x]};
                int bin = (int)(v.u >> 19) - ((127 - 12) << 4);
                ++histogram[(unsigned int)(int)seen[x] / 16u * LEVELS + (unsigned int)at(bin, (int)LEVELS)];
            }
        }
    for (band = 0; band < BANDS; ++band) {
        const unsigned int *h = histogram + band * LEVELS;
        unsigned int count = 0, seen = 0, bin;
        float rank;
        for (bin = 0; bin < LEVELS; ++bin)
            count += h[bin];
        if (count <= BAND_BLOCKS)
            continue;
        rank = 0.1f * (float)(count - 1u);
        for (bin = 0; (float)(seen + h[bin]) <= rank; ++bin)
            seen += h[bin];
        {
            union number low = {0}, high = {0};
            low.u = (bin + ((127u - 12u) << 4)) << 19;
            high.u = (bin + 1u + ((127u - 12u) << 4)) << 19;
            level[known] = low.f + (high.f - low.f) * (rank - (float)seen) / (float)h[bin];
        }
        centers[known++] = band * 16u + 8u;
    }
    for (i = 0; i < 256u; ++i) {
        for (band = 0; band < known && centers[band] <= i; ++band) {}
        noise[i] = !known ? NOISE_FLOOR : band == 0 ? level[0] : band == known ? level[known - 1u] :
                   level[band - 1u] + (level[band] - level[band - 1u]) * (float)(i - centers[band - 1u]) /
                                          (float)(centers[band] - centers[band - 1u]);
        noise[i] = maximum(noise[i], NOISE_FLOOR);
        top = maximum(top, noise[i]);
    }
    for (i = 0; i < 256u; ++i)
        noise[i] *= scale_gain[scale] / top;
    m->gain[scale] = scale_gain[scale] / top;
}

/* The wide areas' blurs on the reduced maps. */
static void blur_small(struct FM_FocusMerge *m)
{
    struct small *from = &m->detail_4, *to = &m->detail_8;
    int x, y;
    for (y = 0; y < to->rows; ++y)
        for (x = 0; x < to->columns; ++x) {
            const float *a = from->map + 2 * y * from->pitch + 2 * x, *b = 2 * y + 1 < from->rows ? a + from->pitch : a;
            int right = 2 * x + 1 < from->columns;
            to->map[y * to->pitch + x] = 0.25f * (a[0] + a[right] + b[0] + b[right]);
        }
    filter_small(to, &m->work, &sigma_22, m->lane[0]);
    filter_small(from, &m->work, &sigma_7, m->lane[0]);
    filter_small(&m->coarse_4, &m->work, &sigma_7, m->lane[0]);
}

/* Remember the first picture. */
static void remember(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    const struct work *w = job;
    struct FM_FocusMerge *m = w->merge;
    struct lane *l = m->lane[lane->index];
    int start = (int)(first * GROUP), end = lower((int)(last * GROUP), m->rows), strip, x, y;
    for (strip = 0; strip < m->columns; strip += STRIP)
        for (y = start; y < end; ++y) {
            int i = y * m->pitch + strip, x1 = lower(strip + STRIP, m->columns);
            if (!FM_RowLane_live(lane))
                return;
            filter_row(m, m->detail, y, strip, x1, &sigma_2, l, l->value[0]);
            enlarge(&m->detail_4, 2, y, strip, x1, m->best[2] + i);
            enlarge(&m->detail_8, 3, y, strip, x1, m->best[3] + i);
            enlarge(&m->coarse_4, 2, y, strip, x1, m->coarse + i);
            for (x = 0; x < x1 - strip; ++x) {
                m->best[0][i + x] = m->sharpness[i + x];
                m->best[1][i + x] = l->value[0][x];
                m->uncertainty[i + x] = m->unsure[i + x];
                m->brightness[i + x] = m->seen[i + x];
                m->lamp[y * m->byte_pitch + strip + x] = m->near[y * m->byte_pitch + strip + x];
            }
        }
}

/* Where the picture is brighter than the stack near a lamp: not its detail but the lamp's blur. */
#define LIT_REACH 7
static void find_spill(struct FM_FocusMerge *m, struct lane *l, int y, int x0, int x1, float *spill)
{
    int x, i, any = 0;
    for (i = upper(y - LIT_REACH, 0); i <= lower(y + LIT_REACH, m->rows - 1); ++i)
        any |= l->lit[i];
    if (!any) {
        for (x = 0; x < x1 - x0; ++x)
            spill[x] = 0.0f;
        return;
    }
    filter_row(m, m->lit, y, x0, x1, &sigma_3, l, l->value[0]);
    filter_row(m, m->seen, y, x0, x1, &sigma_1, l, l->value[1]);
    filter_row(m, m->brightness, y, x0, x1, &sigma_1, l, l->value[2]);
    for (x = 0; x < x1 - x0; ++x)
        spill[x] = l->value[0][x] * clamp01((l->value[1][x] - l->value[2][x]) * (1.0f / SPILL));
}

/* How clearly the picture wins a block, 0 to 1: by its own detail if it has enough, else by wider and wider areas'. */
static float compare(const float now[AREAS], const float best[AREAS], float uncertainty, float now_coarse, float best_coarse,
                     float *plain)
{
    float left = 1.0f, win = 0.0f, hold = 0.0f, sure;
    unsigned int area;
    *plain = 1.0f;
    for (area = 0; area < AREAS && left > 0.0f; ++area) {
        float gate = area_gain[area] * GATE * uncertainty, top = maximum(now[area], best[area]), a, b;
        sure = 1.0f;
        if (top <= gate)
            sure = 0.0f;
        else if (top < 2.0f * gate)
            sure = top / gate - 1.0f;
        if (!area)
            hold = LOG_HOLD * (1.0f - sure); /* little detail of its own: only a clear winner */
        if (area < PLAIN_AREAS)
            *plain *= 1.0f - sure;
        if (sure <= 0.0f)
            continue;
        a = now[area] + 0.25f * gate;
        b = best[area] + 0.25f * gate;
        if (!area && sure >= 1.0f) {
            if (a <= b)
                return 0.0f;
            if (a >= 1.03f * b)
                return 1.0f;
        }
        win += left * sure * logarithm(a / b);
        left *= 1.0f - sure;
    }
    if (left > 0.0f) {
        sure = clamp01(maximum(now_coarse, best_coarse) * (1.0f / COARSE_GATE) - 1.0f);
        if (sure > 0.0f)
            win += left * sure * (LOG_HOLD + logarithm((now_coarse + 0.25f * COARSE_GATE) / (best_coarse + 0.25f * COARSE_GATE)));
    }
    return clamp01((win - hold) * (1.0f / LOG_SURE));
}

static void decide(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    const struct work *w = job;
    struct FM_FocusMerge *m = w->merge;
    struct lane *l = m->lane[lane->index];
    int start = (int)(first * GROUP), end = lower((int)(last * GROUP), m->rows), border = (int)w->border, strip, x, y;
    int from = upper(start - LIT_REACH, 0), to = lower(end + LIT_REACH, m->rows);
    for (y = from; y < to; ++y) {
        const unsigned char *near = m->near + y * m->byte_pitch, *lamp = m->lamp + y * m->byte_pitch;
        unsigned int any = 0;
        for (x = 0; x < m->columns; ++x)
            any |= near[x] | lamp[x];
        l->lit[y] = any != 0;
    }
    for (strip = 0; strip < m->columns; strip += STRIP) {
        int x1 = lower(strip + STRIP, m->columns);
        float *wide_1 = l->value[1], *wide_2 = l->value[2], *wide_3 = l->value[3], *coarse = l->value[0];
        for (y = start; y < end; ++y) {
            int i = y * m->pitch + strip, inside = y >= border && y < m->rows - border;
            float *spill = m->spill + i;
            if (!FM_RowLane_live(lane))
                return;
            find_spill(m, l, y, strip, x1, spill);
            filter_row(m, m->detail, y, strip, x1, &sigma_2, l, wide_1);
            enlarge(&m->detail_4, 2, y, strip, x1, wide_2);
            enlarge(&m->detail_8, 3, y, strip, x1, wide_3);
            enlarge(&m->coarse_4, 2, y, strip, x1, coarse);
            for (x = 0; x < x1 - strip; ++x, ++i) {
                const float now[AREAS] = {m->sharpness[i], wide_1[x], wide_2[x], wide_3[x]};
                const float best[AREAS] = {m->best[0][i], m->best[1][i], m->best[2][i], m->best[3][i]};
                m->win[i] = compare(now, best, m->unsure[i], coarse[x], m->coarse[i], m->plain + i);
                if (inside && spill[x] <= 0.5f && strip + x >= border && strip + x < m->columns - border) {
                    m->best[0][i] = maximum(now[0], best[0]);
                    m->best[1][i] = maximum(now[1], best[1]);
                    m->best[2][i] = maximum(now[2], best[2]);
                    m->best[3][i] = maximum(now[3], best[3]);
                }
            }
        }
    }
}

/* The wins, reduced and blurred wide: plain areas fade from one picture to the next, where a sharp switch would show the
 * pictures' different brightness as a step. */
static void blur_win(struct FM_FocusMerge *m)
{
    struct small *s = &m->win_4;
    int x, y, i, j;
    for (y = 0; y < s->rows; ++y)
        for (x = 0; x < s->columns; ++x) {
            float sum = 0.0f;
            int count = 0;
            for (j = 4 * y; j < lower(4 * y + 4, m->rows); ++j)
                for (i = 4 * x; i < lower(4 * x + 4, m->columns); ++i, ++count)
                    sum += m->win[j * m->pitch + i];
            s->map[y * s->pitch + x] = sum / (float)count;
        }
    filter_small(s, &m->work, &sigma_7, m->lane[0]);
}

/* Weights of 64 of a strip's row and a column more on each side. */
static void enter_weight(const struct work *w, struct lane *l, int y, int x0, int x1)
{
    struct FM_FocusMerge *m = w->merge;
    unsigned int *out = l->weight[(unsigned int)(y + 3) % 3u];
    int from = upper(x0 - 4, 0), to = lower(x1 + 4, m->columns), border = (int)w->border, x;
    float *win = l->value[0];
    const float *spill;
    y = at(y, m->rows);
    spill = m->spill + y * m->pitch;
    filter_row(m, m->win, y, from, to, &sigma_1, l, win);
    enlarge(&m->win_4, 2, y, from, to, l->value[1]);
    filter_row(m, m->plain, y, from, to, &sigma_1, l, l->value[2]);
    for (x = 0; x < to - from; ++x)
        win[x] += (l->value[1][x] - win[x]) * l->value[2][x];
    for (x = from; x < to; ++x)
        out[x - x0 + 4] = y < border || y >= m->rows - border || x < border || x >= m->columns - border ? 0u :
                          (unsigned int)(int)((float)(int)(win[x - from] * 64.0f + 0.5f) * (1.0f - spill[x]) + 0.5f);
    if (from == x0)
        out[3] = out[4];
    if (to == x1)
        out[x1 - x0 + 4] = out[x1 - x0 + 3];
}

/* One row of the mask, between the middles of the blocks: three parts of the near row and one of the far one. */
static void write_mask(const unsigned int *near, const unsigned int *far, int count, unsigned char *mask)
{
    unsigned int before = 3u * near[3] + far[3], here = 3u * near[4] + far[4], next, value;
    int x;
    for (x = 0; x < count; ++x, before = here, here = next) {
        next = 3u * near[x + 5] + far[x + 5];
        value = (before + 3u * here) >> 2;
        mask[2 * x] = (unsigned char)(value > 255u ? 255u : value);
        value = (next + 3u * here) >> 2;
        mask[2 * x + 1] = (unsigned char)(value > 255u ? 255u : value);
    }
}

static void finish(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    const struct work *w = job;
    struct FM_FocusMerge *m = w->merge;
    struct lane *l = m->lane[lane->index];
    int start = (int)(first * GROUP), end = lower((int)(last * GROUP), m->rows), strip, x, y;
    for (strip = 0; strip < m->columns; strip += STRIP) {
        int x1 = lower(strip + STRIP, m->columns), count = x1 - strip;
        enter_weight(w, l, start - 1, strip, x1);
        enter_weight(w, l, start, strip, x1);
        for (y = start; y < end; ++y) {
            const unsigned int *weight = l->weight[(unsigned int)(y + 3) % 3u];
            unsigned char *mask = w->mask + 2u * (unsigned int)y * w->mask_pitch + 2 * strip;
            unsigned char *lamp = m->lamp + y * m->byte_pitch + strip;
            const unsigned char *near = m->near + y * m->byte_pitch + strip;
            int i = y * m->pitch + strip, inside = y >= (int)w->border && y < m->rows - (int)w->border;
            if (!FM_RowLane_live(lane))
                return;
            enter_weight(w, l, y + 1, strip, x1);
            write_mask(weight, l->weight[(unsigned int)(y + 2) % 3u], count, mask);
            write_mask(weight, l->weight[(unsigned int)(y + 4) % 3u], count, mask + w->mask_pitch);
            if (!inside)
                continue;
            enlarge(&m->coarse_4, 2, y, strip, x1, l->value[0]);
            for (x = 0; x < count; ++x, ++i) {
                unsigned int own = weight[x + 4];
                if (strip + x >= (int)w->border && strip + x < m->columns - (int)w->border)
                    m->uncertainty[i] = m->unsure[i];
                if (own) {
                    float share = (float)(int)own * (1.0f / 64.0f);
                    m->brightness[i] += (m->seen[i] - m->brightness[i]) * share;
                    m->coarse[i] += (l->value[0][x] - m->coarse[i]) * share;
                    if (own > 32u)
                        lamp[x] = near[x];
                }
            }
        }
    }
}

FM_ROW_WORK(look);

static unsigned int groups(const struct work *w)
{
    return ((unsigned int)w->merge->rows + GROUP - 1u) / GROUP;
}

/* `look` is shared out; the steps with floating point run here alone. */
static int share_out(const struct FM_RowCrew *crew, const struct work *w)
{
    return crew->run(crew, look, w, sizeof *w, groups(w));
}

static void alone(FM_RowWork step, const struct work *w)
{
    const struct FM_RowLane lane = {0, 0};
    step(w, 0, groups(w), &lane);
}

struct FM_FocusMerge *FM_FocusMerge_first(void *workspace, unsigned int width, unsigned int height,
                                          const struct FM_FocusMergePicture *picture, const struct FM_RowCrew *crew)
{
    struct parts p = {workspace};
    struct FM_FocusMerge *m = lay_out(&p, width, height, workspace);
    struct work w = {m, picture->pixels, 0, picture->pitch, 0, 0, 0};
    unsigned int scale;
    int i;
    for (i = 0; i < m->rows * m->pitch; ++i)
        m->uncertainty[i] = 0.0f;
    if (!share_out(crew, &w))
        return 0;
    for (scale = 0; scale < SCALES; ++scale)
        learn_noise(m, scale);
    w.skip_clipped = 1u;
    if (!share_out(crew, &w))
        return 0;
    alone(measure, &w);
    blur_small(m);
    alone(remember, &w);
    return m;
}

int FM_FocusMerge_look(struct FM_FocusMerge *m, const struct FM_FocusMergePicture *picture, const struct FM_RowCrew *crew)
{
    const struct work w = {m, picture->pixels, 0, picture->pitch, 0, 0, 1u};
    return share_out(crew, &w);
}

void FM_FocusMerge_add(struct FM_FocusMerge *m, unsigned int inset, unsigned char *mask, unsigned int mask_pitch)
{
    const struct work w = {m, 0, mask, 0, mask_pitch, (inset + BLOCK / 2u) / BLOCK, 1u};
    unsigned int columns = 2u * (unsigned int)m->columns, rows = 2u * (unsigned int)m->rows, x, y;
    alone(measure, &w);
    blur_small(m);
    alone(decide, &w);
    blur_win(m);
    alone(finish, &w);
    for (y = 0; y < rows; ++y)
        mask[y * mask_pitch + columns] = mask[y * mask_pitch + columns - 1u];
    for (; y < rows + 2u; ++y)
        for (x = 0; x <= columns; ++x)
            mask[y * mask_pitch + x] = mask[(rows - 1u) * mask_pitch + x];
}
