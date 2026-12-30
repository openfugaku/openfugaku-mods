/* SMOOTH SKIN EFFECT's gated band split at quarter resolution (x70_smooth_skin.h). */
#include "x70_smooth_skin.h"

/* round(128 (1 - s e / (e + V))) at the middle V of each gate index, per band
 * (coarse, middle, fine): smooth_skin_model.gates(), from the fitted s and e
 * in lib/smooth-skin/tests/smooth_skin_model.py. */
const unsigned char x70_smooth_skin_gains[2][X70_SMOOTH_SKIN_BANDS][X70_SMOOTH_SKIN_GATES] = {
    {
        {84, 86, 88, 90, 91, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 102, 104, 106, 108, 110, 112, 114, 115, 116,
         118, 119, 120, 121, 122, 123, 124, 124, 125, 125, 126, 126, 126, 127, 127, 127, 127, 127, 127, 128, 128, 128,
         128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128},
        {61, 65, 69, 72, 75, 78, 80, 82, 84, 86, 88, 90, 91, 92, 94, 95, 98, 101, 104, 106, 109, 111, 113, 115, 117,
         118, 120, 121, 122, 123, 124, 124, 125, 125, 126, 126, 126, 127, 127, 127, 127, 127, 127, 127, 128, 128, 128,
         128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128},
        {107, 109, 111, 113, 114, 115, 116, 117, 117, 118, 119, 119, 120, 120, 120, 121, 121, 122, 123, 124, 124, 125,
         125, 126, 126, 126, 126, 127, 127, 127, 127, 127, 127, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128,
         128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128},
    },
    {
        {5, 19, 30, 39, 47, 53, 59, 63, 68, 71, 74, 77, 80, 82, 84, 86, 91, 96, 100, 103, 106, 110, 112, 114, 116, 118,
         120, 121, 122, 123, 124, 124, 125, 125, 126, 126, 126, 127, 127, 127, 127, 127, 127, 128, 128, 128, 128, 128,
         128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128},
        {15, 17, 19, 21, 23, 25, 27, 29, 30, 32, 34, 35, 37, 38, 40, 41, 45, 49, 54, 57, 62, 68, 73, 77, 82, 87, 91,
         95, 99, 103, 106, 109, 111, 114, 116, 117, 119, 121, 122, 122, 123, 124, 125, 125, 126, 126, 126, 127, 127,
         127, 127, 127, 127, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128},
        {97, 99, 100, 101, 102, 103, 104, 105, 106, 107, 107, 108, 109, 109, 110, 110, 112, 113, 115, 116, 117, 118,
         119, 120, 121, 122, 123, 124, 124, 125, 125, 126, 126, 126, 127, 127, 127, 127, 127, 127, 127, 128, 128, 128,
         128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128},
    },
};


#define R9 7282u
#define R25 2621u
#define GATE_R9 455u
#define CHUNK X70_SMOOTH_SKIN_CHUNK

#if defined(__arm__)
/* smooth_skin_row.S: the loops below, the same bytes. */
void x70_smooth_skin_quarter(unsigned short *q, unsigned short *spread, const unsigned char *r0, const unsigned char *r1,
                             const unsigned char *r2, const unsigned char *r3, unsigned int cells);
void x70_smooth_skin_columns(unsigned short *v3, unsigned short *v5, const unsigned short *q0, const unsigned short *q1,
                             const unsigned short *q2, const unsigned short *q3, const unsigned short *q4,
                             unsigned int count);
void x70_smooth_skin_bandq(unsigned int *b48, unsigned int *square, const unsigned short *q, const unsigned short *spread,
                           const unsigned short *v3, const unsigned short *v5, unsigned int w3, unsigned int w5,
                           unsigned int count);
void x70_smooth_skin_column3(unsigned int *w, const unsigned int *a, const unsigned int *b, const unsigned int *c,
                             unsigned int count);
void x70_smooth_skin_gateq(int *d, unsigned char *fine, const unsigned int *b48, const unsigned short *q,
                           const unsigned int *w, unsigned int sum, const unsigned char (*cut)[4], unsigned int count);
void x70_smooth_skin_blend(int *vd, int *vq, const int *da, const int *db, const unsigned short *qa,
                           const unsigned short *qb, unsigned int weights, unsigned int count);
void x70_smooth_skin_out(unsigned char *row, const int *vd, const int *vq, const unsigned char *fine,
                         unsigned int cells);
#else
static unsigned int gate(unsigned int v)
{
    unsigned int n;
    if (v < 16)
        return v;
    n = 31u - (unsigned int)__builtin_clz(v);
    return 16u + (n - 4u) * 4u + ((v >> (n - 2u)) & 3u);
}

/* Column sums of Q: 3 rows (q1..q3) and 5 (q0..q4). No sum reaches 2^16. */
static void x70_smooth_skin_columns(unsigned short *v3, unsigned short *v5, const unsigned short *q0,
                                    const unsigned short *q1, const unsigned short *q2, const unsigned short *q3,
                                    const unsigned short *q4, unsigned int count)
{
    unsigned int j;
    for (j = 0; j < count; ++j) {
        v3[j] = (unsigned short)(q1[j] + q2[j] + q3[j]);
        v5[j] = (unsigned short)(v3[j] + q0[j] + q4[j]);
    }
}

/* B4 | B8 << 16 and ((Q - B8)^2 + 128 >> 8) + spread of count blocks. v3 and v5 start two blocks left of the first;
 * w3 and w5 are its 3- and 5-wide windows, moved along before each later block. */
static void x70_smooth_skin_bandq(unsigned int *b48, unsigned int *square, const unsigned short *q,
                                  const unsigned short *spread, const unsigned short *v3, const unsigned short *v5,
                                  unsigned int w3, unsigned int w5, unsigned int count)
{
    unsigned int j;
    for (j = 0; j < count; ++j) {
        unsigned int b4, b8;
        int d;
        if (j) {
            w3 += (unsigned int)v3[j + 3] - v3[j];
            w5 += (unsigned int)v5[j + 4] - v5[j - 1];
        }
        b4 = (w3 * R9 + 32768u) >> 16;
        b8 = (w5 * R25 + 32768u) >> 16;
        d = (int)q[j] - (int)b8;
        b48[j] = b4 | b8 << 16;
        square[j] = (((unsigned int)(d * d) + 128u) >> 8) + spread[j];
    }
}

/* Column sums of 3 rows of the gate's terms. */
static void x70_smooth_skin_column3(unsigned int *w, const unsigned int *a, const unsigned int *b, const unsigned int *c,
                                    unsigned int count)
{
    unsigned int j;
    for (j = 0; j < count; ++j)
        w[j] = a[j] + b[j] + c[j];
}

/* D and 128 - k2 of count blocks: w starts one block left of the first, sum is its 3-wide window, moved along
 * before each later block; V = min((sum 455 + 2^11) >> 12, 65535). */
static void x70_smooth_skin_gateq(int *d, unsigned char *fine, const unsigned int *b48, const unsigned short *q,
                                  const unsigned int *w, unsigned int sum, const unsigned char (*cut)[4],
                                  unsigned int count)
{
    unsigned int j;
    for (j = 0; j < count; ++j) {
        unsigned int v;
        const unsigned char *k;
        int b4 = (int)(b48[j] & 0xffffu), b8 = (int)(b48[j] >> 16);
        if (j)
            sum += w[j + 2] - w[j - 1];
        v = (sum * GATE_R9 + 2048u) >> 12;
        k = cut[gate(v < 65535u ? v : 65535u)];
        d[j] = -(k[0] * (b4 - b8) + k[1] * (q[j] - b4));
        fine[j] = k[2];
    }
}

/* One output row's vertical blends of count blocks: wa (low half of weights) of the row above, wb (high half) of
 * the row below, D's with 2^13 added. */
static void x70_smooth_skin_blend(int *vd, int *vq, const int *da, const int *db, const unsigned short *qa,
                                  const unsigned short *qb, unsigned int weights, unsigned int count)
{
    int wa = (int)(weights & 0xffffu), wb = (int)(weights >> 16);
    for (; count; --count) {
        *vd++ = wa * *da++ + wb * *db++ + 8192;
        *vq++ = wa * *qa++ + wb * *qb++;
    }
}

/* Q and the spread of cells blocks of four raster rows (H rows r0 + r1 and r2 + r3). */
static void x70_smooth_skin_quarter(unsigned short *q, unsigned short *spread, const unsigned char *r0,
                                    const unsigned char *r1, const unsigned char *r2, const unsigned char *r3,
                                    unsigned int cells)
{
    unsigned int j, k;
    for (j = 0; j < cells; ++j, r0 += 8, r1 += 8, r2 += 8, r3 += 8) {
        int h[4], sum, squares = 0;
        h[0] = r0[0] + r0[1] + r1[0] + r1[1];
        h[1] = r0[4] + r0[5] + r1[4] + r1[5];
        h[2] = r2[0] + r2[1] + r3[0] + r3[1];
        h[3] = r2[4] + r2[5] + r3[4] + r3[5];
        sum = h[0] + h[1] + h[2] + h[3];
        for (k = 0; k < 4; ++k)
            squares += (4 * h[k] - sum) * (4 * h[k] - sum);
        q[j] = (unsigned short)sum;
        spread[j] = (unsigned short)(((unsigned int)squares + 512u) >> 10);
    }
}

/* The output of cells x 4 pixels of a row in place. vd and vq start at the cell left of the first (padded rows):
 * per cell, g = vd + c vq of it and its two neighbors with its own c = 128 - k2; each pixel's p = w0 g + w1 g of
 * its phase's cells (weights in eighths); Y' = clamp(Y + ((p - 1024 c Y) >> 17)): vd's 2^13 rounds it. */
static void x70_smooth_skin_out(unsigned char *row, const int *vd, const int *vq, const unsigned char *fine,
                                unsigned int cells)
{
    static const signed char phase[4][3] = {{-1, 3, 5}, {-1, 1, 7}, {0, 7, 1}, {0, 5, 3}};
    unsigned int i, r;
    for (i = 0; i < cells; ++i, row += 8) {
        int c = fine[i], g[3];
        for (r = 0; r < 3; ++r)
            g[r] = vd[i + r] + c * vq[i + r];
        for (r = 0; r < 4; ++r) {
            unsigned char *y = row + (r >> 1) * 4 + (r & 1);
            int p = phase[r][1] * g[1 + phase[r][0]] + phase[r][2] * g[2 + phase[r][0]];
            int value = *y + ((p - 1024 * c * *y) >> 17);
            *y = (unsigned char)(value < 0 ? 0 : value > 255 ? 255 : value);
        }
    }
}
#endif

static unsigned int clamp_index(int i, unsigned int size)
{
    return i < 0 ? 0u : (unsigned int)i >= size ? size - 1 : (unsigned int)i;
}

/* Row r's original packed row: from the edge copy or the raster. */
static const unsigned char *source(const struct x70_smooth_skin_band *b, unsigned int r)
{
    if (r - b->edge_first < b->edge_rows)
        return b->edge + (r - b->edge_first) * b->edge_stride;
    return b->data + r * b->stride;
}

static unsigned int quarter_width(const struct x70_smooth_skin_band *b)
{
    return (b->width / 2 + 1) / 2;
}

/* Q and the spread of quarter row a. Its two half rows are raster rows r[0] + r[1] and r[2] + r[3] (the last
 * row repeated past the height), the last H column repeated past an odd half width. */
static void quarter_row(struct x70_smooth_skin_band *b, unsigned int a)
{
    struct x70_smooth_skin_scratch *s = b->scratch;
    unsigned int halves = (b->height + 1) / 2, pairs = b->width / 2, n = quarter_width(b), j, e;
    unsigned short *q = s->q[a % 8] + 2, *spread = s->spread[a % 4];
    const unsigned char *r[4];
    for (e = 0; e < 2; ++e) {
        unsigned int t = 2 * a + e < halves ? 2 * a + e : halves - 1;
        r[2 * e] = source(b, 2 * t);
        r[2 * e + 1] = source(b, 2 * t + 1 < b->height ? 2 * t + 1 : b->height - 1);
    }
    x70_smooth_skin_quarter(q, spread, r[0], r[1], r[2], r[3], pairs / 2);
    for (j = pairs / 2; j < n; ++j) {
        unsigned int h[4], k, sum = 0, squares = 0;
        for (k = 0; k < 4; ++k) {
            unsigned int x = 2 * j + (k & 1) < pairs ? 2 * j + (k & 1) : pairs - 1, e0 = k >> 1;
            const unsigned char *p0 = r[2 * e0] + x * 4, *p1 = r[2 * e0 + 1] + x * 4;
            h[k] = p0[0] + p0[1] + p1[0] + p1[1];
            sum += h[k];
        }
        for (k = 0; k < 4; ++k) {
            int d = 4 * (int)h[k] - (int)sum;
            squares += (unsigned int)(d * d);
        }
        q[j] = (unsigned short)sum;
        spread[j] = (unsigned short)((squares + 512u) >> 10);
    }
    q[-2] = q[-1] = q[0];
    q[n] = q[n + 1] = q[n - 1];
}

/* B4, B8 and the gate's term of quarter row t, from Q rows t - 2 .. t + 2, CHUNK blocks at a time: the column
 * sums of 3 and 5 rows (blocks c0 - 2 .. c1 + 1), then the windows along the row. */
static void band_row(struct x70_smooth_skin_band *b, unsigned int t)
{
    struct x70_smooth_skin_scratch *s = b->scratch;
    const unsigned short *q[5];
    unsigned int n = quarter_width(b), c0, c1, *square = s->square[t % 4] + 1;
    int k;
    for (k = 0; k < 5; ++k)
        q[k] = s->q[clamp_index((int)t + k - 2, b->quarters) % 8] + 2;
    for (c0 = 0; c0 < n; c0 = c1) {
        const unsigned short *v3 = s->v3, *v5 = s->v5;
        c1 = c0 + CHUNK < n ? c0 + CHUNK : n;
        x70_smooth_skin_columns(s->v3, s->v5, q[0] + c0 - 2, q[1] + c0 - 2, q[2] + c0 - 2, q[3] + c0 - 2,
                                q[4] + c0 - 2, c1 - c0 + 4);
        x70_smooth_skin_bandq(s->b48[t % 4] + c0, square + c0, q[2] + c0, s->spread[t % 4] + c0, v3, v5,
                              (unsigned int)v3[1] + v3[2] + v3[3], (unsigned int)v5[0] + v5[1] + v5[2] + v5[3] + v5[4],
                              c1 - c0);
    }
    square[-1] = square[0];
    square[n] = square[n - 1];
}

/* The gate, D and 128 - k2 of quarter row u, from the band rows u - 1 .. u + 1, CHUNK blocks at a time: the
 * column sums of 3 rows (blocks c0 - 1 .. c1), then the windows along the row. */
static void d_row(struct x70_smooth_skin_band *b, unsigned int u)
{
    struct x70_smooth_skin_scratch *s = b->scratch;
    const unsigned int *c[3];
    unsigned int n = quarter_width(b), c0, c1;
    int *d = s->d[u % 4] + 1, k;
    for (k = 0; k < 3; ++k)
        c[k] = s->square[clamp_index((int)u + k - 1, b->quarters) % 4] + 1;
    for (c0 = 0; c0 < n; c0 = c1) {
        c1 = c0 + CHUNK < n ? c0 + CHUNK : n;
        x70_smooth_skin_column3(s->w, c[0] + c0 - 1, c[1] + c0 - 1, c[2] + c0 - 1, c1 - c0 + 2);
        x70_smooth_skin_gateq(d + c0, s->fine[u % 4] + c0, s->b48[u % 4] + c0, s->q[u % 8] + 2 + c0, s->w,
                              s->w[0] + s->w[1] + s->w[2], b->cut, c1 - c0);
    }
    d[-1] = d[0];
    d[n] = d[n - 1];
}

static void bands_through(struct x70_smooth_skin_band *b, unsigned int t)
{
    while (b->band_next <= t) {
        unsigned int need = b->band_next + 2 < b->quarters ? b->band_next + 2 : b->quarters - 1;
        while (b->q_next <= need)
            quarter_row(b, b->q_next++);
        band_row(b, b->band_next++);
    }
}

static void d_through(struct x70_smooth_skin_band *b, unsigned int u)
{
    while (b->d_next <= u) {
        bands_through(b, b->d_next + 1 < b->quarters ? b->d_next + 1 : b->quarters - 1);
        d_row(b, b->d_next++);
    }
}

int x70_smooth_skin_start(struct x70_smooth_skin_band *b, unsigned char *data, unsigned int width,
                          unsigned int height, unsigned int stride, int level, unsigned int first, unsigned int last,
                          const unsigned char *edge, unsigned int edge_stride, unsigned int edge_first,
                          unsigned int edge_rows, struct x70_smooth_skin_scratch *s)
{
    const unsigned char (*k)[X70_SMOOTH_SKIN_GATES];
    unsigned int i, q0 = first / 4;
    if (level <= X70_SMOOTH_SKIN_OFF || level >= X70_SMOOTH_SKIN_LEVELS || !width || (width & 1) ||
        width > X70_SMOOTH_SKIN_MAX_WIDTH || !height || stride < width * 2 || first >= last || last > height)
        return -22;
    k = x70_smooth_skin_gains[level - 1];
    for (i = 0; i < X70_SMOOTH_SKIN_GATES; ++i) {
        b->cut[i][0] = (unsigned char)(128 - k[0][i]);
        b->cut[i][1] = (unsigned char)(128 - k[1][i]);
        b->cut[i][2] = (unsigned char)(128 - k[2][i]);
        b->cut[i][3] = 0;
    }
    b->data = data;
    b->width = width;
    b->height = height;
    b->stride = stride;
    b->y = first;
    b->last = last;
    b->quarters = (height + 3) / 4;
    b->edge = edge;
    b->edge_stride = edge_stride;
    b->edge_first = edge ? edge_first : 0;
    b->edge_rows = edge ? edge_rows : 0;
    b->scratch = s;
    /* Everything above first the band reads: D from quarter row first / 4 - 1, its band rows from one above
     * that and their Q from two above those. */
    b->q_next = q0 >= 4 ? q0 - 4 : 0;
    b->band_next = q0 >= 2 ? q0 - 2 : 0;
    b->d_next = q0 >= 1 ? q0 - 1 : 0;
    d_through(b, q0 + 1 < b->quarters ? q0 + 1 : b->quarters - 1);
    return 0;
}


void x70_smooth_skin_rows(struct x70_smooth_skin_band *b)
{
    static const unsigned char weights[4][2] = {{3, 5}, {1, 7}, {7, 1}, {5, 3}};
    struct x70_smooth_skin_scratch *s = b->scratch;
    unsigned int first = b->y, q = first / 4, end = q * 4 + 4 < b->last ? q * 4 + 4 : b->last, cells = b->width / 4;
    unsigned int c0, c1, y;
    const unsigned char *fine;
    if (first >= b->last)
        return;
    d_through(b, q + 1 < b->quarters ? q + 1 : b->quarters - 1);
    fine = s->fine[q % 4];
    /* CHUNK blocks at a time across every row, so the blends and the chunk's ring rows stay in the data cache for
     * all of them: blocks c0 - 1 .. c1 (padded rows' c0 .. c1 + 1). */
    for (c0 = 0;; c0 = c1) {
        c1 = c0 + CHUNK < cells ? c0 + CHUNK : cells;
        for (y = first; y < end; ++y) {
            unsigned int r = y & 3, top = clamp_index((int)q - (r < 2), b->quarters);
            unsigned int bottom = clamp_index((int)q + (r >= 2), b->quarters);
            unsigned char *row = b->data + y * b->stride;
            x70_smooth_skin_blend(s->vd, s->vq, s->d[top % 4] + c0, s->d[bottom % 4] + c0, s->q[top % 8] + 1 + c0,
                                  s->q[bottom % 8] + 1 + c0,
                                  (unsigned int)weights[r][0] | (unsigned int)weights[r][1] << 16, c1 - c0 + 2);
            x70_smooth_skin_out(row + 8 * c0, s->vd, s->vq, fine + c0, c1 - c0);
            if (c1 >= cells && (b->width & 2)) {
                /* The last block's first two pixels: phases 0 and 1, the block and its left neighbor. */
                int c = fine[cells], g0 = s->vd[cells - c0] + c * s->vq[cells - c0];
                int g1 = s->vd[cells - c0 + 1] + c * s->vq[cells - c0 + 1];
                unsigned char *p = row + cells * 8;
                int e;
                for (e = 0; e < 2; ++e) {
                    int value = p[e] + (((e ? g0 + 7 * g1 : 3 * g0 + 5 * g1) - 1024 * c * p[e]) >> 17);
                    p[e] = (unsigned char)(value < 0 ? 0 : value > 255 ? 255 : value);
                }
            }
        }
        if (c1 >= cells)
            break;
    }
    b->y = end;
}

int x70_smooth_skin_apply(unsigned char *data, unsigned int width, unsigned int height, unsigned int stride,
                          int level, struct x70_smooth_skin_scratch *s)
{
    struct x70_smooth_skin_band b;
    if (x70_smooth_skin_start(&b, data, width, height, stride, level, 0, height, 0, 0, 0, 0, s))
        return -22;
    while (b.y < b.last)
        x70_smooth_skin_rows(&b);
    return 0;
}
