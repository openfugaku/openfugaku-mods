/* HALATION's lanes against the plain passes as the camera calls them (rows in strips, the mask in steps, a tile row at
 * a time): light, picture, padding and block guards, on random pictures and settings. The rows go to the lanes in a
 * random order on one thread, or side by side on four (fake_threads.h). Usage: lanes_check SEED ROUNDS */
#include "fake_threads.h"
#include "fm_halation_lanes.h"
#include "x70_halation_setting.h"
#include "xpp_halation.h"
#include <stdio.h>
#include <stdlib.h>
#ifndef FM_HALATION_EVEN
#define FM_HALATION_EVEN 0
#endif

typedef unsigned char u8;
typedef unsigned int u32;
void xpp_halo_extract_rows(const struct x70_halo_raster *, const struct x70_halo_tables *, const struct x70_halo_workspace *,
    unsigned int first, unsigned int end, unsigned int *accumulators);

static u32 seed;
static u32 rnd(u32 n) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed % n; }

/* ---- crews ---- */
struct shuffled { struct FM_RowCrew crew; u32 lanes, fail_at, runs; };

static int run_shuffled(const struct FM_RowCrew *crew, FM_RowWork work, const void *job, unsigned int bytes, unsigned int rows)
{
    struct shuffled *s = (struct shuffled *)crew;
    u32 *order = malloc((rows + 1) * sizeof *order), k;
    assert(order && bytes <= FM_ROW_JOB_BYTES);
    if (++s->runs == s->fail_at) {
        free(order);
        return 0;
    }
    for (k = 0; k < rows; ++k) order[k] = k;
    for (k = rows; k > 1; --k) { u32 j = rnd(k), t = order[k - 1]; order[k - 1] = order[j]; order[j] = t; }
    for (k = 0; k < rows; ++k) {
        struct FM_RowLane lane = {rnd(s->lanes), 0};
        u32 last = k + 1;
        while (last < rows && order[last] == order[last - 1] + 1) ++last;       /* several rows in one call, too */
        work(job, order[k], order[k] + last - k, &lane);
        k = last - 1;
    }
    free(order);
    return 1;
}

/* ---- what the lanes report as written ---- */
static u8 *picture, *covered;
static size_t picture_bytes;
static void written(void *rows, unsigned int bytes)
{
    size_t at = (size_t)((u8 *)rows - picture);
    assert(at + bytes <= picture_bytes);
    memset(covered + at, 1, bytes);
}

/* ---- pictures ---- */
static void paint(u8 *p, u32 w, u32 h, u32 stride, u32 kind)
{
    u32 x, y, k, lamps = kind == 2 ? 1 + rnd(FM_HALATION_EVEN ? 3 : 6) : 0;
    for (y = 0; y < h; ++y)
        for (x = 0; x < w * 2; ++x) {
            u32 luma = (x & 3) < 2;
            p[y * stride + x] = kind == 0 ? (u8)rnd(256) : kind == 1 ? (luma ? 255 : 128) :
                kind == 3 ? (u8)(luma ? 0 : 128) : kind == 4 ? (u8)(luma ? (x * 255 / (w * 2)) : 100 + rnd(56)) :
                luma ? (u8)(16 + rnd(20)) : (u8)(110 + rnd(36));
        }
    for (k = 0; k < lamps; ++k) {
        u32 cx = rnd(w), cy = rnd(h), r = 1 + rnd(w / 8 + 3);
        for (y = cy > r ? cy - r : 0; y < h && y <= cy + r; ++y)
            for (x = cx > r ? cx - r : 0; x < w && x <= cx + r; ++x)
                p[y * stride + (x & ~1u) * 2 + (x & 1)] = 255;
    }
    if (kind == 5) {            /* one light in a corner or on the last pair */
        x = rnd(2) ? w - 1 : 0; y = rnd(2) ? h - 1 : 0;
        p[y * stride + (x & ~1u) * 2 + (x & 1)] = 255;
    }
}

struct plain {
    struct x70_halo_workspace w;
    u32 *accumulators;
    int lit;
};

static void *room(size_t bytes) { void *p = malloc(bytes + 64); assert(p); memset(p, 0xC3, bytes + 64); return p; }

static void run_plain(struct plain *s, const struct x70_halo_raster *p, const struct x70_halo_tables *t, u32 mw, u32 mh)
{
    u32 k, y;
    for (k = 0; k < 4; ++k) s->w.plane[k] = room(mw * mh * 2);
    s->w.cells = mw * mh;
    s->w.columns = room(mw * 4);
    s->w.column_capacity = mw;
    s->accumulators = room(mw * 8);
    assert(!x70_halo_extract(p, t, &s->w, 0, 0, s->accumulators));
    for (y = 0; y < p->height; y += 16)
        xpp_halo_extract_rows(p, t, &s->w, y, y + 16 < p->height ? y + 16 : p->height, s->accumulators);
    for (k = 0, s->lit = 1; k < X70_HALO_MASK_STEPS && s->lit >= 0; ++k)
        s->lit = x70_halo_mask_step(p, t, &s->w, k);
    assert(s->lit >= 0);
    if (s->lit)
        for (k = 0; k <= mh; ++k) assert(x70_halo_composite(p, t, &s->w, k, 1) >= 0);
}

static void free_plain(struct plain *s)
{
    u32 k;
    for (k = 0; k < 4; ++k) free(s->w.plane[k]);
    free(s->w.columns); free(s->accumulators);
}

/* The passes in the order the camera's pass calls them. The lit cells, or -1 when the crew failed. */
static int run_lanes(struct FM_HaloLanes *l, const struct FM_RowCrew *crew, u32 step, int spoil)
{
    int lit = 0;
    u32 k;
    if (!FM_HaloLanes_extract(l, crew)) return -1;
    if (spoil)
        for (k = 0; k < 65536; ++k) ((u8 *)l->lane[0].light.added)[k] ^= 1;
    lit = FM_HaloLanes_source(l, crew);
    if (lit < 0) return -1;
    if (lit) {
        if (!FM_HaloLanes_spread(l, crew)) return -1;
        lit = FM_HaloLanes_light(l, crew);
        if (lit < 0) return -1;
    }
    if (lit)
        for (k = 0; k <= l->rows; k += step)
            if (!FM_HaloLanes_composite(l, crew, k, k + step)) return -1;
    return lit;
}

int main(int argc, char **argv)
{
    static struct x70_halo_tables tables;
    static struct FM_FrameCrew threads;
    static const char *const names[] = {"a", "b", "c", "d"};
    static _Alignas(64) u8 stacks[4 * 8192];
    u32 round, rounds, lit_rounds = 0, partial = 0;
    assert(argc == 3);
    seed = (u32)atoi(argv[1]) * 2654435761u | 1u;
    rounds = (u32)atoi(argv[2]);
    for (round = 0; round < rounds; ++round) {
        struct x70_halo_config config;
        struct x70_halo_raster raster;
        struct plain plain;
        u32 w = 2 * (1 + rnd(round % 7 ? 180 : 500)), h = 1 + rnd(round % 5 ? 130 : 420), pad = 4 * rnd(9), mw, mh;
        u32 bytes, checked, mode, kind = FM_HALATION_EVEN && rnd(16) ? 2 : rnd(7) % 6;    /* even light: lamps in the dark */
        u8 *start, *expected, *block, *held;
        int inside = round % 50 == 1;
        assert(!x70_halo_setting_config(1 + rnd(X70_HALO_STRENGTHS - 1), rnd(3), rnd(3), 6000, &config));
        assert(!x70_halo_prepare(&config, &tables));
        tables.config.reduction = 4 * (1 + rnd(16));
        tables.config.scale = 64 + rnd(449);
        if (!rnd(3)) { tables.config.reduction = 28; tables.config.scale = 179; }       /* the X-T4's full size */
        if (inside) {                           /* the X-T4's photo inside a wider picture, its rows off the cache lines */
            w = 6240; pad = 0x3400 - 2 * w;
            tables.config.reduction = 28; tables.config.scale = 179;
        }
        raster = (struct x70_halo_raster){0, w, h, w * 2 + pad};
        picture_bytes = (size_t)h * raster.stride;
        assert(!posix_memalign((void **)&held, 64, picture_bytes + 128));
        memset(held, 0x5C, picture_bytes + 128);
        picture = held + (inside ? 32 : 0);
        start = room(picture_bytes); expected = room(picture_bytes); covered = room(picture_bytes);
        paint(start, w, h, raster.stride, kind);
        assert(!x70_halo_cells((raster.data = expected, &raster), &tables, &mw, &mh));
        memcpy(expected, start, picture_bytes);
        run_plain(&plain, &raster, &tables, mw, mh);
        lit_rounds += plain.lit > 0;
        partial += w % tables.config.reduction != 0;
        raster.data = picture;
        for (mode = 0; mode < 8; ++mode) {
            struct shuffled crew = {{run_shuffled}, 1 + mode % 4, 0, 0};
            static struct FM_FrameCrewRows rows;
            const struct FM_RowCrew *use = &crew.crew;
            struct FM_HaloLanes *l;
            int lit, spoil = mode == 6;
            size_t k;
            checked = mode == 5 || mode == 6;
            bytes = FM_HaloLanes_bytes(&raster, &tables, (int)checked);
            assert(bytes && !posix_memalign((void **)&block, FM_HALO_LANES_ALIGN, bytes + 256));
            memset(block, 0xA5, bytes + 256);
            memcpy(picture, start, picture_bytes);
            memset(covered, 0, picture_bytes);
            assert(!FM_HaloLanes_open(&raster, &tables, block, bytes - 1, (int)checked, written));
            assert(!FM_HaloLanes_open(&raster, &tables, block + 128, bytes, (int)checked, written));
            assert(block[bytes - 1] == 0xA5 && block[128 + bytes - 1] == 0xA5);
            l = FM_HaloLanes_open(&raster, &tables, block, bytes, (int)checked, written);
            assert(l == (void *)block && l->columns == mw && l->rows == mh);
            if (mode == 7 || mode == 4) {
                struct FM_FrameCrewPlan plan = {stacks, 8192, 4, 1, names, 0, 0, 0};
                fake.waits = 0;
                FM_FrameCrew_rows(&rows, &threads, FM_FrameCrew_begin(&threads, &plan));
                use = &rows.crew;
            }
            lit = run_lanes(l, use, mode == 0 ? mh + 1 : 1 + rnd(20), spoil);
            if (use == &rows.crew) assert(FM_FrameCrew_end(&threads));
            assert(lit == plain.lit);
            assert(!FM_HaloLanes_lightDiffers(l, plain.w.plane[2]));
            assert(!memcmp(picture, expected, picture_bytes));                  /* the padding too */
            for (k = 0; k < picture_bytes; ++k) assert(picture[k] == start[k] || covered[k]);
            for (k = 0; k < 256; ++k) assert(block[bytes + k] == 0xA5);
            for (k = 0; k < (size_t)(picture - held); ++k) assert(held[k] == 0x5C);
            for (k += picture_bytes; k < picture_bytes + 128; ++k) assert(held[k] == 0x5C);
            assert(spoil || !FM_HaloLanes_bad(l));
            if (spoil && plain.lit > 0 && memcmp(start, expected, picture_bytes)) assert(FM_HaloLanes_bad(l));
            if (plain.lit > 0 && !spoil) {              /* from a tile inside a tile row on: what lies in front of it stays */
                u32 ti = rnd(mh + 1), column = rnd(mw + 2), r = tables.config.reduction, y, x, top = ti ? ti * r - r / 2 : 0;
                u32 left = column ? 2 * (column * r - r / 2) : 0, bottom = ti * r + r / 2;
                struct shuffled again = {{run_shuffled}, 1 + mode % 4, 0, 0};
                memcpy(picture, start, picture_bytes);
                assert(FM_HaloLanes_compositeFrom(l, &again.crew, ti, column, mh + 1));
                for (y = 0; y < h; ++y)
                    for (x = 0; x < raster.stride; ++x)
                        assert(picture[y * raster.stride + x] ==
                            (y < top || (y < bottom && x < left) ? start : expected)[y * raster.stride + x]);
                assert(!FM_HaloLanes_bad(l));
            }
            if (plain.lit > 0 && mode == 1) {                                   /* a crew that fails is told, at every pass */
                u32 at;
                for (at = 1; at <= (FM_HALATION_EVEN ? 6 : 4); ++at) {
                    crew.fail_at = at; crew.runs = 0;
                    memcpy(picture, start, picture_bytes);
                    l = FM_HaloLanes_open(&raster, &tables, block, bytes, 0, written);
                    assert(l && run_lanes(l, use, mh + 1, 0) == -1);
                    assert(at == (FM_HALATION_EVEN ? 6 : 4) || !memcmp(picture, start, picture_bytes));
                    /* nothing written before compositing */
                }
                at = rnd(mw * mh);
                plain.w.plane[2][at] ^= 1;
                assert(FM_HaloLanes_lightDiffers(l, plain.w.plane[2]) == 1);
                plain.w.plane[2][at] ^= 1;
            }
            free(block);
        }
        free_plain(&plain);
        free(held); free(start); free(expected); free(covered);
    }
    printf("lanes: %u pictures, %u with light, %u with a cut last column: the same bytes in every mode\n",
           rounds, lit_rounds, partial);
    assert(lit_rounds * 3 > rounds && partial * 3 > rounds);
    return 0;
}
