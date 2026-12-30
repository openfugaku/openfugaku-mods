/* hd_draw.c: see hd_draw.h.  Freestanding C; writes only the picture's windows (the copy going back) and the rooms it was given.  Every loop has a fixed bound.
 *
 * Memory, room 0: the block T for the DSP (tables 0x57800 bytes; one or two sets of records), the plan, the lanes' scratch.  A photo that is compared also needs copies of its windows, 0x6200 bytes each: the rest and the other rooms.
 * Everything lit = 2,100 windows.  When one set holds the whole photo there is one stage.  Else two sets take turns: while the DSP draws stage n the cores prepare stage n + 1.
 *
 * A photo that is not compared has no copies.  When its job ends late or short, the number of the DMA queue's last message says what was stored (cut_off): whole windows stay, windows nobody has
 * touched are left to the four cores, and at most one window between them stays as it is.
 *
 * The tables are the same for every photo of a setting: they are made once, kept in memory of our own and copied from there, each part with its sum.
 *
 * Caches.  Before a start: the windows (behind the copying, if they are copied, by the same lane), the records, the tables go to memory and out of the caches; nobody touches the windows' tile rows until the job is over.
 * After it: the lines are dropped again (a core may have read ahead) before anybody looks at them. */
#include "hd_draw.h"
#include "hd_const.generated.h"
#ifdef __arm__
#include "x70mod.h"
#else
#define X70_DATA_REGION_BULK(name)
#endif

typedef unsigned int u32;
typedef __UINTPTR_TYPE__ address;
#define LOW_END 0x10000000u
#define HIGH_END 0x40000000u
#define ROW 896u                        /* bytes of a window's row */
#define COPY (ROW * 28u)
#define GROUPS 28u
#define WINDOWS_MOST 2100u
#define TILES_MOST (HD_COLUMNS + 1u)
#define LANE_BYTES (64u + TILES_MOST * sizeof(struct HdDraw_tile))
#define PLAN_BYTES (4224u + 1216u)      /* the windows; two sums a tile row */
#define PICTURE_BYTES (HD_HEIGHT * HD_PITCH)
#define AHEAD 256u                      /* bytes a copy asks for in advance */
#define CARRY (3u | 6u << 8 | 8u << 16)
_Static_assert(sizeof(struct HdDraw_tile) == 128, "32 words");
_Static_assert(HD_T_REC % 64 == 0 && HD_REC_BYTES % 64 == 0 && LANE_BYTES % 64 == 0 && PLAN_BYTES % 64 == 0, "no cache line has two owners");
_Static_assert(HD_RECORDS_MOST == WINDOWS_MOST + 1, "the program's own bound");

/* The tables of the last setting, to copy from. */
#define PART 0x1C00u
#define PARTS (HD_T_REC / PART)
_Static_assert(HD_T_REC % PART == 0 && PART % 64 == 0, "whole parts, whole cache lines");
static u32 kept[HD_T_REC / 4u] X70_DATA_REGION_BULK(halation_dsp_tables) __attribute__((aligned(64)));
static struct { u32 made, sum[PARTS]; unsigned short linear[512]; } kept_of;

struct shared { struct HdDraw *d; struct HdDraw_stage stage; };

static u32 smaller(u32 a, u32 b) { return a < b ? a : b; }
static u32 fold(u32 n) { return (n ^ n >> 16) & 0xFFFFu; }

/* ---- Places ---- */

static u32 top_of(u32 ti) { return ti ? ti * 28u - 14u : 0u; }
static u32 rows_of(u32 ti) { return ti ? smaller(28u, HD_HEIGHT - top_of(ti)) : 14u; }

struct place { u32 y, byte, bytes, at, rows; };

/* Half `half` of a window: where it lies in the picture, and in a row of 896 bytes. */
static struct place place_of(const unsigned char *window, u32 half)
{
    u32 ti = window[0], g = window[1], rows = rows_of(ti), skip = 14u * half, left = 448u * g;
    struct place p = {0, 0, ROW, 0, 0};
    if (rows <= skip)
        return p;
    p.y = top_of(ti) + skip;
    p.rows = smaller(rows - skip, 14u);
    p.at = g ? 0u : 28u;
    p.byte = g ? left - 28u : 0u;
    p.bytes = smaller(left + ROW - 28u, HD_WIDTH * 2u) - p.byte;
    return p;
}

static unsigned char *copy_of(const struct HdDraw *d, u32 set, u32 i)
{
    u32 k;
    i += set * d->most;
    for (k = 0; k + 1 < d->rooms && i >= d->places[k]; ++k)
        i -= d->places[k];
    return (unsigned char *)d->room[k].at + (k ? 0u : d->copies) + i * COPY;
}

static unsigned char *record_of(const struct HdDraw *d, u32 set, u32 i)      /* 0: the leading one */
{
    return (unsigned char *)d->room[0].at + d->records[set] + i * HD_REC_BYTES;
}

/* ---- Work for the lanes.  A lane that finds something wrong says so in its own line. ---- */

static u32 *lane_word(const struct HdDraw *d, u32 lane) { return (u32 *)(d->lanes + lane * LANE_BYTES); }

static int share(struct HdDraw *d, FM_RowWork work, const struct HdDraw_stage *stage, u32 rows)
{
    struct shared job = {d, *stage};
    if (!rows || d->crew->run(d->crew, work, &job, sizeof job, rows))
        return 1;
    d->lost = 1;                                            /* for good */
    return 0;
}

/* The same without helpers: for what must not fail. */
static void alone(struct HdDraw *d, FM_RowWork work, const struct HdDraw_stage *stage, u32 rows)
{
    struct shared job = {d, *stage};
    struct FM_RowLane lane = {0, 0};
    work(&job, 0, rows, &lane);
}

static u32 lanes_say(const struct HdDraw *d)
{
    u32 k, n = 0;
    for (k = 0; k < HD_LANES; ++k)
        n += lane_word(d, k)[0];
    return n;
}

/* Tile rows that somebody has written to although no job was to: a lane's second word. */
static u32 lanes_changed(const struct HdDraw *d)
{
    u32 k, n = 0;
    for (k = 0; k < HD_LANES; ++k)
        n += lane_word(d, k)[1];
    return n;
}

static void lanes_clear(const struct HdDraw *d)
{
    u32 k;
    for (k = 0; k < HD_LANES; ++k)
        lane_word(d, k)[0] = lane_word(d, k)[1] = 0;
}

static u32 add_row(u32 h, const u32 *p, u32 words)
{
    for (; words; --words)
        h = (h ^ *p++) * 0x01000193u;
    return h;
}

/* Sums of a tile row, the whole pitch: [0] of everything, [1] of what no window covers. */
static void sums_of(const struct HdDraw *d, u32 ti, u32 *out)
{
    const unsigned char *row = (const unsigned char *)d->picture.at + top_of(ti) * HD_PITCH;
    u32 y, i, rows = rows_of(ti);
    out[0] = out[1] = 0x811C9DC5u;
    for (y = 0; y < rows; ++y, row += HD_PITCH) {
        u32 at = 0;
        out[0] = add_row(out[0], (const u32 *)row, HD_PITCH / 4u);
        for (i = d->row[ti]; i < d->row[ti + 1]; ++i) {
            struct place p = place_of(d->window + 2 * i, 0);
            out[1] = add_row(out[1], (const u32 *)(row + at), (p.byte - at) / 4u);
            at = p.byte + p.bytes;
        }
        out[1] = add_row(out[1], (const u32 *)(row + at), (HD_PITCH - at) / 4u);
    }
}

/* The sums of a tile row as it is in memory, not as a core remembers it. */
static void sums_in_memory(const struct HdDraw *d, u32 ti, u32 *out)
{
    const unsigned char *row = (const unsigned char *)d->picture.at + top_of(ti) * HD_PITCH;
    u32 y;
    for (y = 0; y < rows_of(ti); ++y)
        HdDraw_cache(row + y * HD_PITCH, HD_PITCH);
    sums_of(d, ti, out);
    for (y = 0; y < rows_of(ti); ++y)
        HdDraw_cache(row + y * HD_PITCH, HD_PITCH);
}

enum { SUMS_FIRST, SUMS_CONFIRM, SUMS_LAST };

/* stage.set says what for: all rows in front of the first job; a stage's, once it is confirmed, with what the windows hold now;
 * all rows again behind the last job: no job may have touched another stage's windows either. */
static void sum_rows(const void *job, u32 first, u32 last, const struct FM_RowLane *lane)
{
    const struct shared *s = job;
    for (; first < last && FM_RowLane_live(lane); ++first) {      /* (4 tile rows a step: 32 bytes of sums, a line has one owner) */
        u32 ti;
        for (ti = first * 4u; ti < first * 4u + 4u && ti < HD_TILE_ROWS; ++ti) {
            u32 now[2], *was = s->d->sums + 2 * ti;
            if (s->stage.set == SUMS_CONFIRM && (ti < s->stage.first || ti >= s->stage.end))
                continue;
            sums_in_memory(s->d, ti, now);
            if (s->stage.set == SUMS_FIRST)
                was[1] = now[1];
            if (s->stage.set != SUMS_LAST)
                was[0] = now[0];
            if (now[0] != was[0] || now[1] != was[1])
                ++lane_word(s->d, lane->index)[1];
        }
    }
}
FM_ROW_WORK(sum_rows);

static void tables_rows(const void *job, u32 first, u32 last, const struct FM_RowLane *lane)
{
    const struct HdDraw *d = ((const struct shared *)job)->d;
    unsigned char *t = d->room[0].at;
    for (; first < last && FM_RowLane_live(lane); ++first) {
        u32 i, k, *o;
        if (first < GROUPS + 1u) {                      /* the dither's x half, 8 tiles: 28 columns, << 8 and << 7 */
            u32 x = first * 224u - 14u;
            o = (u32 *)(t + HD_T_FX + first * HD_FX_BYTES);
            for (i = 0; i < 28u; ++i, o += 16)
                for (k = 0; k < 8u; ++k) {
                    u32 f = fold((x + 28u * k + i) * 0x1F123BB5u);
                    o[k] = f << 8;
                    o[8 + k] = f << 7;
                }
            HdDraw_cache((unsigned char *)o - HD_FX_BYTES, HD_FX_BYTES);
        } else {                                        /* its y half, 28 rows; 128 light codes on top */
            u32 ti = first - (GROUPS + 1u);
            o = (u32 *)(t + HD_T_FY + ti * HD_FY_BYTES);
            for (i = 0; i < 28u; ++i, o += 16) {
                u32 f = fold((top_of(ti) + i) * 0x5F356495u);
                for (k = 0; k < 8u; ++k) {
                    o[k] = (f << 7) + (1u << 30);
                    o[8 + k] = f << 8;
                }
            }
            HdDraw_cache((unsigned char *)o - HD_FY_BYTES, HD_FY_BYTES);
        }
    }
}
FM_ROW_WORK(tables_rows);

/* `kept` -> the block; or the block -> `kept`, with its sums. */
static void part_rows(const void *job, u32 first, u32 last, const struct FM_RowLane *lane)
{
    const struct shared *s = job;
    for (; first < last && FM_RowLane_live(lane); ++first) {
        u32 *block = (u32 *)((unsigned char *)s->d->room[0].at + first * PART), *own = kept + first * (PART / 4u);
        const u32 *from = s->stage.set ? block : own;
        u32 *to = s->stage.set ? own : block, h = 0x811C9DC5u, i;
        for (i = 0; i < PART / 4u; ++i) {
            u32 v = from[i];
            to[i] = v;
            h = (h ^ v) * 0x01000193u;
        }
        if (s->stage.set)
            kept_of.sum[first] = h;
        else {
            HdDraw_cache(to, PART);
            if (h != kept_of.sum[first])
                ++*lane_word(s->d, lane->index);
        }
    }
}
FM_ROW_WORK(part_rows);

static void put_place(u32 *h, const unsigned char *window, u32 half)
{
    struct place p = place_of(window, half);
    h[0] = p.y; h[1] = p.byte; h[2] = p.bytes; h[3] = p.at; h[4] = p.rows;
}

static void none(u32 *h) { h[0] = h[1] = h[3] = h[4] = 0; h[2] = ROW; }

/* The two headers of record i: what leaves and what comes while its halves are computed. */
static void headers(const struct HdDraw *d, const struct HdDraw_stage *s, u32 i, u32 *h)
{
    const unsigned char *w = d->window + 2 * s->window;
    u32 k;
    for (k = 0; k < 32u; ++k)
        h[k] = 0;
    none(h); none(h + 5); none(h + 16); none(h + 21);
    if (i >= 2u)
        put_place(h, w + 2 * (i - 2u), 1);
    if (i >= 1u && i <= s->windows) {
        put_place(h + 5, w + 2 * (i - 1u), 1);
        put_place(h + 16, w + 2 * (i - 1u), 0);
        h[10] = h[26] = 1;
    }
    if (i < s->windows) {
        put_place(h + 21, w + 2 * i, 0);
        h[27] = HD_T_FX + w[2 * i + 1] * HD_FX_BYTES;
        h[28] = HD_T_FY + w[2 * i] * HD_FY_BYTES;
        h[29] = 1;
    }
}

/* A place that the DSP may be given: some bytes of a row, inside its pitch, and rows inside the picture. The DSP is not asked
 * what a transfer of 0 bytes is. */
static int place_fits(const u32 *h)
{
    return h[2] && !(h[2] & 3u) && h[2] <= ROW && h[1] <= HD_PITCH && h[2] <= HD_PITCH - h[1] && h[0] <= HD_HEIGHT && h[4] <= HD_HEIGHT - h[0];
}

static int headers_fit(const u32 *h)
{
    return place_fits(h) && place_fits(h + 5) && place_fits(h + 16) && place_fits(h + 21);
}

/* One lit tile's start values: a lane of the vectors. */
static int put_tile(u32 *record, const struct HdDraw_tile *q, u32 sub, u32 lane)
{
    u32 *v = record + 128u * sub + lane, *p = record + HD_PAR / 4u + 16u * sub + lane, i;
    const int *s = &q->v[0][0];
    for (i = 0; i < 16u; ++i)
        v[8 * i] = (u32)s[i];
    p[0] = (u32)q->b - (u32)q->db + 32768u;      /* one row above the first, with the rounding half in it */
    p[8] = (u32)q->sb - (u32)q->dsb;
    p[32] = (u32)q->db;
    p[40] = (u32)q->dsb;
    p[64] = (u32)q->c - (u32)q->dc + 32768u;
    p[72] = (u32)q->sr - (u32)q->dsr;
    p[96] = (u32)q->dc;
    p[104] = (u32)q->dsr;
    return q->carry == CARRY;
}

/* A window's row. The core does not wait for one line after the other: it asks for each some lines ahead, near the end for those
 * of the next row; never for a line outside the window's own rows but for the rest of a line that holds one of them. */
static void copy_row(u32 *to, const u32 *from, u32 bytes, u32 more)
{
    struct four { u32 w[4]; };
    u32 at;
    for (at = 0; at + 64u <= bytes; at += 64u, to += 16, from += 16) {
        if (at + AHEAD < bytes)
            __builtin_prefetch((const unsigned char *)from + AHEAD);
        else if (more)
            __builtin_prefetch((const unsigned char *)from + HD_PITCH + AHEAD - bytes);
        ((struct four *)to)[0] = ((const struct four *)from)[0];
        ((struct four *)to)[1] = ((const struct four *)from)[1];
        ((struct four *)to)[2] = ((const struct four *)from)[2];
        ((struct four *)to)[3] = ((const struct four *)from)[3];
    }
    for (; at < bytes; at += 4u)
        *to++ = *from++;
}

/* A tile row of a stage: its windows out of the caches, with copies of them in a photo that is compared; their records. */
static void prepare_rows(const void *job, u32 first, u32 last, const struct FM_RowLane *lane)
{
    const struct shared *s = job;
    struct HdDraw *d = s->d;
    const struct HdDraw_stage *stage = &s->stage;
    u32 set = stage->set;
    struct HdDraw_tile *tile = (struct HdDraw_tile *)(d->lanes + lane->index * LANE_BYTES + 64u);
    for (; first < last && FM_RowLane_live(lane); ++first) {
        u32 ti = stage->first + first, a = d->row[ti], z = d->row[ti + 1], i = a, j, y, n;
        if (d->checking) {                              /* nobody has touched these rows since the first look at them */
            u32 now[2];
            sums_in_memory(d, ti, now);
            if (now[0] != d->sums[2 * ti])
                ++lane_word(d, lane->index)[1];
        }
        for (; i < z; ++i) {
            struct place p = place_of(d->window + 2 * i, 0);
            const unsigned char *from = (const unsigned char *)d->picture.at + p.y * HD_PITCH + p.byte;
            u32 *to = d->checking ? (u32 *)copy_of(d, set, i - stage->window) : 0, *r = (u32 *)record_of(d, set, i - stage->window + 1u);
            for (y = 0; y < rows_of(ti); ++y, from += HD_PITCH) {
                if (to)
                    copy_row(to + y * (ROW / 4u), (const u32 *)from, p.bytes, y + 1u < rows_of(ti));
                HdDraw_cache(from, p.bytes);
            }
            for (j = 0; j < HD_HDR / 4u; ++j)
                r[j] = 0;
            headers(d, stage, i - stage->window + 1u, r + HD_HDR / 4u);
            if (!headers_fit(r + HD_HDR / 4u))
                ++*lane_word(d, lane->index);
        }
        n = a < z ? HdDraw_tiles(d->picture.source, lane->index, ti, tile) : 0;
        if (n > TILES_MOST)
            n = 0, ++*lane_word(d, lane->index);
        for (i = a, j = 0; j < n; ++j) {
            u32 tj = (tile[j].x + 14u) / 28u, g = tj / 8u;
            while (i + 1u < z && d->window[2 * i + 1] + 1u < g)
                ++i;
            if (i >= z || g - d->window[2 * i + 1] > 1u || tile[j].rows != rows_of(ti) ||
                !put_tile((u32 *)record_of(d, set, i - stage->window + 1u), &tile[j], g - d->window[2 * i + 1], tj % 8u)) {
                ++*lane_word(d, lane->index);
                break;
            }
        }
        for (i = a; i < z; ++i)
            HdDraw_cache(record_of(d, set, i - stage->window + 1u), HD_REC_BYTES);
    }
}
FM_ROW_WORK(prepare_rows);

enum { FORGET, PUT_BACK, CHANGE, COMPARE };

/* The windows of a tile row after a job. */
static void windows_rows(const void *job, u32 first, u32 last, const struct FM_RowLane *lane, u32 what)
{
    const struct shared *s = job;
    struct HdDraw *d = s->d;
    for (; first < last && FM_RowLane_live(lane); ++first) {
        u32 ti = s->stage.first + first, i, j, y;
        for (i = d->row[ti]; i < d->row[ti + 1]; ++i) {
            struct place p = place_of(d->window + 2 * i, 0);
            unsigned char *at = (unsigned char *)d->picture.at + p.y * HD_PITCH + p.byte;
            u32 *copy = what == FORGET ? 0 : (u32 *)copy_of(d, s->stage.set, i - s->stage.window);
            for (y = 0; y < rows_of(ti); ++y, at += HD_PITCH) {
                u32 *q = (u32 *)at;
                if (what != COMPARE)
                    HdDraw_cache(at, p.bytes);          /* what the DSP wrote is in memory only */
                if (what == FORGET)
                    continue;
                for (j = 0; j < p.bytes / 4u; ++j) {
                    u32 v = q[j], x = v ^ copy[j];
                    if (what == COMPARE) {
                        if (x)
                            *lane_word(d, lane->index) += !!(x & 255u) + !!(x >> 8 & 255u) + !!(x >> 16 & 255u) + !!(x >> 24);
                        continue;
                    }
                    q[j] = copy[j];
                    if (what == CHANGE)
                        copy[j] = v;
                }
                HdDraw_cache(at, p.bytes);
                copy += ROW / 4u;
            }
        }
    }
}
static void forget_rows(const void *job, u32 a, u32 z, const struct FM_RowLane *l) { windows_rows(job, a, z, l, FORGET); }
static void back_rows(const void *job, u32 a, u32 z, const struct FM_RowLane *l) { windows_rows(job, a, z, l, PUT_BACK); }
static void change_rows(const void *job, u32 a, u32 z, const struct FM_RowLane *l) { windows_rows(job, a, z, l, CHANGE); }
static void compare_rows(const void *job, u32 a, u32 z, const struct FM_RowLane *l) { windows_rows(job, a, z, l, COMPARE); }
FM_ROW_WORK(forget_rows);
FM_ROW_WORK(back_rows);
FM_ROW_WORK(change_rows);
FM_ROW_WORK(compare_rows);

/* ---- Tables that hang on the setting ---- */

static void pair(u32 *o, u32 a, u32 b)
{
    u32 i, w = (a & 0xFFFFu) | b << 16;
    for (i = 0; i < 16u; ++i)
        o[i] = w;
}

static int index_of(int v)                       /* v = two linear lights together, minus 65536 */
{
    int a = v >> 4, b = v >> 6;
    a = a < HD_LOW4 ? HD_LOW4 : a > HD_LOW4 + HD_CLAMP4 ? HD_LOW4 + HD_CLAMP4 : a;
    b = b < HD_LOW6 ? HD_LOW6 : b > HD_LOW6 + HD_CLAMP6 ? HD_LOW6 + HD_CLAMP6 : b;
    return a + b + (v >> 8) - HD_S0;
}

static void setting_tables(const struct HdDraw *d)
{
    unsigned char *t = d->room[0].at;
    const unsigned short *lin = d->picture.linear;
    u32 *lights = (u32 *)(t + HD_T_LIN), *codes = (u32 *)(t + HD_T_ENC), i, v, start = 0, code = 0, low = 0, even = 0;
    int c, last = index_of(-65536), filled = 0;
    for (i = 0; i < sizeof hd_const / 4u; ++i)
        ((u32 *)(t + HD_T_CONST))[i] = hd_const[i];
    for (; i < HD_T_LIN / 4u; ++i)
        ((u32 *)(t + HD_T_CONST))[i] = 0;
    for (c = -2; c < 258; c += 2) {
        int a = c < 0 ? 0 : c > 255 ? 255 : c, b = c + 1 < 0 ? 0 : c + 1 > 255 ? 255 : c + 1;
        pair(lights + 8 * (c + 2), lin[2 * a] - 32768u, lin[2 * b] - 32768u);
    }
    /* A run of sums with one index holds at most one step of the code: 256 x the upper code - where it starts. */
    for (v = 0; v <= 131072u; v += 16u) {
        int s = v < 131072u ? index_of((int)v - 65536) : HD_S0;
        u32 value;
        if (v < 131072u && s == last)
            continue;
        for (; code < 255u && lin[2 * code + 1] <= v - 1u; ++code) {}      /* the code of the run's last sum */
        value = 256u * code - (code != low ? lin[2 * code - 1] : start);
        for (; filled < last; ++filled) {                                  /* an index nobody has */
            if (filled & 1) pair(codes + 8 * (filled - 1), even, 0);
            else even = 0;
        }
        if (filled & 1) pair(codes + 8 * (filled - 1), even, value);
        else even = value;
        ++filled;
        last = s;
        start = v;
        for (; code < 255u && lin[2 * code + 1] <= v; ++code) {}           /* of the next run's first */
        low = code;
    }
    for (; filled < (int)HD_ENC_N; ++filled) {
        if (filled & 1) pair(codes + 8 * (filled - 1), even, 0);
        even = 0;
    }
    for (i = HD_T_ENC + HD_ENC_N * 32u; i < HD_T_FX; i += 4u)
        *(u32 *)(t + i) = 0;
    HdDraw_cache(t, HD_T_FX);
}

/* ---- The plan ---- */

/* Which groups of 8 tiles a row of the light map reaches: a tile looks at the cells two to its left up to one to its right, so a
 * cell is seen by the tiles x - 1 to x + 2 (the first and the last cell also stand for those outside: the same groups). */
static u32 lit_groups(const unsigned short *row)
{
    u32 x, lit = 0;
    for (x = 0; x < HD_COLUMNS; ++x)
        if (row[x] & 255u)
            lit |= 1u << (x ? x - 1u : 0u) / 8u | 1u << smaller(x + 2u, HD_COLUMNS) / 8u;
    return lit;
}

static int plan_windows(struct HdDraw *d)
{
    u32 ti, i, n = 0, row[4];                               /* the light's rows ti - 2 .. ti + 1, held at the edges */
    row[1] = row[2] = lit_groups(d->picture.light);
    row[0] = row[1];
    row[3] = lit_groups(d->picture.light + HD_COLUMNS);
    for (ti = 0; ti < HD_TILE_ROWS; ++ti) {
        u32 lit = row[0] | row[1] | row[2] | row[3], g;
        d->row[ti] = (unsigned short)n;
        for (g = 0; g < GROUPS; ++g)
            if (lit >> g & 1u) {
                if (n >= WINDOWS_MOST)
                    return 0;
                d->window[2 * n] = (unsigned char)ti;
                d->window[2 * n + 1] = (unsigned char)g;
                ++n;
                ++g;
            }
        for (i = 0; i < 3u; ++i)
            row[i] = row[i + 1u];
        if (ti + 2u < HD_ROWS)
            row[3] = lit_groups(d->picture.light + (ti + 2u) * HD_COLUMNS);
    }
    d->row[HD_TILE_ROWS] = (unsigned short)n;
    d->windows = n;
    return 1;
}

/* Windows a set can hold; lays the first room out for it.  Only a photo that is compared has copies. */
static u32 lay_out(struct HdDraw *d, u32 sets, u32 want)
{
    u32 cap, k, fixed = PLAN_BYTES + HD_LANES * LANE_BYTES;
    for (cap = want; cap; --cap) {
        u32 records = sets * (cap + 2u) * HD_REC_BYTES, at = HD_T_REC + records + fixed, places = 0;
        if (at > d->room[0].bytes || HD_T_REC + records > HD_T_LAST)
            continue;
        for (k = 0; k < d->rooms; ++k)
            places += d->places[k] = d->checking ? (d->room[k].bytes - (k ? 0u : at)) / COPY : 0u;
        if (d->checking && places < sets * cap)
            continue;
        d->records[0] = HD_T_REC;
        d->records[1] = HD_T_REC + (cap + 2u) * HD_REC_BYTES;
        d->copies = at;
        d->sets = sets;
        d->most = cap;
        return cap;
    }
    return 0;
}

/* The stage that starts at tile row `first`: as many whole tile rows as a set holds. */
static struct HdDraw_stage stage_from(const struct HdDraw *d, u32 first, u32 set)
{
    struct HdDraw_stage s = {first, first, d->row[first], 0, set};
    for (; s.end < HD_TILE_ROWS && d->row[s.end + 1u] - s.window <= d->most; ++s.end) {}
    s.windows = d->row[s.end] - s.window;
    return s;
}

/* The setting's tables into the block. 0 = a lane is lost. */
static int put_tables(struct HdDraw *d)
{
    static const struct HdDraw_stage out = {0, 0, 0, 0, 0}, in = {0, 0, 0, 0, 1};
    u32 i, same = kept_of.made;
    for (i = 0; i < 512u; ++i)
        same &= kept_of.linear[i] == d->picture.linear[i];
    if (same) {
        if (!share(d, part_rows, &out, PARTS))
            return 0;
        if (!lanes_say(d))
            return 1;
        lanes_clear(d);                                     /* not what was put there: made again */
    }
    kept_of.made = 0;
    setting_tables(d);
    if (!share(d, tables_rows, &out, GROUPS + 1u + HD_TILE_ROWS) || !share(d, part_rows, &in, PARTS))
        return 0;
    for (i = 0; i < 512u; ++i)
        kept_of.linear[i] = d->picture.linear[i];
    kept_of.made = 1;
    return 1;
}

static int prepare(struct HdDraw *d, const struct HdDraw_stage *s)
{
    u32 ends[2] = {0, s->windows + 1u}, k, t = HdDraw_clock(), changed;
    int done = share(d, prepare_rows, s, s->end - s->first);
    changed = lanes_changed(d);
    d->life->outside += changed;
    d->changed |= changed;                                  /* by a job before this one: there is no copy of those bytes */
    done = done && !changed && !lanes_say(d);
    lanes_clear(d);
    d->copy_us += HdDraw_clock() - t;
    if (!done)
        return 0;
    for (k = 0; k < 2u; ++k) {
        u32 *r = (u32 *)record_of(d, s->set, ends[k]), i;
        for (i = 0; i < HD_HDR / 4u; ++i)
            r[i] = 0;
        headers(d, s, ends[k], r + HD_HDR / 4u);
        if (!headers_fit(r + HD_HDR / 4u))
            return 0;
        HdDraw_cache(r, HD_REC_BYTES);
    }
    return 1;
}

/* What the DMA queue has counted at the end of a complete job, and which of its 16 cells holds the last row that was stored. */
static struct HdDraw_expect expect_of(const struct HdDraw *d, const struct HdDraw_stage *s)
{
    struct HdDraw_expect e = {2u + 8u * (s->windows + 2u), 0, 0, 100u + s->windows / 5u};     /* four times the calculated 48 us a window */
    u32 cells = 2u + HD_FIRST_LOADS + 1u, i, half, n, h[32];
    for (i = 0; i < s->windows + 2u; ++i) {
        headers(d, s, i, h);
        for (half = 0; half < 2u; ++half) {
            const u32 *q = h + 16u * half;
            n = smaller(q[4], HD_GROUP_OUT);
            if (q[4]) {
                e.cell = cells + (q[4] > n ? q[4] + 1u : n) - 1u;
                e.address = d->picture.bus + (q[0] + q[4] - 1u) * HD_PITCH + q[1];
            }
            cells += q[4] + q[9] + 4u;
            if (half && i <= s->windows)
                cells += q[13] ? 3u : 1u;
        }
    }
    e.cell &= 15u;
    return e;
}

/* ---- The way through a photo ---- */

static int no(struct HdDraw *d, u32 why, int for_good)
{
    d->why = why;
    if (for_good && !d->life->off)
        d->life->off = why;
    return 0;
}

static int unprepared(struct HdDraw *d) { return no(d, d->lost ? HD_CREW : d->changed ? HD_OUTSIDE : HD_RECORD, !d->lost && d->changed); }

static int apart(u32 a, u32 n, u32 b, u32 m) { return a + n <= b || b + m <= a; }

/* The rooms begin on a cache line.  The picture need not: its rows are 208 lines apart, so no line holds bytes of two rows but
 * for the unused end of one; Clarity's output begins 32 bytes into a line. */
static int inside(const void *at, u32 bus, u32 bytes, u32 line)
{
    return at && !(bus & (line - 1u)) && !((address)at & (line - 1u)) && bus >= LOW_END && bus < HIGH_END && bytes <= HIGH_END - bus;
}

int HdDraw_open(struct HdDraw *d, struct HdDraw_life *life, const struct FM_RowCrew *crew, const struct HdDraw_picture *p, const struct HdDraw_room *room, u32 rooms)
{
    static const struct HdDraw_stage whole = {0, 0, 0, 0, 0};
    u32 i, k, t = HdDraw_clock();
    int done;
    if (d->lost) {                                          /* a lane of an earlier photo may still read the rest */
        d->from = d->from_tile = d->unproven = d->ready = 0;
        return no(d, HD_CREW, 0);
    }
    d->life = life;
    d->crew = crew;
    d->picture = *p;
    d->from = d->from_tile = d->unproven = d->ready = d->windows = d->now.end = d->next.end = d->sets = d->tables_us = d->copy_us = d->after_us = d->changed = 0;
    d->why = HD_FINE;
    if (life->off)
        return no(d, HD_OFF, 0);
    if (p->width != HD_WIDTH || p->height != HD_HEIGHT || p->pitch != HD_PITCH)
        return no(d, HD_SHAPE, 0);
    if (!inside(p->at, p->bus, PICTURE_BYTES, 32u) || !p->light || !p->linear || !rooms || rooms > HD_ROOMS)
        return no(d, HD_PLACE, 0);
    d->rooms = rooms;
    for (i = 0; i < rooms; ++i) {
        d->room[i] = room[i];
        if (!inside(room[i].at, room[i].bus, room[i].bytes, 64u) || !apart(room[i].bus, room[i].bytes, p->bus, PICTURE_BYTES))
            return no(d, HD_PLACE, 0);
        for (k = 0; k < i; ++k)
            if (!apart(room[i].bus, room[i].bytes, room[k].bus, room[k].bytes))
                return no(d, HD_PLACE, 0);
    }
    if (room[0].bytes < HD_T_BYTES)      /* (the DSP refuses a block T that could end behind 0x40000000) */
        return no(d, HD_ROOM, 0);
    d->window = (unsigned char *)room[0].at + HD_T_REC;      /* for the plan; it moves when the number of records is known */
    if (!plan_windows(d))
        return no(d, HD_LIGHT, 0);
    if (!d->windows) {
        d->from = HD_TILE_ROWS;
        return 0;
    }
    /* The first photos are compared, all but the last of them a set at a time; and the first one with two sets is. */
    d->checking = life->checked < HD_CHECKED_PHOTOS || (d->windows > HD_JOB_WINDOWS && !life->ahead);
    if (!d->checking) {                                     /* one job, or two halves: a stage ends with a tile row, at most 13 windows early */
        u32 two = d->windows > HD_JOB_WINDOWS, most = two ? smaller(HD_JOB_WINDOWS, d->windows / 2u + GROUPS / 2u) : d->windows;
        if (lay_out(d, 1u + two, most) < most)
            return no(d, HD_ROOM, 0);
    } else if (lay_out(d, 1, d->windows) < d->windows) {
        if ((life->checked + 1u < HD_CHECKED_PHOTOS || lay_out(d, 2, d->windows) < GROUPS / 2u) && lay_out(d, 1, d->windows) < GROUPS / 2u)
            return no(d, HD_ROOM, 0);
    }
    {
        unsigned char *plan = (unsigned char *)room[0].at + HD_T_REC + d->sets * (d->most + 2u) * HD_REC_BYTES;
        for (i = 2 * d->windows; i; --i)                    /* upward by more than its own length or not: from the end */
            plan[i - 1u] = d->window[i - 1u];
        d->window = plan;
        d->sums = (u32 *)(plan + 4224u);
        d->lanes = plan + PLAN_BYTES;
    }
    lanes_clear(d);
    done = put_tables(d) && (!d->checking || share(d, sum_rows, &whole, (HD_TILE_ROWS + 3u) / 4u));
    d->tables_us = HdDraw_clock() - t;
    if (!done)
        return no(d, HD_CREW, 0);
    d->now = stage_from(d, 0, 0);
    d->ready = prepare(d, &d->now);
    if (!d->ready)
        return unprepared(d);
    ++life->photos;
    return 1;
}

/* The copy goes back; the four cores have the picture from this stage on. */
static int undo(struct HdDraw *d, const struct HdDraw_stage *s, u32 why)
{
    ++d->life->undone;
    if (!share(d, back_rows, s, s->end - s->first))
        alone(d, back_rows, s, s->end - s->first);
    d->from = s->first;
    return no(d, why, 1);
}

/* The number of the message behind the last row of window k of a stage.  Message 1 is the curve's, 2 the tables' and the leading
 * record's, then eight a record: four groups of transfers for each half.  Window k leaves during the second half of record k + 1
 * (its upper 14 rows) and the first half of record k + 2 (the others), each time in groups 1 (11 rows) and 2 (the rest). */
#define FIRST_OF(k) (15u + 8u * (k))
static u32 last_of(u32 k, u32 rows) { return FIRST_OF(k) + (rows > HD_GROUP_OUT) + (rows > 14u ? 4u : 0u); }

/* A job without copies ended late or short.  The program queues a group only when the message of the group before has come, and
 * a job that gives up sends one message more, behind a group that may not be whole.  So with m as the last message
 *   groups up to m - 1 are stored, groups from m + 2 on were never begun, and m and m + 1 can't be told.
 * These two reach into one window at most (the groups with rows of two windows are three apart).  It stays as it is, what is in
 * front of it is drawn, and what comes behind it the four cores can draw.  A number that can't be right proves nothing: then
 * nobody draws on, for nothing may be drawn twice. */
static int cut_off(struct HdDraw *d, const struct HdDraw_stage *s, const struct HdDraw_expect *e, u32 why)
{
    u32 m = HdDraw_messages(), k = 0, next;
    if (m > e->messages || (why == HD_SHORT && m == e->messages)) {
        ++d->life->torn;
        d->unproven = 1;
        d->from = HD_TILE_ROWS;
        return no(d, why, 1);
    }
    while (k < s->windows && last_of(k, rows_of(d->window[2 * (s->window + k)])) < m)
        ++k;
    next = s->window + k;
    if (k < s->windows && FIRST_OF(k) < m + 2u) {
        ++d->life->torn;
        ++next;
    }
    d->from = HD_TILE_ROWS;
    if (next < d->windows) {
        d->from = d->window[2 * next];
        d->from_tile = next > d->row[d->from] ? 8u * d->window[2 * next + 1] : 0u;
    }
    return no(d, why, 1);
}

/* One of the first photos: the four cores draw the stage again from the copy, and theirs is what stays. */
static int check(struct HdDraw *d, const struct HdDraw_stage *s)
{
    struct HdDraw_stage sums;
    u32 bad;
    alone(d, change_rows, s, s->end - s->first);            /* not by the crew: half done, nobody would know which row is where */
    if (!HdDraw_arm(d->picture.source, s->first, s->end)) {
        d->lost = 1;                                    /* it is the same crew */
        alone(d, back_rows, s, s->end - s->first);      /* the DSP's drawing, complete, if unconfirmed */
        d->from = s->end;
        return no(d, HD_NO_CHECK, 1);
    }
    d->from = s->end;
    if (!share(d, compare_rows, s, s->end - s->first)) {
        lanes_clear(d);
        alone(d, compare_rows, s, s->end - s->first);
    }
    bad = lanes_say(d);
    lanes_clear(d);
    d->life->differ += bad;
    if (bad)
        return no(d, HD_DIFFERENT, 1);
    sums = *s;
    sums.set = SUMS_CONFIRM;                                /* what these rows hold from now on: close looks again */
    if (!share(d, sum_rows, &sums, (HD_TILE_ROWS + 3u) / 4u)) {
        lanes_clear(d);
        alone(d, sum_rows, &sums, (HD_TILE_ROWS + 3u) / 4u);
    }
    if (!lanes_changed(d))
        return 1;
    d->life->outside += lanes_changed(d);                   /* beside this stage's windows */
    lanes_clear(d);
    return no(d, HD_OUTSIDE, 1);
}

static int close(struct HdDraw *d)
{
    static const struct HdDraw_stage again = {0, 0, 0, 0, SUMS_LAST};
    if (!d->checking)
        return 0;
    if (!share(d, sum_rows, &again, (HD_TILE_ROWS + 3u) / 4u)) {
        lanes_clear(d);
        alone(d, sum_rows, &again, (HD_TILE_ROWS + 3u) / 4u);
    }
    d->life->outside += lanes_changed(d);
    if (lanes_changed(d))
        return no(d, HD_OUTSIDE, 1);
    ++d->life->checked;
    if (d->sets == 2u)
        d->life->ahead = 1;
    return 0;
}

int HdDraw_step(struct HdDraw *d)
{
    struct HdDraw_stage s = d->now;
    struct HdDraw_expect e;
    u32 mailbox[5], next_ready = 0, more, t;
    int r;
    if (!d->ready || d->life->off)
        return 0;
    d->ready = 0;
    e = expect_of(d, &s);
    mailbox[0] = d->picture.bus;
    mailbox[1] = d->room[0].bus;
    mailbox[2] = HD_CURVE;
    mailbox[3] = d->picture.bus + d->records[s.set];
    mailbox[4] = HD_PITCH | (s.windows + 1u) << 16;
    r = HdDraw_start(mailbox);
    if (r)                                                  /* nothing ran: the picture is as it was, from s.first on */
        return no(d, r == HD_BUSY ? HD_BUSY : HD_START, r != HD_BUSY);
    ++d->life->stages;
    more = d->row[HD_TILE_ROWS] > s.window + s.windows;
    if (more && d->sets == 2u) {                            /* the cores prepare it meanwhile, other tile rows and the other set */
        d->next = stage_from(d, s.end, !s.set);
        next_ready = (u32)prepare(d, &d->next);
    }
    r = HdDraw_finish(&e);
    if (r && d->checking)
        return undo(d, &s, (u32)r);
    t = HdDraw_clock();
    if (!share(d, forget_rows, &s, s.end - s.first))
        alone(d, forget_rows, &s, s.end - s.first);
    d->after_us += HdDraw_clock() - t;
    if (r)
        return cut_off(d, &s, &e, (u32)r);
    d->from = s.end;
    if (d->checking && !check(d, &s))
        return 0;
    if (!more) {
        d->from = HD_TILE_ROWS;
        return close(d);
    }
    if (d->sets == 2u) {
        if (!next_ready)
            return unprepared(d);
        d->now = d->next;
        d->next.end = 0;
    } else {
        d->now = stage_from(d, s.end, 0);
        if (!prepare(d, &d->now))
            return unprepared(d);
    }
    d->ready = 1;
    return 1;
}

u32 HdDraw_used(const struct HdDraw *d, u32 room)
{
    u32 k, n, left = d->sets * d->most;
    if (!d->sets)
        return d->room[room].bytes;
    for (k = 0; k < room; ++k)
        left -= smaller(left, d->places[k]);
    n = smaller(left, d->places[room]) * COPY;
    return room ? n : d->copies + n;
}

void HdDraw_abandon(struct HdDraw *d) { d->ready = 0; }
