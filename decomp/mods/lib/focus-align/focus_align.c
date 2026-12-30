/* Least squares on brightness (Lucas-Kanade) at half size, robust against parts at other depths. Thin strips of rows
 * close together are enough; strips further apart see other things and are off by more than a pixel over a series. Within a
 * strip one row and every fourth column are. A search over whole pixels first finds a shift larger than the least squares
 * reach.
 * Places near a clipped highlight are left out: its blur grows or shrinks with focus and looks like a change of scale. */
#include "fm_focus_align.h"
#include "fm_pixel_lanes.h"

#define STRIP_EVERY 16   /* rows at half size */
#define STRIP_ROWS 1     /* compared, of each */
#define STRIP_MARGIN 14 /* kept above and below, for the second picture's shift and turn */
#define KEPT (STRIP_ROWS + 2 * STRIP_MARGIN)
#define STAGGER 16       /* row places a strip takes, so a pattern of fine lines is not seen at one phase in every strip */
#define STRIP_START ((STRIP_EVERY - STRIP_ROWS - STAGGER) / 2)
#define BLUR 4
#define TAPS (2 * BLUR + 1)
#define CLIPPED (245 * 16) /* sum of a 4 x 4 block */
#define TILE 128           /* words of two pixels at half size: the rows being blurred stay in a 16 KiB cache */
#define CLIP_REACH 7       /* blocks */
#define REACH (2 * CLIP_REACH + 2 > STRIP_MARGIN + BLUR ? 2 * CLIP_REACH + 2 : STRIP_MARGIN + BLUR) /* rows blurred around a strip */
#define EDGE 8
#define COLUMN_STEP 4

#define PASSES 40
#define FEW 8u             /* a first estimate takes every eighth strip, others each time */
#define FEW_PASSES 12u
#define FEW_DONE 0.05f     /* pixels at half size */
#define DONE 0.01f
#define MOST_SCALE 0.005f /* between neighbors */
#define MOST_BRIGHTER 0.5f /* difference between the pictures, of their mean brightness */
#define MOVES (STRIP_MARGIN - 1.1f) /* rows the margin allows */
#define SEARCH_ACROSS 16   /* whole pixels at half size */
#define SEARCH_DOWN (STRIP_MARGIN - 2)
#define SEARCH_STEP 8      /* columns */
#define BINS 256           /* of 1/4 level */
#define MINIMUM_SAMPLES 1000u
#define SMALL_PIVOT 1e-7

/* Scale and turn at the picture's half width, gain, offset, shift x, shift y. */
#define UNKNOWNS 6

struct lane { unsigned int sums[TILE + 4], before[TILE], across[TAPS][TILE]; };
struct counts { unsigned int bins[BINS], count; }; /* of one pass */

/* Blurred half-size rows as levels times 256, then one flag per block column of a strip, then working memory. */
struct samples {
    unsigned int columns, rows, strips, unused[5];
    unsigned short blurred[];
};

static int at(int value, int count) { return value < 0 ? 0 : value < count ? value : count - 1; }
static int lower(int a, int b) { return a < b ? a : b; }
static int upper(int a, int b) { return a > b ? a : b; }
static float size_of(float value) { return value < 0.0f ? -value : value; }
static int nearest(float value) { return (int)(value < 0.0f ? value - 0.5f : value + 0.5f); }

static unsigned char *flags_of(const struct samples *s)
{
    return (unsigned char *)s->blurred + s->strips * KEPT * s->columns * 2u;
}

/* Each lane's strips start a cache line. */
static unsigned int flag_pitch(const struct samples *s) { return (s->columns / 2u + 31u) & ~31u; }
static struct lane *lane_of(const struct samples *s, unsigned int lane)
{
    return (struct lane *)(flags_of(s) + s->strips * flag_pitch(s) + lane * ((sizeof(struct lane) + 31u) & ~31u));
}

static struct samples shape(unsigned int width, unsigned int height)
{
    struct samples s = {width / 2u, height / 2u, height / 2u / STRIP_EVERY, {0}};
    return s;
}

static struct counts *counts_of(const struct samples *s) { return (struct counts *)lane_of(s, FM_ROW_LANES); }

unsigned int FM_FocusAlign_bytes(unsigned int width, unsigned int height)
{
    struct samples s = shape(width, height);
    if (width % 32u || height % 16u || width < 256u || height < 256u || width > 8192u || height > 8192u)
        return 0;
    return (unsigned int)((unsigned char *)(counts_of(&s) + 1) - (unsigned char *)&s);
}

struct sampling { struct samples *samples; const unsigned char *pixels; unsigned int pitch; };

/* Four-pixel sums of a half-size row, two to a word, for a tile and 2 words on each side. A source word is one of its
 * pixels. Columns outside the picture repeat its edge. */
static void sum_row(const struct sampling *j, int y, int tile, int words, unsigned int *out)
{
    const unsigned int *a = (const unsigned int *)(j->pixels + (unsigned int)at(y, (int)j->samples->rows) * 2u * j->pitch), *b;
    int all = (int)j->samples->columns / 2, from = upper(tile - 2, 0), to = lower(tile + words + 2, all), x;
    unsigned int *next = out + from - (tile - 2), *end = out + to - (tile - 2);
    b = (const unsigned int *)((const unsigned char *)a + j->pitch) + 2 * from;
    a += 2 * from;
    for (; next < end; a += 2, b += 2)
        *next++ = add_bytes(pack(b[0], b[1]), add_bytes(pack(a[0], a[1]), 0u));
    for (x = from - (tile - 2) - 1; x >= 0; --x)
        out[x] = (out[x + 1] & 0xffffu) * 0x10001u;
    for (x = to - (tile - 2); x < words + 4; ++x)
        out[x] = (out[x - 1] >> 16) * 0x10001u;
}

/* Smoothed across with 1 2 7 14 16 14 7 2 1 (of 64, sigma 1.5); the sums keep their 10 bits. */
static void blur_across(const unsigned int *in, int words, unsigned int *out)
{
    unsigned int a = in[0], b = in[1], c = in[2], d = in[3], ab = a >> 16 | b << 16, bc = b >> 16 | c << 16, cd = c >> 16 | d << 16;
    const unsigned int *end = out + words;
    for (in += 4; out < end; ++in) {
        unsigned int e = *in, de = d >> 16 | e << 16;
        *out++ = ((16u * c + 14u * (bc + cd) + 7u * (b + d) + 2u * (ab + de) + a + e + 0x200020u) >> 6) & 0x3ff03ffu;
        a = b, b = c, c = d, d = e;
        ab = bc, bc = cd, cd = de;
    }
}

/* The same down; the result is levels times 256. `across` holds row i at i % TAPS. */
static void blur_down(unsigned int (*across)[TILE], int y, int words, unsigned int *out)
{
#define ROW(i) across[(unsigned int)(y + (i) + TAPS) % TAPS]
    const unsigned int *a = ROW(-4), *b = ROW(-3), *c = ROW(-2), *d = ROW(-1), *e = ROW(0), *f = ROW(1), *g = ROW(2), *h = ROW(3);
    const unsigned int *i = ROW(4), *end = out + words;
#undef ROW
    while (out < end)
        *out++ = 16u * *e++ + 14u * (*d++ + *f++) + 7u * (*c++ + *g++) + 2u * (*b++ + *h++) + *a++ + *i++;
}

/* Rising with the strip, each at another place among STAGGER. */
static int strip_top(int strip) { return strip * STRIP_EVERY + STRIP_START + strip * 5 % STAGGER; }

/* Flag the clipped blocks of a block row, whose second half-size row is being entered, for the strips it is near to. */
static void flag_blocks(const struct samples *s, const unsigned int *above, const unsigned int *below, int block_row, int tile,
                        int words, int first, int last)
{
    int strip, x;
    for (strip = upper((2 * (block_row - CLIP_REACH) - STRIP_START - STRIP_ROWS) / STRIP_EVERY - 1, first); strip < last; ++strip) {
        unsigned char *flags = flags_of(s) + (unsigned int)strip * flag_pitch(s) + tile;
        if (block_row < strip_top(strip) / 2 - CLIP_REACH)
            return;
        if (block_row <= (strip_top(strip) + STRIP_ROWS - 1) / 2 + CLIP_REACH)
            for (x = 0; x < words; ++x) {
                unsigned int sum = above[x] + below[x];
                if ((sum & 0xffffu) + (sum >> 16) > CLIPPED)
                    flags[x] = 1;
            }
    }
}

/* Also flag the columns near a flagged one. */
static void spread_flags(unsigned char *flags, int blocks)
{
    int x, k, until = -1;
    for (x = 0; x < blocks; ++x)
        if (flags[x] == 1) {
            for (k = at(x - CLIP_REACH, blocks); k < x; ++k)
                flags[k] |= 2;
            until = x + CLIP_REACH;
        } else if (x <= until)
            flags[x] = 2;
}

static void sample_strips(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    const struct sampling *j = job;
    const struct samples *s = j->samples;
    struct lane *l = lane_of(s, lane->index);
    int columns = (int)s->columns, start = strip_top((int)first) - REACH, tile, y, strip, x;
    int end = strip_top((int)last - 1) + STRIP_ROWS + REACH;
    const unsigned int *blurred;
    unsigned char *flags = flags_of(s);
    for (x = (int)(first * flag_pitch(s)); x < (int)(last * flag_pitch(s)); ++x)
        flags[x] = 0;
    for (tile = 0; tile < columns / 2; tile += TILE) {
        int words = lower(TILE, columns / 2 - tile);
        for (y = start; y < end; ++y) {
            int row = y - BLUR, kept;
            sum_row(j, y, tile, words, l->sums);
            blur_across(l->sums, words, l->across[(unsigned int)(y + 2 * TAPS) % TAPS]);
            if (y & 1) {
                if (y > start && y >= 0 && y < (int)s->rows)
                    flag_blocks(s, l->before, l->sums + 2, y >> 1, tile, words, (int)first, (int)last);
            } else
                for (x = 0; x < words; ++x)
                    l->before[x] = l->sums[x + 2];
            /* the strips whose kept rows hold this one: blurred for the first, copied for the others */
            for (blurred = 0, strip = upper(row - STRIP_START + STRIP_MARGIN, 0) / STRIP_EVERY; y - start >= TAPS - 1 && strip >= (int)first; --strip) {
                unsigned int *out;
                kept = row - strip_top(strip) + STRIP_MARGIN;
                if (kept >= KEPT)
                    break;
                if (strip >= (int)last || kept < 0)
                    continue;
                out = (unsigned int *)(s->blurred + ((unsigned int)strip * KEPT + (unsigned int)kept) * s->columns) + tile;
                if (blurred)
                    for (x = 0; x < words; ++x)
                        out[x] = blurred[x];
                else
                    blur_down(l->across, row, words, out);
                blurred = out;
            }
            if ((y & 7) == 7 && !FM_RowLane_live(lane))
                return;
        }
    }
    for (strip = (int)first; strip < (int)last; ++strip)
        spread_flags(flags + (unsigned int)strip * flag_pitch(s), columns / 2);
}

FM_ROW_WORK(sample_strips);

int FM_FocusAlign_sample(void *samples, unsigned int width, unsigned int height, const unsigned char *pixels,
                         unsigned int pitch, const struct FM_RowCrew *crew)
{
    struct sampling j = {samples, pixels, pitch};
    *j.samples = shape(width, height);
    return crew->run(crew, sample_strips, &j, sizeof j, j.samples->strips);
}

/* The refine runs on both processors, and core 1 has no floating point (kit 141): its sums are in fixed point. Tap
 * weights are of 1 << 15, brightness of a sample is levels << 16, the unknowns' factors and the difference levels << 8
 * (the brightness one levels << 8 / 256), and the weight of a place 1 << 12. Each lane adds its rows into its own
 * sums, which are exact, so the result does not depend on how the rows are shared out. */
#define ONE 32768
#define WEIGHT_SHIFT 12
#define RECIPROCALS 256
_Static_assert(STRIP_ROWS == 1, "a row of a pass is a strip");

struct sums {
    long long normal[UNKNOWNS][UNKNOWNS + 1]; /* upper triangle and the difference column */
    struct counts counts;
};

/* What a pass needs, in fixed point. With c = columns - 1, a place x at half size is 2x - c across and a strip row
 * 2y - (rows - 1) down, both in halves; the move is then a + scale * across - turn * down etc. */
struct refine_job {
    const struct samples *first, *second;
    const unsigned int *reciprocal; /* RECIPROCALS + 1 values of 1 << 30 / (1 + i / 256) */
    int scale, turn;                /* move[0] and move[3] / (2c), of 1 << 32 */
    int beside, down;               /* move[1] and move[2] / 2, of 1 << 16 */
    unsigned int inverse;           /* 1 << 32 / c */
    unsigned int sure;              /* 1 << 16 / spread */
    unsigned int start, every;      /* strips */
};

static struct sums *sums_of(const struct samples *s, unsigned int lane) { return (struct sums *)lane_of(s, lane); }
static unsigned int *reciprocal_of(const struct samples *s) { return (unsigned int *)counts_of(s); }

/* Weights of the four pixels around a place t past the second, and of its slope: interpolation between the two middle
 * ones, then smoothing by c 1-2c c, which brings every place to the softness of one half way between pixels. */
static void taps(int t, int w[4], int slope[4])
{
    int c = (8192 - (t * (ONE - t) >> 15)) >> 1, middle = ONE - 2 * c, turn = t - ONE / 2; /* turn: c's slope */
    w[0] = c * (ONE - t) >> 15;
    w[1] = (int)(((unsigned int)middle * (unsigned int)(ONE - t) + (unsigned int)(c * t)) >> 15);
    w[2] = (int)(((unsigned int)middle * (unsigned int)t + (unsigned int)(c * (ONE - t))) >> 15);
    w[3] = c * t >> 15;
    slope[0] = -c + (turn * (ONE - t) >> 15);
    slope[1] = 3 * c - ONE + (turn * (3 * t - 2 * ONE) >> 15);
    slope[2] = ONE - 3 * c + (turn * (ONE - 3 * t) >> 15);
    slope[3] = c + (turn * t >> 15);
}

/* Brightness at a place among a strip's kept rows and its slopes across and down, all of levels << 16; 0 too close to
 * their edges. Places are of 1 << 16. */
static int sample(const unsigned short *rows, int columns, int place, int at_row, int sampled[3])
{
    int column = place >> 16, top = at_row >> 16, wx[4], sx[4], wy[4], sy[4], i, across = 0, down = 0;
    unsigned int value = 0;
    if (column < 1 || column > columns - 3 || top < 1 || top > KEPT - 3)
        return 0;
    taps((place & 0xffff) >> 1, wx, sx);
    taps((at_row & 0xffff) >> 1, wy, sy);
    for (i = 0; i < 3; ++i) /* slope taps of 1 << 13 keep every sum in 32 bits; they still add up to 0 */
        sx[i] >>= 2, sy[i] >>= 2;
    sx[3] = -sx[0] - sx[1] - sx[2];
    sy[3] = -sy[0] - sy[1] - sy[2];
    for (i = 0; i < 4; ++i) {
        const unsigned short *q = rows + (top - 1 + i) * columns + column - 1;
        unsigned int level = ((unsigned int)wx[0] * q[0] + (unsigned int)wx[1] * q[1] + (unsigned int)wx[2] * q[2] +
                              (unsigned int)wx[3] * q[3] + (1u << 14)) >> 15; /* levels << 8 */
        int slope = (sx[0] * q[0] + sx[1] * q[1] + sx[2] * q[2] + sx[3] * q[3]) >> 15; /* levels << 6 */
        value += (unsigned int)wy[i] * level;
        across += wy[i] * slope;
        down += sy[i] * (int)level;
    }
    sampled[0] = (int)(value >> 7);
    sampled[1] = across >> 5;
    sampled[2] = down >> 5;
    return 1;
}

/* 1 / (1 + (difference / spread)^2) of 1 << 12, the difference of levels << 8. */
static int weight_of(const struct refine_job *j, int difference)
{
    long long u = (long long)difference * (int)j->sure >> 16; /* of 1 << 8 */
    unsigned int y, m, n, r, *table = (unsigned int *)j->reciprocal, i, part;
    if (u < 0)
        u = -u;
    if (u >= 1 << 14) /* under 1 / 4096 */
        return 0;
    y = (1u << 16) + (unsigned int)(u * u); /* 1 + u^2 of 1 << 16 */
    n = (unsigned int)__builtin_clz(y);
    m = y << n;
    i = m >> 23 & (RECIPROCALS - 1u);
    part = m >> 15 & 255u;
    r = table[i] - (unsigned int)(((unsigned long long)(table[i] - table[i + 1u]) * part) >> 8);
    return (int)(r >> (33u - n));
}

/* Rows of a pass's normal equations, one strip a row; the last column is the difference. Each picture is sampled half
 * way to the other and equally soft at every place: softening that changed with the place would draw a sharp picture
 * toward places that soften it, where it looks more like a soft one. */
static void refine_rows(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    const struct refine_job *j = job;
    const struct samples *a = j->first, *b = j->second;
    struct sums *sums = sums_of(b, lane->index);
    int columns = (int)a->columns, x, i, k;
    unsigned int r;
    for (r = first; r < last; ++r) {
        unsigned int strip = j->start + r * j->every;
        int down2 = 2 * strip_top((int)strip) - ((int)a->rows - 1), row = STRIP_MARGIN << 16;
        int up = (int)((long long)down2 * (long long)j->inverse >> 16); /* of 1 << 16 */
        const unsigned short *own = a->blurred + strip * KEPT * a->columns, *rows = b->blurred + strip * KEPT * b->columns;
        const unsigned char *own_flags = flags_of(a) + strip * flag_pitch(a), *flags = flags_of(b) + strip * flag_pitch(b);
        for (x = EDGE + (int)(strip * 3u % COLUMN_STEP); x < columns - EDGE; x += COLUMN_STEP) {
            int across2 = 2 * x - (columns - 1), first_[3], second[3], difference, gx, gy, w, v[UNKNOWNS];
            int across = (int)((long long)across2 * (long long)j->inverse >> 16);
            int dx = (int)(((long long)j->scale * across2 - (long long)j->turn * down2) >> 16) + j->beside;
            int dy = (int)(((long long)j->scale * down2 + (long long)j->turn * across2) >> 16) + j->down;
            unsigned int bin;
            if (own_flags[x / 2] | flags[x / 2] || !sample(own, columns, (x << 16) - dx, row - dy, first_) ||
                !sample(rows, columns, (x << 16) + dx, row + dy, second))
                continue;
            difference = (first_[0] - second[0]) >> 8;
            gx = (first_[1] + second[1]) >> 9;
            gy = (first_[2] + second[2]) >> 9;
            bin = (unsigned int)(difference < 0 ? -difference : difference) >> 6;
            ++sums->counts.bins[bin < BINS ? bin : BINS - 1u];
            ++sums->counts.count;
            w = weight_of(j, difference);
            v[0] = (int)(((long long)gx * across + (long long)gy * up) >> 16);
            v[1] = (first_[0] + second[0]) >> 9;
            v[2] = 1 << 8;
            v[3] = gx;
            v[4] = gy;
            v[5] = (int)(((long long)gy * across - (long long)gx * up) >> 16);
            for (i = 0; i < UNKNOWNS; ++i) {
                int wv = v[i] * w;
                for (k = i; k < UNKNOWNS; ++k)
                    sums->normal[i][k] += (long long)wv * v[k];
                sums->normal[i][UNKNOWNS] += (long long)wv * difference;
            }
        }
        if (!FM_RowLane_live(lane))
            return;
    }
}
FM_ROW_WORK(refine_rows);

static int solve(double m[UNKNOWNS][UNKNOWNS + 1], int unknowns, float step[UNKNOWNS])
{
    int i, j, k;
    double original[UNKNOWNS];
    for (i = 0; i < unknowns; ++i) {
        original[i] = m[i][i];
        for (j = 0; j < i; ++j)
            m[i][j] = m[j][i];
    }
    for (i = 0; i < unknowns; ++i) {
        if (!(m[i][i] > original[i] * SMALL_PIVOT))
            return 0;
        for (j = i + 1; j < unknowns; ++j) {
            double factor = m[j][i] / m[i][i];
            for (k = i; k <= unknowns; ++k)
                m[j][k] -= factor * m[i][k];
        }
    }
    for (i = unknowns - 1; i >= 0; --i) {
        for (j = i + 1; j < unknowns; ++j)
            m[i][unknowns] -= m[i][j] * m[j][unknowns];
        m[i][unknowns] /= m[i][i];
        step[i] = (float)m[i][unknowns];
    }
    return 1;
}

static float median(const struct counts *sums)
{
    unsigned int i, below = 0;
    for (i = 0; i < BINS - 1u && below + sums->bins[i] <= sums->count / 2u; ++i)
        below += sums->bins[i];
    return sums->bins[i] ? ((float)i + (float)(sums->count / 2u - below) / (float)sums->bins[i]) * 0.25f : 0.0f;
}

/* Rows at half size the second picture's samples are taken from, at most, about its strips. */
static float moved_rows(const struct samples *a, const float move[4])
{
    return size_of(move[0]) * (float)(a->rows - 1u) / (float)(a->columns - 1u) + size_of(move[2]) + size_of(move[3]);
}

static int fixed(float value, float unit) { return nearest(value * unit); }

/* move: scale times the half width, the shift in half-size pixels, the turn times the half width. Takes one strip in
 * `every`. 1 when it settled, 0 when it does not fit, -1 when the crew did not finish. */
static int refine(const struct samples *a, struct samples *b, unsigned int every, float done, float move[4],
                  const struct FM_RowCrew *crew)
{
    /* Each unknown's factor and the difference were of levels << 8 (the brightness one levels << 8 / 256), the weight of
     * 1 << 12. */
    static const float unit[UNKNOWNS + 1] = {256.0f, 65536.0f, 256.0f, 256.0f, 256.0f, 256.0f, 256.0f};
    struct sums *sums = sums_of(b, 0), *other = sums_of(b, 1);
    float step[UNKNOWNS], spread = 6.0f, wide = (float)(a->columns - 1u) * 2.0f;
    unsigned int pass, i, j;
    for (pass = 0; pass < PASSES; ++pass) {
        double normal[UNKNOWNS][UNKNOWNS + 1];
        struct refine_job job = {a, b, reciprocal_of(b), fixed(move[0] / wide, 4294967296.0f),
                                 fixed(move[3] / wide, 4294967296.0f), fixed(move[1] * 0.5f, 65536.0f),
                                 fixed(move[2] * 0.5f, 65536.0f), (unsigned int)(4294967296.0f / (float)(a->columns - 1u)),
                                 spread < 1.0f / 512.0f ? 1u << 25 : (unsigned int)(65536.0f / spread + 0.5f), pass * 3u % every, every};
        if (!(moved_rows(a, move) < MOVES))
            return 0;
        for (i = 0; i < FM_ROW_LANES; ++i) {
            unsigned int *word = (unsigned int *)sums_of(b, i);
            for (j = 0; j < sizeof(struct sums) / 4u; ++j)
                word[j] = 0;
        }
        if (!crew->run(crew, refine_rows, &job, sizeof job, (a->strips - job.start + every - 1u) / every))
            return -1;
        for (i = 0; i < BINS; ++i)
            sums->counts.bins[i] += other->counts.bins[i];
        sums->counts.count += other->counts.count;
        for (i = 0; i < UNKNOWNS; ++i)
            for (j = i; j <= UNKNOWNS; ++j) {
                long long total = sums->normal[i][j] + other->normal[i][j]; /* no libgcc long long to double here */
                normal[i][j] = ((double)(int)(total >> 32) * 4294967296.0 + (double)(unsigned int)total) /
                               ((double)unit[i] * (double)unit[j < UNKNOWNS ? j : UNKNOWNS] * (double)(1 << WEIGHT_SHIFT));
            }
        if (sums->counts.count < MINIMUM_SAMPLES / every || !solve(normal, UNKNOWNS, step) ||
            !(size_of(step[1]) < MOST_BRIGHTER * 256.0f))
            return 0;
        spread = 3.0f * median(&sums->counts) + 1e-3f;
        move[0] += step[0];
        move[1] += step[3];
        move[2] += step[4];
        move[3] += step[5];
        if ((pass > 1u || (pass && every == 1u)) && size_of(step[0]) < done && size_of(step[3]) < done &&
            size_of(step[4]) < done && size_of(step[5]) < done)
            return moved_rows(a, move) < MOVES;
        if (every > 1u && pass > FEW_PASSES)
            return 1;
    }
    return 0;
}

/* Whole half-size pixels the second picture moved by, from every eighth strip, keeping the scale and turn. One row of
 * offsets at a time, so each place is found once a row rather than once an offset. */
static void search(const struct samples *a, const struct samples *b, float move[4])
{
    int columns = (int)a->columns, best = -1, dx, dy, x;
    float half = (float)(columns - 1) * 0.5f;
    unsigned int strip, best_sum = 0, best_count = 1;
    for (dy = -SEARCH_DOWN; dy <= SEARCH_DOWN; ++dy) {
        unsigned int sums[2 * SEARCH_ACROSS + 1], counts[2 * SEARCH_ACROSS + 1];
        for (dx = 0; dx <= 2 * SEARCH_ACROSS; ++dx)
            sums[dx] = counts[dx] = 0;
        for (strip = FEW / 2u; strip < a->strips; strip += FEW) {
            const unsigned short *own = a->blurred + (strip * KEPT + STRIP_MARGIN) * a->columns;
            const unsigned short *rows = b->blurred + strip * KEPT * b->columns;
            const unsigned char *own_flags = flags_of(a) + strip * flag_pitch(a), *flags = flags_of(b) + strip * flag_pitch(b);
            float up = ((float)strip_top((int)strip) - (float)(a->rows - 1u) * 0.5f) / half;
            for (x = EDGE + SEARCH_ACROSS; x < columns - EDGE - SEARCH_ACROSS; x += SEARCH_STEP) {
                float across = ((float)x - half) / half;
                int start = x + nearest(move[0] * across - move[3] * up) - SEARCH_ACROSS;
                int row = STRIP_MARGIN + dy + nearest(move[0] * up + move[3] * across);
                const unsigned short *line;
                if (own_flags[x / 2] | flags[x / 2] || row < 0 || row >= KEPT)
                    continue;
                line = rows + row * columns;
                for (dx = 0; dx <= 2 * SEARCH_ACROSS; ++dx) {
                    int column = start + dx, other;
                    if (column < 0 || column >= columns)
                        continue;
                    other = (int)line[column] - (int)own[x];
                    sums[dx] += (unsigned int)(other < 0 ? -other : other);
                    ++counts[dx];
                }
            }
        }
        for (dx = 0; dx <= 2 * SEARCH_ACROSS; ++dx)
            if (counts[dx] >= MINIMUM_SAMPLES / FEW &&
                (best < 0 || (unsigned long long)sums[dx] * best_count < (unsigned long long)best_sum * counts[dx])) {
                best = (dy + SEARCH_DOWN) * (2 * SEARCH_ACROSS + 1) + dx;
                best_sum = sums[dx], best_count = counts[dx];
            }
    }
    if (best >= 0) {
        move[1] = (float)(best % (2 * SEARCH_ACROSS + 1) - SEARCH_ACROSS);
        move[2] = (float)(best / (2 * SEARCH_ACROSS + 1) - SEARCH_DOWN);
    }
}

void *FM_FocusAlign_work(void *samples, unsigned int *bytes)
{
    const struct samples *s = samples;
    unsigned char *start = (unsigned char *)lane_of(s, 0);
    *bytes = ((unsigned int)((unsigned char *)(counts_of(s) + 1) - start) + 31u) & ~31u;
    return start;
}

int FM_FocusAlign_fit(const void *first, void *second, const struct FM_FocusAlign *expected, struct FM_FocusAlign *fit,
                      const struct FM_RowCrew *crew)
{
    const struct samples *a = first;
    struct samples *b = second;
    float half = (float)(a->columns - 1u) * 0.5f, move[4] = {expected->scale * half, 0.0f, 0.0f, expected->turn * half};
    int fits = a->columns == b->columns && a->rows == b->rows, settled = 0;
    unsigned int *reciprocal = reciprocal_of(b), i;
    for (i = 0; i <= RECIPROCALS; ++i)
        reciprocal[i] = (unsigned int)(1073741824.0f / (1.0f + (float)i / (float)RECIPROCALS) + 0.5f);
    if (fits && (settled = refine(a, b, FEW, FEW_DONE, move, crew)) > 0)
        settled = refine(a, b, 1u, DONE, move, crew);
    if (fits && !settled) {
        move[0] = expected->scale * half, move[1] = move[2] = 0.0f, move[3] = expected->turn * half;
        search(a, b, move);
        if ((settled = refine(a, b, FEW, FEW_DONE, move, crew)) > 0)
            settled = refine(a, b, 1u, DONE, move, crew);
    }
    if (settled < 0)
        return -1;
    fit->scale = move[0] / half;
    fits = fits && settled && size_of(fit->scale) < MOST_SCALE;
    fit->turn = move[3] / half;
    fit->shift_x = move[1] * 2.0f;
    fit->shift_y = move[2] * 2.0f;
    return fits;
}
