/* Which AF square to follow, for AF-C with an area of many squares and no detected subject: see subject_hold.h.
 * Distances are lens steps, larger = nearer; a "step scale" is the frame's own unit of them. Versions (v36) name the camera logs a rule comes from. */
#include "subject_hold.h"

typedef uint8_t  u8;
typedef uint16_t u16;
typedef int16_t  s16;
typedef uint32_t u32;
typedef int32_t  s32;
typedef int64_t  s64;

#define NONE       0xffu
#define GAP_MS     700u
#define HOME       12u
#define FAST       3072                  /* 1/256 squares per second: 12 squares per second */
#define WAIT_MS    1000u
#define PATIENCE   2u                    /* records */
#define CREEP      4                     /* step scales its distance may change while the camera turns */
#define WHOLLY     2                     /* closer than this: the square is wholly on the subject; else one beside it may be */
#define RETURN_MS  800u                  /* a Sony A7 V waits about as long for a subject that left its zone */
#define LEAD_MS    80                    /* record to screen, not measured */
#define HELD FM_SUBJECT_HOLD_REMEMBERED
#define LOST (-0x8000)
#define CLOSE FM_SUBJECT_HOLD_CLOSE

enum { A_STOCK, A_START, A_KEEP, A_HOLD, A_SWITCH, A_BLIND };

static u32 pitch_of(const struct FM_SubjectHold *h, u32 place) { return h->pitch[place != 0u]; } /* 1/1000 half cells: low 16 bits across, high down */
static s32 shift_of(u32 place, u32 down) { return place & CLOSE ? (s32)(place >> (down ? 4u : 0u) & 15u) - 8 : 0; }
static s32 tgt(const struct FM_SubjectHoldFrame *f, u32 a) { return f->distance[a]; }
static int usable(const struct FM_SubjectHoldFrame *f, u32 a) { return a < 0x75u && f->usable[a]; }
static s32 mag(s32 v) { return v < 0 ? -v : v; }
static s32 lim(s32 v, s32 m) { return v > m ? m : v < -m ? -m : v; }


/* how many squares apart; squares are numbered row by row */
static s32 apart(u32 a, u32 b, u32 cols)
{
    const s32 x = mag((s32)(a % cols) - (s32)(b % cols)), y = mag((s32)(a / cols) - (s32)(b / cols));
    return x > y ? x : y;
}

/* Among the squares within gate of the distance want and within reach of the square from: the closest one in place and
 * distance. near counts all within gate. */
static u32 best(const struct FM_SubjectHoldFrame *f, u32 n, s32 want, s32 gate, s32 scale, u32 cols, u32 from, s32 reach, u32 *near)
{
    u32 pick = NONE;
    s32 top = 0x7fffffff;
    *near = 0;
    for (u32 i = 0; i < n; ++i) {
        const u32 a = f->order[i];
        if (!usable(f, a) || mag(tgt(f, a) - want) > gate)
            continue;
        ++*near;
        const s32 off = apart(a, from, cols), v = 4 * scale * off + mag(tgt(f, a) - want);
        if (off <= reach && v < top) {
            top = v;
            pick = a;
        }
    }
    return pick;
}

/* Something in front: most measured squares at and around the place are nearer than want + gate. */
static u32 in_front(const struct FM_SubjectHoldFrame *f, u32 n, s32 want, s32 gate, u32 cols, u32 from)
{
    u32 all = 0, nearer = 0, pick = NONE;
    for (u32 i = 0; i < n; ++i) {
        const u32 a = f->order[i];
        if (!usable(f, a) || apart(a, from, cols) > 1)
            continue;
        ++all;
        if (tgt(f, a) > want + gate) {
            ++nearer;
            if (pick == NONE || apart(a, from, cols) < apart(pick, from, cols))
                pick = a;
        }
    }
    return nearer >= 2u && 2u * nearer > all ? pick : NONE;
}

/* 0 in the middle of the box .. 100 in its outermost column or row */
static s32 out_of(u32 a, u32 cols, u32 rows)
{
    const s32 mc = (s32)(cols / 2u), mr = (s32)(rows / 2u);
    const s32 x = mc ? 100 * mag((s32)(a % cols) - mc) / mc : 0, y = mr ? 100 * mag((s32)(a / cols) - mr) / mr : 0;
    return x > y ? x : y;
}
#define EDGE 75
#define SAME 30
#define FRONT 40
#define AWAY 40

/* How strong each square's reading is: how many of its 48 samples agree on the distance. In the logs v13 to v18 a reading of 1 to 15
 * is near its neighbors' in 43 % of the cases, of 24 and more in 80 %. */
#define FIRM 12u                        /* first() uses weaker ones only when it has no others */
#define STAND_OUT 24u                   /* a square with no other at its distance counts from here, if it is 1.5 times as strong */
#define STAND_BY 15u                    /* as those around it */
#define STRONG_BONUS 40                 /* points for 40 and more samples */


static void read_strength(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, u32 n)
{
    u32 same = 0, all = 0;
    for (u32 a = 0; a < n && a < 117u; ++a) {
        h->strength[a] = f->strength[a];
        if (usable(f, a)) {
            ++all;
            same += mag(f->sampled[a] - tgt(f, a)) <= 16;
        }
    }
    h->strength_known = all && 4u * same >= 3u * all; /* else the samples are of another frame */
}

/* The parts of a square (FM_SubjectHoldFrame.part): 8 strips, the first at the top; each is the middle of its six readings if at least three
 * are there. The square's own distance is that of most readings, so a thing in two or three strips is not in it. */
#define STEP_FULL 8                     /* step scales nearer than around it: fully in front */
#define SOLID_FOR 1u                    /* records before in which a single such square had the same distance */
#define RUN 2u                          /* strips one below the other that must agree */
#define STRIPS_MARGIN 10                /* points */


static void read_strips(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, u32 n, s32 unit, u32 fresh)
{
    h->strips_known = h->strength_known;
    for (u32 a = 0; a < n && a < 117u; ++a) {
        s16 got[8][6];
        u8 cnt[8] = {0};
        for (u32 q = 0; h->strips_known && q < 8u; ++q)
            for (; cnt[q] < f->part_count[a][q] && cnt[q] < 6u; ++cnt[q]) { /* sorted */
                const s16 t = f->part[a][q][cnt[q]];
                u32 j = cnt[q];
                for (; j && got[q][j - 1u] > t; --j)
                    got[q][j] = got[q][j - 1u];
                got[q][j] = t;
            }
        for (u32 q = 0; q < 8u; ++q) /* the middle one or two; a wide spread is no reading */
            h->strip[a][q] = cnt[q] < 3u || got[q][cnt[q] - 1u - cnt[q] / 4u] - got[q][cnt[q] / 4u] > 5 * unit ? (s16)LOST
                          : (s16)((got[q][(cnt[q] - 1u) / 2u] + got[q][cnt[q] / 2u]) / 2);
        s32 top = LOST, sum = 0;
        u32 len = 0, top_len = 0;
        for (u32 q = 0; q <= 8u; ++q) {
            const s32 t = q < 8u ? h->strip[a][q] : LOST;
            if (len && (t == LOST || mag(t - h->strip[a][q - 1u]) > 3 * unit)) {
                if (len >= RUN && sum / (s32)len > top) {
                    top = sum / (s32)len;
                    top_len = len;
                }
                len = 0;
                sum = 0;
            }
            if (t != LOST) {
                ++len;
                sum += t;
            }
        }
        if (top != LOST && usable(f, a) && top - tgt(f, a) <= 4 * unit)
            top = LOST;
        h->near_for[a] = !fresh && top != LOST && h->near_at[a] != LOST && mag(top - h->near_at[a]) <= 3 * unit ? (u8)(h->near_for[a] < 9u ? h->near_for[a] + 1u : 9u) : 0u;
        h->near_at[a] = (s16)top;
        h->near_len[a] = (u8)top_len;
    }
}

/* the longest run of strips in square a at that distance, its mean; LOST = none */
static s32 run_at(struct FM_SubjectHold *h, u32 a, s32 want, s32 gate)
{
    s32 found = LOST, sum = 0;
    u32 len = 0, longest = RUN - 1u;
    for (u32 q = 0; h->strips_known && a < 117u && q <= 8u; ++q) {
        const s32 t = q < 8u ? h->strip[a][q] : LOST;
        if (t != LOST && mag(t - want) <= gate) {
            ++len;
            sum += t;
            continue;
        }
        if (len > longest) {
            longest = len;
            found = sum / (s32)len;
        }
        len = 0;
        sum = 0;
    }
    return found;
}

/* Its own distance is in two or more strips one below the other: a real thing, though it fills only a part and has few samples. */
static void find_solid(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, u32 n, s32 unit)
{
    for (u32 a = 0; a < n && a < 117u; ++a)
        h->solid[a] = usable(f, a) && run_at(h, a, tgt(f, a), 2 * unit) != LOST;
}
static int firm(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, u32 a) { return usable(f, a) && (h->weak_too || !h->strength_known || h->strength[a] >= FIRM || (a < 117u && h->solid[a])); }


static void steady(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, u32 n, s32 scale, u32 fresh)
{
    for (u32 a = 0; a < n && a < 117u; ++a) {
        if (fresh)
            h->same_for[a] = 0;
        if (!usable(f, a)) {
            if (fresh)
                h->same_at[a] = (s16)LOST;
            continue;
        }
        const s32 t = tgt(f, a);
        h->same_for[a] = h->same_at[a] != LOST && mag(t - h->same_at[a]) <= 3 * scale ? (u8)(h->same_for[a] < 9u ? h->same_for[a] + 1u : 9u) : 0u;
        h->same_at[a] = (s16)t;
    }
}

/* How far out the middle of the thing at square a is, 0..100 of half the box; a thing at the edge that reaches in is out
 * there. The thing: all squares up to 3 away at about its distance. A curved bottle differs by up to 30 step scales. */
static s32 thing_out(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, u32 n, s32 scale, u32 cols, u32 a, s32 cx, s32 cy, s32 mc, s32 mr)
{
    s32 sx = 0, sy = 0, have = 0;
    for (u32 i = 0; i < n; ++i) {
        const u32 b = f->order[i];
        if (!firm(h, f, b) || apart(a, b, cols) > 3 || mag(tgt(f, b) - tgt(f, a)) > SAME * scale)
            continue;
        sx += (s32)(b % cols) - cx;
        sy += (s32)(b / cols) - cy;
        ++have;
    }
    if (!have)
        return 100;
    const s32 x = mc ? 100 * mag(sx) / (mc * have) : 0, y = mr ? 100 * mag(sy) / (mr * have) : 0;
    return x > y ? x : y;
}

/* The first square: of the things in front of the background, the one closest to the middle. In front: nearer than the
 * background (a quarter of the squares is that far or farther) by 40 % of the way to the nearest; to be nearer still
 * does not help, else a thing at the edge wins. Only the inner part of the box counts (less than 60 % of the way out)
 * unless it has nothing to measure. Differences under 10 * scale steps hardly count: then the middle wins. Squares with
 * no neighbor at their distance are used only when there are no others, or when they repeat their distance and no square
 * around does (stray readings do not count): a small thing on a plain table. The square had is kept unless another one is
 * 2 points better. */
/* A table or a floor: from some row down to the lowest one the rows get nearer by about the same amount. What is only as near as the table there is
 * not in front of anything. lift[row] = how much nearer the table is there than at its far end; 0 = no such surface. A row's distance is the
 * middle one of its squares. */
#define LIFT_ROWS 3                     /* and more */

static void find_table(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, u32 n, s32 scale, u32 cols, u32 rows)
{
    s32 mid[13];
    for (u32 y = 0; y < 13u; ++y) {
        s32 v[13];
        u32 m = 0;
        h->lift[y] = 0;
        mid[y] = LOST;
        for (u32 x = 0; y < rows && x < cols && x < 13u && y * cols + x < n; ++x)
            if (firm(h, f, y * cols + x)) {
                const s32 t = tgt(f, y * cols + x);
                u32 q = m++;
                for (; q && v[q - 1u] > t; --q)
                    v[q] = v[q - 1u];
                v[q] = t;
            }
        if (m >= 3u && 3u * m >= cols) {
            u32 like = 0;               /* one surface, not things at several distances */
            for (u32 q = 0; q < m; ++q)
                like += mag(v[q] - v[m / 2u]) <= 3 * scale;
            if (2u * like >= m)
                mid[y] = v[m / 2u];
        }
    }
    for (s32 top = 0; top + LIFT_ROWS <= (s32)rows; ++top) { /* the longest one */
        s32 sy = 0, st = 0, syy = 0, syt = 0, c = 0;
        if (mid[top] == LOST)
            continue;
        for (s32 y = top; y < (s32)rows; ++y) {
            if (mid[y] == LOST)
                continue;
            ++c;
            sy += y - top;
            st += mid[y] - mid[top];
            syy += (y - top) * (y - top);
            syt += (y - top) * (mid[y] - mid[top]);
        }
        const s32 span = (s32)rows - top, div = c * syy - sy * sy;
        if (c < LIFT_ROWS || 4 * c < 3 * span || div <= 0)
            continue;
        const s32 slope = 256 * (c * syt - sy * st) / div, at0 = (256 * st - slope * sy) / c; /* 1/256 steps */
        if (slope < 256 * scale)
            continue;                   /* less than a step scale per row */
        u32 off = 0;
        for (s32 y = top; y < (s32)rows; ++y)
            off += mid[y] != LOST && mag(256 * (mid[y] - mid[top]) - at0 - slope * (y - top)) > 256 * 2 * scale;
        if (off)
            continue;
        for (s32 y = top; y < (s32)rows; ++y)
            h->lift[y] = slope * (y - top) / 256;
        break;
    }
}
static s32 above(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, u32 a, u32 cols) { return tgt(f, a) - (a / cols < 13u ? h->lift[a / cols] : 0); }

/* Looking through something, a gap in branches or a fence: the squares in the middle all measure something clearly farther away than what first()
 * chose, and that has company on both sides. Then what is in the middle is meant. A subject beside the middle has near squares on one side only: it
 * stays chosen, unless the shutter was pressed anew right after a press that took the same distance: that was not what was wanted.
 * What lies far behind is blurred while the lens is on the branches, so its squares count here though few of their samples agree (v43 log: up to
 * three presses for the building; 5 strong squares of 12, or the branch chosen lay in a corner of the middle). What stands in the very middle, or in
 * the middle column, is meant itself.
 * Returns the distance between the two, or LOST. */
#define APART_FROM 8                    /* step scales */
#define AGAIN_MS 1500u
#define LOOK_FOR 6u                     /* at most 5 records on the way to a glimpse */
static s32 through(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, u32 n, s32 scale, u32 cols, u32 rows, u32 pick)
{
    const s32 mc = (s32)(cols / 2u), mr = (s32)(rows / 2u);
    if (cols < 7u || rows < 7u || pick >= n || (mag((s32)(pick / cols) - mr) <= 2 && mag((s32)(pick % cols) - mc) <= (mag((s32)(pick / cols) - mr) <= 1 ? 1 : 0)))
        return LOST;
    s32 v[15];
    u32 m = 0;
    for (s32 y = mr - 2; y <= mr + 2; ++y)
        for (s32 x = mc - 1; x <= mc + 1; ++x) {
            const u32 a = (u32)(y * (s32)cols + x);
            if (!usable(f, a))
                continue;
            u32 q = m++;
            for (; q && v[q - 1u] > tgt(f, a); --q)
                v[q] = v[q - 1u];
            v[q] = tgt(f, a);
        }
    const u32 was = h->k.seen_through;     /* it was so in the record before: a little less will do */
    if (m < (was ? 5u : 6u))
        return LOST;
    const s32 near = tgt(f, pick), far = v[m / 2u], between = far + (near - far) / 2;
    if (near - far < APART_FROM * scale)
        return LOST;
    u32 behind = 0, side[2] = {0, 0};
    for (u32 q = 0; q < m; ++q)
        behind += v[q] < between;
    if (was ? 5u * behind < 3u * m : 10u * behind < 7u * m)
        return LOST;
    for (u32 a = 0; a < n; ++a) {
        const s32 x = (s32)(a % cols) - mc;
        if (mag(x) > 1 && firm(h, f, a) && mag(tgt(f, a) - near) <= 8 * scale)
            ++side[x > 0];
    }
    if ((side[0] >= (was ? 2u : 3u) && side[1] >= (was ? 2u : 3u)) || (h->k.again && mag(near - h->k.not_this) <= 8 * scale))
        return between;
    return LOST;
}

/* The lens is on something far, and what stands before it in the middle is so blurred that its squares measure nothing but a few stray readings, all
 * much nearer (v36 log: a tree before a building, 25 step scales and more). Returns where to look, or LOST: the middle one of those.
 * Pressed again within AGAIN_MS with the lens still on that far thing: it was not wanted (v44 log: up to seven presses for the tree). Then a few blank
 * squares will do, and if something nearer was held in the half-presses before (the last five things, none more than OTHER_MS after the last; the one
 * that the stray readings point to; without any, the one before this. v45 knew only one and lost the tree over a third thing), the lens looks there: the stray readings fall short by up to half. */
#define GLIMPSE  25                     /* step scales */
#define OTHER_MS 60000u
static u32 strays(const struct FM_SubjectHoldFrame *f, u32 cols, u32 rows, s32 from, s32 *v, u32 *blank) /* in the middle 3 x 5, nearer than from; sorted */
{
    const s32 mc = (s32)(cols / 2u), mr = (s32)(rows / 2u);
    u32 m = 0;
    *blank = 0;
    for (s32 y = mr - 2; y <= mr + 2; ++y)
        for (s32 x = mc - 1; x <= mc + 1; ++x) {
            const u32 a = (u32)(y * (s32)cols + x);
            if (!usable(f, a)) {
                ++*blank;
                continue;
            }
            const s32 t = tgt(f, a);
            if (t <= from)
                continue;
            u32 q = m++;
            for (; q && v[q - 1u] > t; --q)
                v[q] = v[q - 1u];
            v[q] = t;
        }
    return m;
}
/* That distance, and what is within a look of it, out of the list. */
static void forget(struct FM_SubjectHold *h, s32 at, s32 scale)
{
    u32 m = 0;
    for (u32 i = 0; i < h->k.helds; ++i)
        if (mag(h->k.held[i] - at) >= GLIMPSE * scale)
            h->k.held[m++] = h->k.held[i];
    h->k.helds = m;
}
static s32 glimpse(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, u32 n, s32 scale, u32 cols, u32 rows, u32 pick)
{
    if (cols < 7u || rows < 7u || pick >= n || h->k.place || mag(f->lens - tgt(f, pick)) > 8 * scale)
        return LOST;
    s32 v[15];
    u32 blank;
    const s32 at = tgt(f, pick);
    const u32 m = strays(f, cols, rows, at + APART_FROM * scale, v, &blank), again = h->k.again && mag(at - h->k.not_this) <= 8 * scale;
    if (again && m + blank >= 3u) {
        const s32 way = m ? v[(m - 1u) / 2u] - at : 0;
        s32 fit = LOST, off = 0;
        for (u32 i = 0; i < h->k.helds; ++i) {
            const s32 to = h->k.held[i] - at, d = mag(to - way * 5 / 4); /* the strays reach 0.8 of it, from 0.3 to 1.3 */
            if (to >= GLIMPSE * scale && (m ? 10 * way >= 3 * to && 10 * way <= 13 * to && (fit == LOST || d < off) : i == 1u)) {
                fit = h->k.held[i];
                off = d;
            }
        }
        if (fit != LOST)
            return fit;
    }
    if (m < (h->k.again ? 2u : 3u) || m + blank < (h->k.again ? 5u : 7u) || v[(m - 1u) / 2u] - at < GLIMPSE * scale)
        return LOST;
    return v[(m - 1u) / 2u];
}
/* There, and it is still only strays, farther on: once more. */
static s32 farther_on(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, s32 scale, u32 cols, u32 rows)
{
    s32 v[15];
    u32 blank;
    const u32 m = strays(f, cols, rows, h->k.look_at + APART_FROM * scale, v, &blank);
    return m >= 2u && v[(m - 1u) / 2u] - h->k.look_at >= GLIMPSE * scale ? v[(m - 1u) / 2u] : LOST;
}

static u32 choose(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, u32 n, s32 scale, u32 cols, u32 had, u32 around, u32 no_edge, s32 not_over);
static u32 first(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, u32 n, s32 scale, u32 cols, u32 had, u32 around, u32 no_edge)
{
    const u32 a = choose(h, f, n, scale, cols, had, around, no_edge, LOST);
    const s32 over = a != NONE && around == NONE && !no_edge && !h->k.place && !h->k.looks ? through(h, f, n, scale, cols, n / cols, a) : LOST;
    if (over == LOST) {
        h->k.seen_through = 0;
        return a;
    }
    const u32 b = choose(h, f, n, scale, cols, had, around, no_edge, over);
    h->k.seen_through = b != NONE;
    return b != NONE ? b : a;
}

/* not_over: nothing nearer than that (LOST = no limit) */
static u32 choose(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, u32 n, s32 scale, u32 cols, u32 had, u32 around, u32 no_edge, s32 not_over)
{
    /* after a loss "the middle" is the last place (around) */
    const u32 rows = f->rows ? f->rows : 1u, mc = cols / 2u, mr = rows / 2u, middle = around != NONE ? around : mr * cols + mc;
    const s32 cx = (s32)(middle % cols), cy = (s32)(middle / cols);
    u8 with[0x75], agree[0x75];
    u32 m = 0, pick = NONE, firms = 0;
    h->weak_too = 0;
    for (u32 i = 0; i < n; ++i) {
        const u32 a = f->order[i];
        firms += firm(h, f, a) && out_of(a, cols, rows) < 60;
    }
    h->weak_too = !firms;
    s32 hi = -0x8000, back = 0, top = -0x7fffffff;
    find_table(h, f, n, scale, cols, rows);

    for (u32 i = 0; i < n; ++i) {
        const u32 a = f->order[i];
        if (a >= 0x75u)
            continue;
        u32 around_it = 0, once = 0, known = 0;    /* squares that repeat their distance, this one too; that do not */
        agree[a] = 0;
        if (no_edge && (out_of(a, cols, rows) >= EDGE || (out_of(a, cols, rows) >= AWAY && mag(tgt(f, a) - h->k.left_target) <= 8 * scale)))
            continue; /* not what the lock just let go */
        for (u32 j = 0; firm(h, f, a) && j < n; ++j) {
            const u32 b = f->order[j];
            if (!firm(h, f, b) || apart(a, b, cols) > 1)
                continue;
            around_it += h->same_for[b < 117u ? b : 0u] ? 1u : 0u;
            once += b != a && !h->same_for[b < 117u ? b : 0u];
            const u32 like = mag(tgt(f, b) - tgt(f, a)) <= 3 * scale;
            agree[a] += like;
            known += b != a && like && h->same_for[b < 117u ? b : 0u];
        }
        if (agree[a] == 2u && known && around_it == 1u && once == 0u && a < 117u && !h->same_for[a] && h->k.picks != 1u)
            agree[a] = 1;               /* a stray reading next to a square that repeats its distance: that one, not this */
        if (around_it == 1u && a < 117u && h->same_for[a] >= (once ? 2u : 1u)) /* only itself */
            agree[a] = 2;
        if (agree[a] == 1u && a < 117u && h->solid[a] && h->same_for[a] >= SOLID_FOR)
            agree[a] = 2;
        if (agree[a] == 1u && h->strength_known && a < 117u && h->same_for[a] && h->strength[a] >= STAND_OUT) {
            u32 rest = 0, cnt = 0;      /* much more to see than all around it: a small thing on something faint */
            for (u32 j = 0; j < n; ++j) {
                const u32 b = f->order[j];
                if (b < 117u && b != a && apart(a, b, cols) <= 1 && usable(f, b)) {
                    rest += h->strength[b];
                    ++cnt;
                }
            }
            if (!cnt || STAND_BY * rest <= 10u * cnt * h->strength[a])
                agree[a] = 2;
        }
    }
    /* the inner part with a neighbor, without, then all with, without; in a box of 3 the inner part is one square */
    const u32 small = cols < 5u || rows < 5u;
    for (u32 pass = 0; pass < 4u && !m; ++pass) {
        const u32 wide = small ? pass & 1u : pass >> 1, alone = small ? pass >> 1 : pass & 1u;
        for (u32 i = 0; i < n; ++i) {
            const u32 a = f->order[i];
            if (a >= 0x75u || agree[a] < (alone ? 1u : 2u) || (not_over != LOST && tgt(f, a) > not_over))
                continue;
            const s32 x = mc ? 100 * mag((s32)(a % cols) - cx) / (s32)mc : 0, y = mr ? 100 * mag((s32)(a / cols) - cy) / (s32)mr : 0;
            if (wide || (x < 60 && y < 60))
                with[m++] = (u8)a;
        }
    }
    for (u32 i = 0; i < m; ++i) { /* nearest, and background */
        const s32 t = above(h, f, with[i], cols);
        u32 below = 0, same = 0;
        for (u32 j = 0; j < m; ++j) {
            below += above(h, f, with[j], cols) < t;
            same += above(h, f, with[j], cols) == t;
        }
        if (t > hi)
            hi = t;
        if (below <= m / 4u && below + same > m / 4u)
            back = t;
    }
    const s32 range = hi - back > 10 * scale ? hi - back : 10 * scale;
    h->f_back = back;
    h->f_range = range;
    for (u32 i = 0; i < m; ++i) {
        const u32 a = with[i];
        const s32 over = above(h, f, a, cols) - back;
        const s32 x = mc ? 100 * mag((s32)(a % cols) - cx) / (s32)mc : 0, y = mr ? 100 * mag((s32)(a / cols) - cy) / (s32)mr : 0;
        const s32 o = x > y ? x : y, whole = thing_out(h, f, n, scale, cols, a, cx, cy, (s32)mc, (s32)mr);
        const s32 front = over <= 0 ? 0 : 100 * over >= FRONT * range ? 100 : 100 * 100 * over / (FRONT * range);
        const s32 v = 16 * (front - (whole > o ? whole : o)) + agree[a] - apart(a, middle, cols) + (a == had ? 16 * 2 : 0) +
                      (h->strength_known && a < 117u ? 16 * STRONG_BONUS * (s32)(h->strength[a] < 40u ? h->strength[a] : 40u) / 40 : 0);
        if (v > top) {
            top = v;
            pick = a;
        }
    }
    h->f_top = top;
    return pick;
}

/* A thing that fills only some strips of its square, judged like first() does; it has to be clearly better than the square found
 * there, and be seen twice. The inner part of the box only. */
static u32 first_strips(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, u32 n, u32 cols, u32 had, s32 unit)
{
    const u32 mc = cols / 2u, mr = n / cols / 2u;
    s32 top = h->f_top + 16 * STRIPS_MARGIN;
    u32 pick = NONE;
    for (u32 a = 0; a < n && a < 117u; ++a) {
        if (h->near_at[a] == LOST || !h->near_for[a])
            continue;
        const s32 x = mc ? 100 * mag((s32)(a % cols) - (s32)mc) / (s32)mc : 0, y = mr ? 100 * mag((s32)(a / cols) - (s32)mr) / (s32)mr : 0;
        const s32 o = x > y ? x : y, over = h->near_at[a] - h->f_back;
        if (o >= 60)
            continue;
        /* In front of what is around it: the middle of the squares beside it that measure something. On a surface that slopes the
         * whole box is no measure. */
        s32 beside[9];
        u32 cnt = 0;
        for (u32 b = 0; b < n && b < 117u; ++b)
            if (apart(a, b, cols) <= 1 && usable(f, b)) {
                u32 j = cnt++;
                for (; j && beside[j - 1u] > tgt(f, b); --j)
                    beside[j] = beside[j - 1u];
                beside[j] = tgt(f, b);
            }
        const s32 step = cnt >= 3u ? h->near_at[a] - beside[cnt / 2u] : 0;
        s32 front = over <= 0 ? 0 : 100 * over >= FRONT * h->f_range ? 100 : 100 * 100 * over / (FRONT * h->f_range);
        const s32 local = step >= STEP_FULL * unit ? 100 : step > 0 ? 100 * step / (STEP_FULL * unit) : 0;
        if (local > front)
            front = local;
        const s32 v = 16 * (front - o) + (a == had ? 16 * (STRIPS_MARGIN + 2) : 0) + 16 * STRONG_BONUS * (s32)(h->near_len[a] < 6u ? h->near_len[a] : 6u) / 6;
        if (v > top) {
            top = v;
            pick = a;
        }
    }
    return pick;
}

/* the measured square closest to the last one: carries a held distance without moving the frame away */
static u32 closest(const struct FM_SubjectHoldFrame *f, u32 n, u32 cols, u32 from, u32 other)
{
    s32 d = 0x7fff;
    for (u32 i = 0; i < n; ++i) {
        const u32 a = f->order[i];
        if (usable(f, a) && apart(a, from, cols) < d) {
            d = apart(a, from, cols);
            other = a;
        }
    }
    return other;
}

/* what the camera saw when a square was chosen: distances, and how many of the 48 samples in a square agree */



static s32 differ(s32 a, s32 b, s32 unit) /* 0 .. 12 units */
{
    if ((a == LOST) != (b == LOST))
        return 6 * unit;
    return a == LOST ? 0 : mag(a - b) < 12 * unit ? mag(a - b) : 12 * unit;
}

/* The shift of the picture from ref to seen_now: 1 if the difference it leaves is below better % of that without one.
 * Squares at the distance but are left out (LOST: none are): the subject may move by itself. */
static u32 slide(const s16 *ref, const s16 *seen_now, u32 n, u32 cols, s32 unit, s32 better, s32 *sx, s32 *sy, s32 but)
{
    const s32 c = (s32)cols, rows = (s32)(n / cols);
    s32 top = 0x7fffffff, none = 0x7fffffff;
    u32 was = 0, is = 0;
    *sx = *sy = 0;
    for (u32 a = 0; a < n; ++a) {
        was += ref[a] != LOST;
        is += seen_now[a] != LOST;
    }
    if (3u * was < 2u * is || 3u * is < 2u * was)
        return 0; /* much more or less to see: another picture, blur */
    for (s32 dy = -2; dy <= 2; ++dy)
        for (s32 dx = -4; dx <= 4; ++dx) {
            s32 sum = 0, all = 0, both = 0, out = 0;
            for (s32 y = dy > 0 ? dy : 0; y < rows && y - dy < rows; ++y)
                for (s32 x = dx > 0 ? dx : 0; x < c && x - dx < c; ++x) {
                    const s32 a = ref[(y - dy) * c + x - dx], b = seen_now[y * c + x];
                    if (but != LOST && (mag(a - but) <= 4 * unit || mag(b - but) <= 4 * unit)) {
                        ++out;
                        continue;
                    }
                    sum += differ(a, b, unit);
                    ++all;
                    both += a != LOST && b != LOST;
                }
            if (2 * (all + out) < (s32)n || 4 * all < (s32)n || both < 6)
                continue;
            const s32 v = 64 * sum / all;
            if (!dx && !dy)
                none = v;
            if (v < top || (v == top && !dx && !dy)) {
                top = v;
                *sx = dx;
                *sy = dy;
            }
        }
    if ((*sx || *sy) && none != 0x7fffffff && none > 64 * 3 * unit && 100 * top < better * none) /* and it is no mere scatter */
        return 1;
    *sx = *sy = 0;
    return 0;
}

static s16 middle_of(s32 a, s32 b, s32 c) /* of those measured, if at least two are */
{
    if (a == LOST) { a = c; c = LOST; }
    if (b == LOST) { b = c; c = LOST; }
    if (a == LOST || b == LOST)
        return (s16)LOST;
    if (c == LOST)
        return (s16)((a + b) / 2);
    return (s16)(a > b ? (b > c ? b : a > c ? c : a) : a > c ? a : b > c ? c : b);
}

/* How far the picture slid in all: calmer pictures four records apart, so that a slow pan shows in spite of the scatter. */
static void follow_pan(struct FM_SubjectHold *h, u32 n, u32 cols, s32 unit)
{
    u32 at = h->pan_slot;
    s32 dx, dy;
    if (h->k.pan_age == NONE)
        for (u32 a = 0; a < n; ++a)
            h->recent[0][a] = h->recent[1][a] = h->recent[2][a] = h->seen_now[a];
    h->pan_slot = at = (at + 1u) % 3u;
    for (u32 a = 0; a < n; ++a)
        h->recent[at][a] = h->seen_now[a];
    for (u32 a = 0; a < n; ++a)
        h->calm[a] = middle_of(h->recent[0][a], h->recent[1][a], h->recent[2][a]);
    if (h->k.pan_age != NONE && ++h->k.pan_age < 4u)
        return;
    if (h->k.pan_age != NONE) {
        /* a pan of more than a square per record shows from one to the next, and leaves the range here */
        if (mag(h->k.quick_x) >= 3 || mag(h->k.quick_y) >= 2 || !slide(h->far, h->calm, n, cols, unit, 70, &dx, &dy, h->k.target)) {
            dx = mag(h->k.quick_x) >= 2 ? h->k.quick_x : 0;
            dy = mag(h->k.quick_y) >= 2 ? h->k.quick_y : 0;
        }
        h->k.pan_x += dx;
        h->k.pan_y += dy;
    }
    h->k.quick_x = h->k.quick_y = 0;
    for (u32 a = 0; a < n; ++a)
        h->far[a] = h->calm[a];
    h->k.pan_age = 0;
}

static u32 shifted(u32 a, s32 dx, s32 dy, u32 n, u32 cols)
{
    const s32 x = (s32)(a % cols) + dx, y = (s32)(a / cols) + dy;
    return x < 0 || y < 0 || x >= (s32)cols || y >= (s32)(n / cols) ? NONE : (u32)y * cols + (u32)x;
}

/* how badly the 3 x 3 squares around a now look like those around the lock's place then */
static s32 unlike(struct FM_SubjectHold *h, u32 a, u32 n, u32 cols, s32 unit)
{
    s32 sum = 0, all = 0;
    for (s32 dy = -1; dy <= 1; ++dy)
        for (s32 dx = -1; dx <= 1; ++dx) {
            const u32 b = shifted(h->k.ref_square, dx, dy, n, cols), c = shifted(a, dx, dy, n, cols);
            if (b == NONE || c == NONE)
                continue;
            sum += differ(h->ref[b], h->seen_now[c], unit);
            ++all;
        }
    return all ? 64 * sum / all : 0x7fffffff;
}

static void remember(struct FM_SubjectHold *h, u32 n)
{
    for (u32 a = 0; a < n; ++a)
        h->ref[a] = h->seen_now[a];
    h->k.ref_square = h->k.square;
    h->k.ref_age = 0;
}



/* How the picture moved in the box since the record before, from the turn rates: 1/256 squares, right and down.
 *
 * Measured with v15 (17 mm, 266 pairs of records, both halves of the log alike): a turn of 1 count for 1 s moves the picture
 * 0.0021 half cells of the 13x9 grid on both axes, so 0.0021 / 17 per mm of focal length; and a record shows the picture of
 * 50 ms before its time. Rate 1 is right/left, rate 0 up/down; roll (2) is not used. */
#define LATE_MS   50
#define STILL_RATE 60
static s32 whole(s32 v) { return (v + 128) >> 8; } /* nearest whole square */
static s32 moved_to(s32 v) { return mag(v) < 160 ? 0 : whole(v); } /* the same, but staying is preferred */

/* The sensor's own offset, up to 220 on the camera: the average while the camera is held about still. */
static s32 rate_of(struct FM_SubjectHold *h, const s32 turn[2], u32 a)
{
    const s32 v = turn[a], off = v - h->g.zero[a] / 64;
    if (mag(v) < 700 && mag(off) < 500)
        h->g.zero[a] += off * 2;         /* 1/32 of the way */
    return mag(off) < STILL_RATE ? 0 : off;
}

static int turned(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, s32 *mx, s32 *my)
{
    s32 rate[2] = {0, 0};
    *mx = *my = 0;
    h->k.vx = h->k.vy = 0;
    const u32 time = f->time;
    const int ok = f->turn_known != 0u;
    if (ok)
        for (u32 a = 0; a < 2u; ++a)
            rate[a] = rate_of(h, f->turn, a);
    const s32 dt = (s32)(time - h->g.time);
    const int had = ok && h->g.on && dt > 0 && dt <= (s32)GAP_MS;
    if (had) {
        const u32 p = pitch_of(h, h->k.place);
        const u32 mm = f->focal >= 500u && f->focal <= 60000u ? f->focal : 0u;
        s32 *const to[2] = {my, mx}, *const speed[2] = {&h->k.vy, &h->k.vx};
        for (u32 a = 0; a < 2u; ++a) {
            /* counts x ms from 50 ms before the last record to 50 ms before this one */
            const s64 turn = (s64)(rate[a] + h->g.rate[a]) * dt / 2 - (s64)rate[a] * LATE_MS + (s64)h->g.rate[a] * LATE_MS;
            const s64 pitch = a ? p & 0xffffu : p >> 16; /* 0.0021 / 17 / 100 (0.01 mm) / 1000 (ms) * 1000 * 256 = 316 / 10^6 */
            *to[a] = pitch ? (s32)(-turn * mm * 316 / (pitch * 1000000)) : 0;
            const s64 now = pitch ? -(s64)rate[a] * mm * 316 / (pitch * 1000) : 0;
            *speed[a] = now > 25600 ? 25600 : now < -25600 ? -25600 : (s32)now; /* at most 100 squares */
        }
    }
    h->g.time = time;
    h->g.on = (u32)ok;
    h->g.rate[0] = rate[0];
    h->g.rate[1] = rate[1];
    return had && f->focal >= 500u && f->focal <= 60000u;
}



/* Some whole pictures of the parts: the fourth record of a half-press, then every 0.7 s. */


/* The squares on the subject, seen from the lock's own: > 0 = lit. A square at its distance next to one of them joins; one that measures
 * nothing stays for two more records, one that measures something else leaves at once. Squares beside the lock's own that measure
 * nothing are lit too: a small thing on a plain surface. But never a square that measures nothing next to one that measures something
 * else (two on a plain surface): that is the gap between two branches, not the subject. */
#define REACH_LIT 2
#define STAYS     5                      /* a square lit in the last record counts as this much closer (squared): fewer changes */
#define GROUP     (2u * REACH_LIT + 1u)
#define MOST_LIT  12u                    /* as a Sony A7 V, 4 to 12 close together; more reach over to the next thing at that distance */


static u32 in_box(struct FM_SubjectHold *h, u32 a, u32 cols, u32 rows);
static void gather(struct FM_SubjectHold *h, u32 anew, s32 jx, s32 jy, s32 want, s32 unit, u32 n, u32 cols)
{
    u8 old[GROUP * GROUP], was[GROUP * GROUP];
    const s32 cx = (s32)(h->k.square % cols), cy = (s32)(h->k.square / cols), rows = (s32)(n / cols);
    for (u32 o = 0; o < GROUP * GROUP; ++o)
        old[o] = h->group[o], was[o] = h->shown[o];
    for (u32 o = 0; o < GROUP * GROUP; ++o) { /* the lock's own square is another one of the same thing: the group stays where it was */
        const s32 x = (s32)(o % GROUP) + jx, y = (s32)(o / GROUP) + jy;
        h->group[o] = anew || x < 0 || y < 0 || x >= (s32)GROUP || y >= (s32)GROUP ? 0u : old[(u32)y * GROUP + (u32)x];
        h->shown[o] = anew || x < 0 || y < 0 || x >= (s32)GROUP || y >= (s32)GROUP ? 0u : was[(u32)y * GROUP + (u32)x];
    }
    h->group[GROUP * GROUP / 2u] = 3;
    for (u32 pass = 0; pass <= REACH_LIT; ++pass)
        for (u32 o = 0; o < GROUP * GROUP; ++o) {
            const s32 x = cx + (s32)(o % GROUP) - REACH_LIT, y = cy + (s32)(o / GROUP) - REACH_LIT;
            const s32 t = x < 0 || y < 0 || x >= (s32)cols || y >= rows ? LOST : h->seen_now[(u32)y * cols + (u32)x];
            if (o == GROUP * GROUP / 2u)
                continue;
            if (!pass) {                /* once per record */
                const u32 less = t == LOST ? 1u : mag(t - want) > 5 * unit ? 3u : 0u;
                h->group[o] = h->group[o] > less ? (u8)(h->group[o] - less) : 0u;
            } else if (t != LOST && mag(t - want) <= 4 * unit && h->group[o] < 3u) {
                for (s32 q = 0; q < 9; ++q) {
                    const s32 a = (s32)(o % GROUP) + q % 3 - 1, b = (s32)(o / GROUP) + q / 3 - 1;
                    if (a >= 0 && b >= 0 && a < (s32)GROUP && b < (s32)GROUP && q != 4 && h->group[(u32)b * GROUP + (u32)a])
                        h->group[o] = 3;
                }
            }
        }
    u32 measured = 0;
    for (u32 a = 0; a < n; ++a) {
        const s32 t = h->seen_now[a];
        measured += t != LOST;
        if (t != LOST)
            h->behind_it[a] = mag(t - want) > 5 * unit ? 3u : 0u;
        else if (anew || jx || jy)      /* the picture moved: another part of it */
            h->behind_it[a] = 0;
        else if (h->behind_it[a])
            --h->behind_it[a];
    }
    const u32 alone = 3u * measured >= n ? 1u : 2u; /* a plain surface measures here and there: one such reading is no background */
    static const signed char side[8][2] = {{0, -1}, {-1, 0}, {1, 0}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
    for (u32 q = 0; q < 8u; ++q) {
        const s32 x = cx + side[q][0], y = cy + side[q][1];
        u8 *const at = &h->group[(u32)(REACH_LIT + side[q][1]) * GROUP + (u32)(REACH_LIT + side[q][0])];
        if (!*at && x >= 0 && y >= 0 && x < (s32)cols && y < rows && h->seen_now[(u32)y * cols + (u32)x] == LOST)
            *at = 1;
    }
    for (u32 o = 0; o < GROUP * GROUP; ++o) {
        const s32 x = cx + (s32)(o % GROUP) - REACH_LIT, y = cy + (s32)(o / GROUP) - REACH_LIT;
        if (!h->group[o] || o == GROUP * GROUP / 2u || x < 0 || y < 0 || x >= (s32)cols || y >= rows || h->seen_now[(u32)y * cols + (u32)x] != LOST)
            continue;
        u32 behind = 0;
        for (s32 q = 0; q < 9; ++q) {
            const s32 a = x + q % 3 - 1, b = y + q / 3 - 1;
            const s32 t = a < 0 || b < 0 || a >= (s32)cols || b >= rows ? LOST : h->seen_now[(u32)b * cols + (u32)a];
            behind += t != LOST && mag(t - want) > 5 * unit;
        }
        if (behind >= alone || h->behind_it[(u32)y * cols + (u32)x])
            h->group[o] = 0;
    }
    const s32 mine = h->seen_now[h->k.square];
    h->own_off = (mine != LOST && mag(mine - want) > 5 * unit) || in_box(h, h->k.square, cols, (u32)rows) == 2u;
    if (h->k.box.on && h->k.box.sure)         /* its plain middle counts, what lies beside it does not */
        for (u32 o = 0; o < GROUP * GROUP; ++o) {
            const s32 x = cx + (s32)(o % GROUP) - REACH_LIT, y = cy + (s32)(o / GROUP) - REACH_LIT;
            if (o == GROUP * GROUP / 2u || x < 0 || y < 0 || x >= (s32)cols || y >= rows)
                continue;
            const u32 a = (u32)y * cols + (u32)x, in = in_box(h, a, cols, (u32)rows);
            if (in == 2u)
                h->group[o] = 0;
            else if (in == 1u && h->seen_now[a] == LOST && !h->group[o])
                h->group[o] = 1;
        }

    /* Which of them: the closest, those lit already first. */
    for (u32 o = 0; o < GROUP * GROUP; ++o) {
        was[o] = h->shown[o];
        h->shown[o] = 0;
    }
    u32 lit = h->own_off ? 0u : 1u;
    for (s32 far = 1 - STAYS; far <= 2 * REACH_LIT * REACH_LIT; ++far)
        for (u32 o = 0; o < GROUP * GROUP && lit < MOST_LIT; ++o) {
            const s32 dx = (s32)(o % GROUP) - REACH_LIT, dy = (s32)(o / GROUP) - REACH_LIT, x = cx + dx, y = cy + dy;
            if (!h->group[o] || h->shown[o] || o == GROUP * GROUP / 2u || x < 0 || y < 0 || x >= (s32)cols || y >= rows ||
                dx * dx + dy * dy - (was[o] ? STAYS : 0) != far)
                continue;
            h->shown[o] = 1;
            ++lit;
        }
}

/* ---- squares drawn together --------------------------------------------- */

/* As out_of(), but of the whole frame, wherever the squares lie in it. */
static s32 out_in_frame(struct FM_SubjectHold *h, u32 a, u32 cols, u32 rows)
{ /* 100 = the outermost spread square */
    if (!h->k.place)
        return out_of(a, cols, rows);
    const u32 p = pitch_of(h, h->k.place), w = pitch_of(h, 0u);
    const s32 mc = (s32)(cols / 2u), mr = (s32)(rows / 2u);
    const s32 x = mag((s32)(a % cols) - mc + shift_of(h->k.place, 0)) * (s32)(p & 0xffffu), y = mag((s32)(a / cols) - mr + shift_of(h->k.place, 1)) * (s32)(p >> 16);
    const s32 ox = mc ? 100 * x / (mc * (s32)(w & 0xffffu)) : 0, oy = mr ? 100 * y / (mr * (s32)(w >> 16)) : 0;
    return ox > oy ? ox : oy;
}

/* One axis: v = place in the old squares, 1/256, from their middle one; the same place in the new ones. */
static s32 change(struct FM_SubjectHold *h, s32 v, u32 from, u32 to, u32 down)
{
    const s32 p = (s32)(down ? pitch_of(h, from) >> 16 : pitch_of(h, from) & 0xffffu), q = (s32)(down ? pitch_of(h, to) >> 16 : pitch_of(h, to) & 0xffffu);
    if (p == q)
        return v + 256 * (shift_of(from, down) - shift_of(to, down));
    return (s32)((s64)(v + 256 * shift_of(from, down)) * p / q) - 256 * shift_of(to, down);
}

/* ---- a plain thing ------------------------------------------------------ */

/* A cup or a post without a pattern measures nothing but its left and right edge, and a square on an edge lies half beside it. So: where, in
 * three rows and more, two squares at the lock's distance have only blank ones between them and something farther away right outside both, there is
 * one thing from edge to edge. (The gap between two bars looks the other way round: outside each edge is the bar.) Kept from record to
 * record in the frame's own measure, 1/1000 half cells from its middle, moved along with the gyro; the close squares may see one edge only.
 * The close squares tell a bar from the edge of a wide thing: a bar shows its other side, or itself, two or three squares further in. Then what was
 * found is a gap, and nothing of the kind is looked for again in this half-press.
 * Only for what is lit and for keeping the squares together; the choice of the distance does not know about it. */
#define BOX_ROWS 3u
#define BOX_WIDE 9500                   /* no wider than that */
#define BOX_SLIM 4000                   /* no narrower: two branches with blurred background between them look the same (v34 log: gaps up to 2600) */
static s32 spot(struct FM_SubjectHold *h, u32 a, u32 cols, u32 rows, u32 down) /* the middle of a square */
{
    const u32 p = pitch_of(h, h->k.place);
    return down ? ((s32)(a / cols) - (s32)(rows / 2u) + shift_of(h->k.place, 1)) * (s32)(p >> 16) : ((s32)(a % cols) - (s32)(cols / 2u) + shift_of(h->k.place, 0)) * (s32)(p & 0xffffu);
}

static u32 farther(s32 t, s32 want, s32 unit) { return t != LOST && want - t > 5 * unit; }
static u32 same(s32 t, s32 want, s32 unit) { return t != LOST && mag(t - want) <= 4 * unit; }

static void find_box(struct FM_SubjectHold *h, u32 anew, u32 felt, s32 mx, s32 my, s32 want, s32 unit, u32 n, u32 cols)
{
    const u32 rows = n / cols, p = pitch_of(h, h->k.place);
    const s32 px = (s32)(p & 0xffffu), py = (s32)(p >> 16);
    if (anew || !felt || cols < 5u || rows < BOX_ROWS || h->k.square >= n) {
        h->k.box.on = h->k.box.seen = 0;
        if (anew)
            h->k.box.never = 0;
        h->k.box.lean = h->k.box.leans = 0;
        h->k.box.bar = h->k.box.wide = h->k.box.sure = 0;
        return;
    }
    if (h->k.box.never)
        return;
    if (h->k.place && !h->k.box.on) {         /* one edge, something behind it on one side and nothing on the other: look for the other edge there */
        s32 way = 0;
        const s32 cx = (s32)(h->k.square % cols), cy = (s32)(h->k.square / cols);
        for (s32 y = cy - 2; y <= cy + 2; ++y)
            for (s32 in = -1; in <= 1 && y >= 0 && y < (s32)rows; in += 2)
                for (s32 x = cx - 1; x <= cx + 1; ++x) {
                    const s16 *const v = h->seen_now + y * (s32)cols;
                    if (x - in < 0 || x - in >= (s32)cols || x + 3 * in < 0 || x + 3 * in >= (s32)cols || x < 0 || x >= (s32)cols || !same(v[x], want, unit) || !farther(v[x - in], want, unit))
                        continue;
                    way += v[x + 2 * in] == LOST && v[x + 3 * in] == LOST ? in : 0;
                }
        h->k.box.leans = way >= 3 ? (h->k.box.leans > 0 ? h->k.box.leans + 1 : 1) : way <= -3 ? (h->k.box.leans < 0 ? h->k.box.leans - 1 : -1) : h->k.box.leans;
        if (mag(h->k.box.leans) >= 2)
            h->k.box.lean = h->k.box.leans > 0 ? 1 : -1;
    }
    if (h->k.box.seen) {                   /* goes along with the picture */
        const s32 x = mx * px / 256, y = my * py / 256;
        h->k.box.l += x; h->k.box.r += x; h->k.box.t += y; h->k.box.b += y;
    }
    if (h->k.place && h->k.box.on) {
        u32 edge = 0, bar = 0;
        for (u32 a = 0; a < n; ++a) {
            const s32 x = spot(h, a, cols, rows, 0), y = spot(h, a, cols, rows, 1), c = (s32)(a % cols);
            const s32 in = mag(x - h->k.box.l) < px * 3 / 2 ? 1 : mag(x - h->k.box.r) < px * 3 / 2 ? -1 : 0;
            if (!in || y < h->k.box.t || y > h->k.box.b || c - in < 0 || c - in >= (s32)cols || c + 3 * in < 0 || c + 3 * in >= (s32)cols || !same(h->seen_now[a], want, unit) ||
                !farther(h->seen_now[(s32)a - in], want, unit))
                continue;               /* the outermost square on an edge */
            ++edge;
            const s32 far_side = in > 0 ? h->k.box.r - x : x - h->k.box.l; /* not the other edge */
            bar += (far_side > 7 * px / 2 && same(h->seen_now[(s32)a + 2 * in], want, unit)) || (far_side > 9 * px / 2 && same(h->seen_now[(s32)a + 3 * in], want, unit));
        }
        if (edge >= BOX_ROWS)
            h->k.box.bar = 2u * bar > edge ? h->k.box.bar + 1u : 0u;
        if (edge >= BOX_ROWS)
            h->k.box.wide = 5u * bar <= edge ? h->k.box.wide + 1u : 0u;
        if (h->k.box.wide >= 2u)
            h->k.box.sure = 1;
        if (h->k.box.bar >= 2u) {
            h->k.box.never = 1;
            h->k.box.on = h->k.box.seen = 0;
            return;
        }
    }
    /* the rows that show both edges, around the lock */
    const s32 col = (s32)(h->k.square % cols), row = (s32)(h->k.square / cols);
    s32 left[13], right[13], ls = 0, rs = 0, first_row = 0, last_row = 0, blank = 0, behind = 0;
    u32 found = 0;
    for (u32 y = 0; y < rows && y < 13u; ++y) {
        left[y] = -1;
        right[y] = -1;
        for (s32 a = 0; a < (s32)cols; ++a) {
            const s16 *const v = h->seen_now + y * cols;
            if (!same(v[a], want, unit))
                continue;
            s32 b = a + 1;
            while (b < (s32)cols && v[b] == LOST)
                ++b;
            if (b >= (s32)cols || b == a + 1 || !same(v[b], want, unit) || (b - a) * px > BOX_WIDE || (b - a) * px < BOX_SLIM || col < a - 1 || col > b + 1)
                continue;
            u32 out = 0;                /* what lies outside: the first one measured of two, past a second square on the same edge */
            for (s32 side = -1; side <= 1; side += 2) {
                s32 q = (side < 0 ? a : b) + side;
                if (q >= 0 && q < (s32)cols && same(v[q], want, unit))
                    q += side;
                for (u32 i = 0; i < 2u && q >= 0 && q < (s32)cols; ++i, q += side)
                    if (v[q] != LOST) {
                        out += farther(v[q], want, unit);
                        break;
                    }
            }
            if (out == 2u) {
                left[y] = a;
                right[y] = b;
                break;
            }
        }
    }
    for (s32 way = -1; way <= 1; way += 2) { /* up and down from the lock, over two rows without */
        u32 miss = 0;
        for (s32 y = way < 0 ? row : row + 1; y >= 0 && y < (s32)rows && y < 13 && miss < 3u; y += way) {
            if (left[y] < 0) {
                ++miss;
                continue;
            }
            miss = 0;
            if (!found || y < first_row) first_row = y;
            if (!found || y > last_row) last_row = y;
            ls += left[y];
            rs += right[y];
            ++found;
        }
    }
    if (found) {                        /* in the other rows the middle must not show what is behind */
        const s32 a = (ls + (s32)found / 2) / (s32)found, b = (rs + (s32)found / 2) / (s32)found;
        for (s32 y = first_row; y <= last_row; ++y)
            for (s32 x = a + 1; x < b; ++x) {
                ++blank;
                behind += (s32)farther(h->seen_now[y * (s32)cols + x], want, unit);
            }
    }
    if (found >= BOX_ROWS && 8 * behind <= blank) {
        const s32 bx = spot(h, 0, cols, rows, 0), by = spot(h, 0, cols, rows, 1);
        const s32 l = bx + ls * px / (s32)found, r = bx + rs * px / (s32)found, t = by + first_row * py - py / 2, b = by + last_row * py + py / 2;
        if (h->k.box.seen && mag(l - h->k.box.l) < 2 * px && mag(r - h->k.box.r) < 2 * px) {
            h->k.box.l += (l - h->k.box.l) / 2;
            h->k.box.r += (r - h->k.box.r) / 2;
            h->k.box.t = t < h->k.box.t ? t : h->k.box.t;
            h->k.box.b = b > h->k.box.b ? b : h->k.box.b;
            h->k.box.on = 1;               /* seen twice */
        } else if (!h->k.box.on) {
            h->k.box.l = l; h->k.box.r = r; h->k.box.t = t; h->k.box.b = b;
        }
        h->k.box.seen = 6;
        h->k.box.off = 0;
        return;
    }
    if (!h->k.box.on) {
        h->k.box.seen -= h->k.box.seen != 0u;
        return;
    }
    /* Not both edges: follow the one there is, and let go when the middle shows what is behind it. */
    s32 dl = 0, dr = 0;
    u32 nl = 0, nr = 0, in = 0, bad = 0;
    for (u32 a = 0; a < n; ++a) {
        const s32 x = spot(h, a, cols, rows, 0), y = spot(h, a, cols, rows, 1), v = h->seen_now[a];
        if (y < h->k.box.t || y > h->k.box.b)
            continue;
        if (x > h->k.box.l + px / 2 && x < h->k.box.r - px / 2) {
            ++in;
            bad += farther(v, want, unit);
        }
        if (!same(v, want, unit))
            continue;
        const u32 c = a % cols;         /* an edge has what is behind it on its outer side */
        if (c && farther(h->seen_now[a - 1u], want, unit) && mag(x - h->k.box.l) < px * 3 / 2) {
            dl += x - h->k.box.l;
            ++nl;
        }
        if (c + 1u < cols && farther(h->seen_now[a + 1u], want, unit) && mag(x - h->k.box.r) < px * 3 / 2) {
            dr += x - h->k.box.r;
            ++nr;
        }
    }
    dl = nl >= BOX_ROWS ? dl / (s32)nl : 0;
    dr = nr >= BOX_ROWS ? dr / (s32)nr : 0;
    const s32 both = dl && dr ? (dl + dr) / 2 : dl + dr; /* the thing keeps its width */
    h->k.box.l += both / 2;
    h->k.box.r += both / 2;
    const s32 lx = spot(h, h->k.square, cols, rows, 0), ly = spot(h, h->k.square, cols, rows, 1);
    h->k.box.off = (4u * bad > in && bad >= 3u) || lx < h->k.box.l - 2 * px || lx > h->k.box.r + 2 * px || ly < h->k.box.t - 2 * py || ly > h->k.box.b + 2 * py ? h->k.box.off + 1u : 0u;
    if (h->k.box.off >= 2u)
        h->k.box.on = h->k.box.seen = h->k.box.sure = h->k.box.wide = 0;
}

/* 0 = no plain thing known, 1 = this square lies on it, 2 = beside it */
static u32 in_box(struct FM_SubjectHold *h, u32 a, u32 cols, u32 rows)
{
    if (!h->k.box.on || !h->k.box.sure)
        return 0;
    const s32 x = spot(h, a, cols, rows, 0), y = spot(h, a, cols, rows, 1), px = (s32)(pitch_of(h, h->k.place) & 0xffffu);
#ifndef BOX_IN
#define BOX_IN 0                        /* 1/8 squares: how far inside the edge the middle of a lit square must be */
#endif
    const s32 in = BOX_IN * px / 8;
    if (x < h->k.box.l + in || x > h->k.box.r - in)
        return 2u;
    return y < h->k.box.t || y > h->k.box.b ? 0u : 1u; /* above and below: not known */
}


static void move16(struct FM_SubjectHold *h, s16 *v, u32 n, u32 keep)
{
    s16 was[117];
    for (u32 a = 0; a < 117u; ++a)
        was[a] = v[a];
    for (u32 a = 0; a < n; ++a)
        v[a] = keep && h->old_at[a] < 117u ? was[h->old_at[a]] : (s16)LOST;
}
static void move8(struct FM_SubjectHold *h, u8 *v, u32 n, u32 keep)
{
    u8 was[117];
    for (u32 a = 0; a < 117u; ++a)
        was[a] = v[a];
    for (u32 a = 0; a < n; ++a)
        v[a] = keep && h->old_at[a] < 117u ? was[h->old_at[a]] : 0u;
}

/* The squares lie elsewhere than in the record before: everything known by square goes along. */
static void regrid(struct FM_SubjectHold *h, u32 to, u32 n, u32 cols)
{
    const u32 from = h->k.place, rows = n / cols, alike = pitch_of(h, from) == pitch_of(h, to);
    const s32 mc = (s32)(cols / 2u), mr = (s32)(rows / 2u);
    for (u32 a = 0; a < n; ++a) {
        const s32 x = whole(change(h, 256 * ((s32)(a % cols) - mc), to, from, 0)) + mc, y = whole(change(h, 256 * ((s32)(a / cols) - mr), to, from, 1)) + mr;
        h->old_at[a] = x < 0 || y < 0 || x >= (s32)cols || y >= (s32)rows ? NONE : (u32)y * cols + (u32)x;
    }
    move16(h, h->same_at, n, alike);           /* another spacing: other parts of the picture, begin anew */
    move16(h, h->near_at, n, alike);
    move8(h, h->same_for, n, alike);
    move8(h, h->near_for, n, alike);
    move8(h, h->near_len, n, alike);
    move8(h, h->behind_it, n, alike);
    if (h->k.square < n) {
        const s32 fx = change(h, 256 * ((s32)(h->k.square % cols) - mc) + h->k.fx, from, to, 0), fy = change(h, 256 * ((s32)(h->k.square / cols) - mr) + h->k.fy, from, to, 1);
        const s32 x = lim(whole(fx), mc), y = lim(whole(fy), mr);
        h->k.fx = fx - 256 * x;            /* large when it is outside them: then it has left them, below */
        h->k.fy = fy - 256 * y;
        h->k.square = (u32)(y + mr) * cols + (u32)(x + mc);
    }
    h->k.home = h->k.square;
    h->k.since = 0;
    if (h->k.lost_at < n) {
        const s32 x = lim(whole(change(h, 256 * ((s32)(h->k.lost_at % cols) - mc), from, to, 0)), mc), y = lim(whole(change(h, 256 * ((s32)(h->k.lost_at / cols) - mr), from, to, 1)), mr);
        h->k.lost_at = (u32)(y + mr) * cols + (u32)(x + mc);
    }
    if (!alike) {
        h->k.pan_fx = change(h, h->k.pan_fx, from & CLOSE ? CLOSE | 0x88u : 0u, to & CLOSE ? CLOSE | 0x88u : 0u, 0);
        h->k.pan_fy = change(h, h->k.pan_fy, from & CLOSE ? CLOSE | 0x88u : 0u, to & CLOSE ? CLOSE | 0x88u : 0u, 1);
    }
    h->k.pan_age = h->k.ref_age = NONE;       /* only used without the gyro, and then the squares stay spread */
    h->k.place = to;
    h->k.regrid = !alike;
}

/* Where the squares should lie for the next record. Together only while the gyro works, the subject is chosen and in the frame, and not in a sweep.
 * They follow it by whole squares, once it is more than 1.5 from their middle. Lost twice like that: spread for the rest of the half-press. */
#define CALM_FOR   1u
#define CLOSE_SPAN 3                    /* squares it may move from one record to the next */
#define SPREAD_MS  1500u
static u32 aim(struct FM_SubjectHold *h, u32 act, u32 t, u32 dt, u32 felt, u32 n, u32 cols)
{
    const u32 reach = h->reach, rows = n / cols;
    h->k.calm = act == A_KEEP && !h->k.misses ? h->k.calm + 1u : 0u;
    if (h->k.place && !h->k.picks && !h->k.out && ((h->k.misses >= 3u && in_box(h, h->k.square, cols, rows) != 1u) || h->k.misses >= 8u || act == A_BLIND)) {
        h->k.spread_until = ++h->k.spread_bad >= 2u ? 0xffffffffu : t + SPREAD_MS;
        return 0u;
    }
    if (!(reach >> 16) || !felt || h->k.picks || h->k.out || h->k.square >= n || (act != A_KEEP && act != A_HOLD))
        return 0u;
    if (!h->k.place && (h->k.calm < CALM_FOR || t < h->k.spread_until))
        return 0u;
    const u32 to = h->k.place ? h->k.place : CLOSE | 0x88u;
    const s32 ms = dt ? lim((s32)dt, 150) : 80;
    s32 at[2];
    for (u32 a = 0; a < 2u; ++a) {      /* in close squares from the middle of the frame */
        const s32 v = a ? 256 * ((s32)(h->k.square / cols) - (s32)(rows / 2u)) + h->k.fy : 256 * ((s32)(h->k.square % cols) - (s32)(cols / 2u)) + h->k.fx;
        const s32 go = (a ? h->k.vy : h->k.vx) * ms / 1000;
        const s32 is = change(h, v, h->k.place, CLOSE | 0x88u, a) + (a ? 0 : 768 * h->k.box.lean), will = change(h, v + go, h->k.place, CLOSE | 0x88u, a) + (a ? 0 : 768 * h->k.box.lean);
        if (mag(will - is) > CLOSE_SPAN * 256)
            return 0u;                  /* a sweep: the spread squares see farther */
        const s32 most = (s32)(reach >> (a ? 8u : 0u) & 0xffu), was = shift_of(to, a);
        at[a] = lim(h->k.place && mag(will - 256 * was) <= 384 ? was : whole(will), most);
    }
    return CLOSE | (u32)(at[0] + 8) | (u32)(at[1] + 8) << 4;
}

/* STICKY only: the lock flows along its subject to where that is closest to the middle of the frame, as a Sony does: a tree stays chosen while the
 * camera tilts, and the squares stay near the middle. From square to neighboring square at the lock's own distance, at most two per record, so it cannot
 * get over a gap to another thing; and not farther in distance than FLOW_FAR from where it was chosen, so it does not run down a table. */
#define FLOW_SAME 2                     /* step scales from one square to the next */
#define FLOW_FAR  4
#define FLOW_FROM 1400                  /* it starts only from farther off the middle than this (to_middle(): about three close squares) and then goes all the way:
                                         * each move of the lock changes some 7 lit squares, a record without one 1.3 (v39 to v41 on camera) */
static s32 to_middle(struct FM_SubjectHold *h, u32 a, u32 cols, u32 rows) /* squared, 1/16 half cells */
{
    const s32 x = spot(h, a, cols, rows, 0) * 16 / 1000, y = spot(h, a, cols, rows, 1) * 16 / 1000;
    return x * x + y * y;
}
/* how many of the 8 around it are the same thing */
static u32 company(const struct FM_SubjectHoldFrame *f, u32 a, s32 at, s32 scale, u32 n, u32 cols)
{
    u32 c = 0;
    for (s32 q = 0; q < 9; ++q) {
        const u32 b = shifted(a, q % 3 - 1, q / 3 - 1, n, cols);
        c += q != 4 && b != NONE && usable(f, b) && mag(tgt(f, b) - at) <= 4 * scale;
    }
    return c;
}
static u32 flow(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, u32 from, s32 at, s32 scale, u32 n, u32 cols)
{
    const u32 rows = n / cols;
    u32 a = from;
    for (u32 step = 0; step < 2u; ++step) {
        u32 pick = NONE;
        s32 top = to_middle(h, a, cols, rows);
        const s32 here = usable(f, a) ? tgt(f, a) : at;
        const u32 with = company(f, a, at, scale, n, cols);
        if (top <= (h->k.flowing ? 8 * 8 * 2 : FLOW_FROM)) { /* there: within about half a cell */
            h->k.flowing = 0;
            break;
        }
        top -= top / 16 + 8;            /* clearly closer */
        for (s32 dy = -1; dy <= 1; ++dy)
            for (s32 dx = -1; dx <= 1; ++dx) {
                const u32 b = shifted(a, dx, dy, n, cols);
                if (b == NONE || b == a || !firm(h, f, b) || mag(tgt(f, b) - here) > FLOW_SAME * scale || mag(tgt(f, b) - at) > FLOW_SAME * scale ||
                    mag(tgt(f, b) - h->k.flow_at) > FLOW_FAR * scale)
                    continue;
                const s32 d = to_middle(h, b, cols, rows);
                if (d < top && company(f, b, at, scale, n, cols) + 1u >= with) { /* not from its middle out to its edge */
                    top = d;
                    pick = b;
                }
            }
        if (pick == NONE) {
            h->k.flowing = 0;
            break;
        }
        h->k.flowing = 1;
        a = pick;
    }
    return a;
}

/* The squares of a record as stock would take them: nothing is held. */
static void stand_back(struct FM_SubjectHold *h) { h->k.on = 0; }

int FM_SubjectHold_choose(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, struct FM_SubjectHoldChoice *choice)
{
    h->pitch[0] = f->pitch[0];
    h->pitch[1] = f->pitch[1];
    h->reach = f->reach;
    h->now.chosen = 0;
    h->k.regrid = 0;
    if (f->active && f->place != h->k.place && f->count && f->count <= 117u && f->cols && f->count % f->cols == 0u)
        regrid(h, f->place, f->count, f->cols);
    h->k.place = f->active ? f->place : 0u;
    h->k.aim = 0;
    s32 mx = 0, my = 0;
    const int felt = f->active && turned(h, f, &mx, &my); /* the gyro says how the picture moved */
    if (!f->active || !f->fits || !f->count || f->count > 117u || !f->cols) {
        stand_back(h);
        return 0;
    }

    const u32 n = f->count, area = f->stock, mode = n > 1u ? f->mode : 0u, t = f->time, dt = t - h->k.time;
    const u16 seq = f->seq;
    const s32 scale = f->scale;
    const u32 cols = f->cols;
    const u32 fresh = !h->k.on || cols != h->k.cols || seq == 0u || seq < h->k.seq || dt > GAP_MS;
    u32 use = area, act = A_STOCK, near = 0, open = 0, have = 0, again = 0, slid = 0, gone = 0;
    s32 held = 0, dx = 0, dy = 0;
    u32 place = NONE;                   /* the lock's square when another one only carries its distance to stock */

    for (u32 i = 0; i < n; ++i)
        have += (u32)usable(f, f->order[i]);
    if (fresh) {
        h->k.again = seq < h->k.seq && h->k.seq >= 2u && dt <= AGAIN_MS; /* also after idle records, which clear k.on */
        u32 zoomed = 0;
        {   /* a zoom lens turned: the lens's steps mean other distances now (v46 log: sent to 3094 for a thing at 150, stopped at its end at 1228) */
            const u32 mm = f->focal, most = mm > h->k.zoom ? mm : h->k.zoom, least = mm > h->k.zoom ? h->k.zoom : mm;
            zoomed = (most - least) * 50u > most;
            if (dt > OTHER_MS || zoomed) {
                h->k.helds = 0;
                h->k.again = 0;
                h->k.zoom = mm;
            }
        }
        if (seq < h->k.seq && h->k.seq >= 2u && !zoomed) { /* what the last half-press held */
            if (h->k.looks && mag(h->k.target - h->k.not_this) <= 8 * scale)
                forget(h, h->k.look_at, scale); /* looked for it: not there */
            forget(h, h->k.target, scale);
            for (u32 i = HELD - 1u; i; --i)
                h->k.held[i] = h->k.held[i - 1u];
            h->k.held[0] = h->k.target;
            h->k.helds = h->k.helds < HELD ? h->k.helds + 1u : HELD;
        }
        h->k.look_more = h->k.waits = 0;
        h->k.not_this = h->k.target;
        h->k.seen_through = 0;
        h->k.looks = 0;
        h->k.picks = 1u;
        h->k.lost = 0;
        h->k.speed = 0;
        h->k.misses = h->k.votes = h->k.moved = h->k.trend = 0;
        h->k.edge = h->k.leaving = 0;
        h->k.pan_age = NONE;
        h->k.pan_x = h->k.pan_y = h->k.quick_x = h->k.quick_y = h->k.pan_fx = h->k.pan_fy = 0;
        h->k.ref_age = NONE;
        h->k.fx = h->k.fy = 0;
        h->k.out = 0;
        h->k.calm = h->k.spread_until = h->k.spread_bad = 0;
    }
    for (u32 a = 0; a < n && a < 117u; ++a)
        h->seen_now[a] = usable(f, a) ? (s16)tgt(f, a) : (s16)LOST;
    const s32 unit = scale;
    steady(h, f, n, scale, fresh);
    read_strength(h, f, n);
    read_strips(h, f, n, scale, fresh);
    find_solid(h, f, n, scale);
    if (mode && have && !felt)
        follow_pan(h, n, cols, unit);
    u32 out_of_box = 0;
    const u32 was_square = h->k.square;
    s32 with_x = 0, with_y = 0;         /* whole squares the place moved with the picture */
    const u32 was_out = h->k.out;
    const u32 fast = felt && mag(h->k.vx) + mag(h->k.vy) > FAST;
    if (mode && felt && !fresh) {       /* the place goes along with the picture, measured or not */
        h->k.fx = lim(h->k.fx + lim(mx, 25600), 256000);
        h->k.fy = lim(h->k.fy + lim(my, 25600), 256000);
        dx = moved_to(h->k.fx);
        dy = moved_to(h->k.fy);
        const u32 to = shifted(h->k.square, dx, dy, n, cols);
        if (to != NONE) {
            h->k.square = to;
            h->k.fx -= dx * 256;
            h->k.fy -= dy * 256;
            with_x = dx;
            with_y = dy;
            if (dx || dy)
                h->k.home = to;
        } else {
            out_of_box = 1;
        }
        if (!h->k.picks) {
            h->k.pan_fx = lim(h->k.pan_fx + lim(mx, 25600), 256000);
            h->k.pan_fy = lim(h->k.pan_fy + lim(my, 25600), 256000);
            h->k.pan_x = whole(h->k.pan_fx);
            h->k.pan_y = whole(h->k.pan_fy);
        }
    }
    if (!out_of_box)
        h->k.out = 0;
    else if (!h->k.out) {
        h->k.out = 1;
        h->k.out_time = t;
    }
    const u32 may_return = out_of_box && !h->k.picks && t - h->k.out_time < RETURN_MS;
    const u32 back = (was_out || h->k.regrid) && !h->k.out && !h->k.picks; /* look for it around the place it comes in at */
    const u32 wait = mode && h->k.picks && (h->k.lost || h->k.leaving) && fast && !fresh && have && t - h->k.lost_time < WAIT_MS;
    const u32 quick = felt && mag(mx) + mag(my) > 64; /* more than a quarter of a square since the last record */

    if (!mode) {
        act = fresh ? A_START : A_STOCK;
    } else if (!have) {
        act = A_BLIND;                  /* nothing measured: stock's own way out */
    } else if (wait && !out_of_box && out_of(h->k.square, cols, n / cols) < EDGE && usable(f, h->k.square) && mag(tgt(f, h->k.square) - h->k.target) <= 5 * unit) {
        act = A_KEEP;                   /* there it is again */
        use = h->k.square;
        h->k.picks = 0;
        h->k.lost = h->k.leaving = 0;
    } else if (wait) {                  /* let go in a sweep: choose when that is over */
        act = A_HOLD;
        open = 1;
        held = h->k.target;
        use = closest(f, n, cols, (n / cols) / 2u * cols + cols / 2u, area);
    } else if (h->k.picks) {
        act = A_START;
        use = first(h, f, n, unit, cols, fresh ? NONE : h->k.square, h->k.lost ? h->k.lost_at : NONE, h->k.leaving);
        const u32 part = h->strips_known && !h->k.lost && !h->k.leaving && use != NONE ? first_strips(h, f, n, cols, fresh ? NONE : h->k.square, unit) : NONE;
        if (part != NONE) {
            place = part;
            open = 1;
            held = h->near_at[part];
            use = closest(f, n, cols, part, area);
        }
        if (!h->k.lost && !h->k.leaving && !h->k.looks) { /* once in a half-press */
            const s32 there = glimpse(h, f, n, unit, cols, n / cols, use);
            if (there != LOST) {
                h->k.look_at = there;
                h->k.looks = 1;
            }
        }
        if (h->k.place && !h->k.lost && !h->k.leaving && !h->k.looks && h->k.waits < 4u) { /* the squares still lie around the last subject: see the whole frame first */
            h->k.waits++;
            h->k.picks = 1;
        }
        s32 more = LOST;
        if (h->k.looks > 1u && h->k.looks < LOOK_FOR && !h->k.look_more && mag(f->lens - h->k.look_at) <= 5 * unit && cols >= 7u && n / cols >= 7u)
            more = farther_on(h, f, unit, cols, n / cols);
        if (more != LOST) {
            h->k.look_at = more;
            h->k.look_more = 1;
        }
        if (h->k.looks && h->k.looks < LOOK_FOR) { /* the lens goes there first; then choose as always */
            const s32 now = f->lens;
            const u32 stuck = h->k.looks > 2u && mag(now - h->k.look_lens) <= unit; /* it does not get there: the end of its way */
            h->k.look_lens = now;
            if (h->k.looks > 1u && (stuck || mag(now - h->k.look_at) <= 5 * unit)) {
                h->k.looks = LOOK_FOR;
            } else {
                place = (n / cols) / 2u * cols + cols / 2u;
                open = 1;
                held = h->k.look_at;
                use = closest(f, n, cols, place, area);
                h->k.picks = 1;            /* the choice has not begun */
                h->k.looks++;
            }
        }
    } else {
        const s32 step = h->k.trend >= 2u || h->k.misses ? lim((s32)((int64_t)h->k.speed * (s32)dt / 1000), 5 * unit) : 0;
        const s32 want = quick ? h->k.target : h->k.target + step; /* no speed while the camera turns: a square half on it only looks like moving away */
        s32 gate = felt ? lim(5 * unit + mag(step) / 2 + (s32)h->k.misses * unit / 2, 7 * unit) : lim(5 * unit + mag(step) / 2 + (s32)h->k.misses * unit, 10 * unit);
        u32 there = NONE;           /* where a pan took the lock's place */
        if (h->k.ref_age != NONE && !felt) {
            slid = slide(h->ref, h->seen_now, n, cols, unit, 67, &dx, &dy, LOST);
            s32 qx, qy;             /* since ref[]; that starts anew below */
            if (slid && slide(h->ref, h->seen_now, n, cols, unit, 67, &qx, &qy, h->k.target)) {
                h->k.quick_x += qx;
                h->k.quick_y += qy;
            }
            if (slid)
                there = shifted(h->k.ref_square, dx, dy, n, cols);
        }
        const u32 all = usable(f, h->k.square) && mag(tgt(f, h->k.square) - want) <= gate;
        const s32 partly = all || out_of_box ? LOST : run_at(h, h->k.square, want, 4 * unit); /* some strips still have it */
        const u32 stays = all || partly != LOST;
        if (slid && there != NONE && !(stays && (!usable(f, there) || mag(tgt(f, there) - want) > 8 * unit ||
                                                 unlike(h, there, n, cols, unit) > unlike(h, h->k.square, n, cols, unit)))) {
            h->k.square = h->k.home = there;  /* search and hold from there */
            h->k.moved = 0;
        } else if (!usable(f, h->k.square) || stays) {
            /* The square measures nothing: a dropout, the subject is still there. It measures something else: the
             * subject moved in the frame, look wider at once. */
            h->k.moved = 0;
        } else {
            h->k.moved++;
        }
        gone = (slid && there == NONE && !stays) || (out_of_box && !may_return); /* the pan took it out of the box */
        /* The gyro knows where it is: gone for a record or two, it is between two squares, and what has its distance farther off is another
         * thing at that distance. */
        const s32 reach = back ? 3 : felt && h->k.moved && h->k.moved <= PATIENCE ? 1 : h->k.moved ? 2 + (s32)h->k.misses : 1 + (s32)(h->k.misses / (mode >= 2u ? 4u : 2u));
        if (h->k.moved && !felt)          /* with the gyro its place is known: no need to take what is only roughly at its distance */
            gate = lim(8 * unit + mag(step) / 2 + (s32)h->k.misses * unit, 12 * unit);
        const s32 close = h->k.moved || slid || quick || back || h->k.misses >= 3u ? gate : 3 * unit; /* else, to move at once, the distance must match well */
        use = best(f, n, want, close, unit, cols, h->k.square, reach, &near);
        if (!out_of_box && usable(f, h->k.square) && mag(tgt(f, h->k.square) - want) <= gate)
            use = h->k.square;
        if (!h->k.moved && !slid && h->k.since < HOME && usable(f, h->k.home) && mag(tgt(f, h->k.home) - want) <= 3 * unit)
            use = h->k.home;
        if (felt && quick && !out_of_box && (use == NONE || mag(tgt(f, use) - h->k.firm_at) > WHOLLY * unit)) {
            u32 other = NONE;
            s32 cost = 0x7fffffff;
            for (u32 a = 0; a < n; ++a) {
                const s32 x = mag((s32)(a % cols) - (s32)(h->k.square % cols)), y = mag((s32)(a / cols) - (s32)(h->k.square / cols));
                const s32 off = usable(f, a) ? mag(tgt(f, a) - h->k.firm_at) : 0x7fff;
                if (x > 1 || y > 1 || off > WHOLLY * unit || off + unit * (x + y) >= cost)
                    continue;
                cost = off + unit * (x + y);
                other = a;
            }
            if (other != NONE)
                use = other;            /* the square is half on it: the one beside it is wholly on it */
        }
        if (felt && quick && use != NONE && mag(tgt(f, use) - h->k.firm_at) > CREEP * unit)
            use = NONE;                 /* half the subject, half what is behind it, and a little more of that each time */
        if (out_of_box)
            use = NONE;                 /* what has that distance in the box now is something else */
        if (partly != LOST && (use == NONE || use == h->k.square || mag(tgt(f, use) - want) > 2 * unit)) {
            act = A_KEEP;
            place = h->k.square;
            open = 1;
            held = partly;
            use = closest(f, n, cols, h->k.square, area);
        } else if (use != NONE) {
            act = A_KEEP;
        } else if (may_return) {
            act = A_HOLD;
            open = 1;
            held = h->k.target;
            use = closest(f, n, cols, h->k.square, area);
        } else {
            const u32 c = in_front(f, n, want, gate, cols, h->k.square), front = c != NONE;
            h->k.votes = front == h->k.front ? h->k.votes + 1u : 1u;
            h->k.front = front;
            if (front && h->k.votes >= (mode >= 2u ? 5u : 3u)) {
                act = A_SWITCH;
                use = c;
            } else if (h->k.misses + 1u >= (gone || (h->k.moved && !near) ? (mode >= 2u ? 6u : 3u) : mode >= 2u ? 16u : 8u)) {
                act = A_SWITCH;
                again = 1;
                /* around the last place, unless that is far out */
                h->k.lost_at = out_in_frame(h, h->k.square, cols, n / cols) < 60 ? h->k.square : NONE;
                use = first(h, f, n, unit, cols, NONE, h->k.lost_at, 0);
            } else {
                act = A_HOLD;
                open = 1;
                held = want;
                use = closest(f, n, cols, h->k.square, area);
            }
        }
    }

    if (mode && !h->k.picks && !may_return && (act == A_KEEP || act == A_HOLD)) {
        const s32 o = out_in_frame(h, act == A_KEEP && place == NONE ? use : h->k.square, cols, n / cols);
        const s32 mc = cols > 1u ? (s32)(cols / 2u) : 1, mr = n / cols > 1u ? (s32)(n / cols / 2u) : 1;
        const s32 px = h->k.pan_x + h->k.quick_x, py = h->k.pan_y + h->k.quick_y;
        /* With the gyro the place is known: it stays until the subject has been out of the box for RETURN_MS. */
        const u32 away = !felt && o >= AWAY && (100 * mag(px) >= 60 * mc || 100 * mag(py) >= 60 * mr);
        /* fully turned away: at once */
        h->k.edge = away && (100 * mag(px) >= 100 * mc || 100 * mag(py) >= 100 * mr) ? 6u : away ? h->k.edge + 2u : act == A_KEEP && o >= EDGE && (!felt || !quick) && o >= h->k.from_out + 40 ? h->k.edge + 1u : 0u;
        if (gone)
            h->k.edge += 3u;
        if (h->k.edge >= (mode >= 2u ? 6u : 3u)) {
            h->k.left_target = h->k.target;
            const u32 c = first(h, f, n, unit, cols, NONE, NONE, 1);
            if (c != NONE) {
                act = A_SWITCH;
                again = 1;
                open = 0;
                place = NONE;
                use = c;
            }
        }
    }

    if (act == A_SWITCH || act == A_HOLD)
        place = NONE;
    if (again && fast && act == A_SWITCH) { /* not now, the picture is blurred: see `wait` */
        act = A_HOLD;
        open = 1;
        held = h->k.target;
        use = closest(f, n, cols, (n / cols) / 2u * cols + cols / 2u, area);
    }
    h->k.lit = use;
    const u32 own = place != NONE ? place : use; /* where the lock is */
    h->now = (struct FM_SubjectHoldTurn){.chosen = 1u, .use = use, .act = act, .own = own, .place = place, .again = again, .slid = slid, .have = have, .fresh = fresh, .mode = mode, .wait = wait, .may_return = may_return, .quick = quick, .felt = (u32)felt, .was_square = was_square, .dt = dt, .mx = mx, .my = my, .with_x = with_x, .with_y = with_y};
    choice->square = use;
    choice->carries = open;
    choice->distance = lim(held, 0x7ffe);
    return 1;
}

int FM_SubjectHold_learn(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, int32_t got, uint32_t accepted)
{
    const struct FM_SubjectHoldTurn w = h->now;
    if (!w.chosen)
        return 0;
    const u32 act = w.act, own = w.own, place = w.place, again = w.again, slid = w.slid, have = w.have, fresh = w.fresh, mode = w.mode, wait = w.wait, may_return = w.may_return, quick = w.quick, felt = w.felt, was_square = w.was_square, dt = w.dt;
    const s32 mx = w.mx, my = w.my, with_x = w.with_x, with_y = w.with_y;
    const u32 n = f->count, cols = f->cols, t = f->time;
    const u16 seq = f->seq;
    const s32 scale = f->scale, unit = scale;
    int steer = 0;
    if (mode && fresh && !have) {
        h->k.on = 0; /* nothing measured yet: the next record is the first */
    } else if (accepted && act != A_BLIND) {
        if (wait && act == A_HOLD) {
            h->k.speed = 0;
            h->k.picks = 1u;
        } else if (may_return) {
            h->k.speed = 0;
            h->k.misses = 0;
        } else if (act == A_HOLD) {
            h->k.speed = h->k.moved ? h->k.speed * 7 / 8 : h->k.speed / 2; /* a moving subject keeps moving */
            h->k.misses++;
        } else {
            const s32 change = got - h->k.target;
            h->k.trend = act == A_KEEP && mag(change) > unit && (!h->k.trend || (change ^ h->k.last_move) >= 0) ? h->k.trend + 1u : 0u;
            h->k.last_move = change;
            if (act == A_KEEP && dt) {
                const s32 v = lim((s32)((int64_t)(got - h->k.target) * 1000 / (s32)dt), 400 * scale);
                h->k.speed += (v - h->k.speed) * 2 / 5;
            } else {
                h->k.speed = 0;
            }
            h->k.misses = h->k.votes = 0;
            if (act != A_KEEP || h->k.moved || h->k.since >= HOME) {
                h->k.home = own == h->k.square || act != A_KEEP || h->k.moved ? own : h->k.square;
                h->k.since = 0;
            } else if (own == h->k.home) {
                h->k.since = 0;
            } else {
                h->k.since++;
            }
            if (felt && act == A_KEEP && own < 0x75u) { /* what was measured corrects the place, half way */
                h->k.fx = lim((h->k.fx + ((s32)(h->k.square % cols) - (s32)(own % cols)) * 256) / 2, 128);
                h->k.fy = lim((h->k.fy + ((s32)(h->k.square / cols) - (s32)(own / cols)) * 256) / 2, 128);
            } else {
                h->k.fx = h->k.fy = 0;
            }
            h->k.square = own < 0x75u ? own : (f->rows / 2u) * cols + cols / 2u;
        }
        if (act == A_START && mode) {
            if ((h->k.picks >= 3u && mag(got - f->lens) <= 5 * unit) || h->k.picks >= 6u)
            {
                h->k.picks = 0;            /* chosen */
                h->k.leaving = 0;
                h->k.from_out = out_in_frame(h, h->k.square, cols, n / cols);
                h->k.pan_x = h->k.pan_y = h->k.pan_fx = h->k.pan_fy = 0;
            }
            else
                h->k.picks++;
        }
        if (again)
        {
            h->k.lost = h->k.edge < (mode >= 2u ? 6u : 3u); /* else from the middle */
            h->k.leaving = !h->k.lost;
            h->k.picks = 1u;
            h->k.lost_time = t;
            h->k.edge = 0;
        }
        if (mode == 1u && h->k.calm >= 4u && act == A_KEEP && !h->k.moved && !h->k.picks && !h->k.out && place == NONE && own == h->k.square && (felt || !slid)) {
            const u32 b = flow(h, f, h->k.square, got, unit, n, cols);
            if (b != h->k.square) {
                h->k.square = h->k.home = b;
                h->k.since = 0;
                h->k.fx = h->k.fy = 0;
                h->k.ref_age = NONE;
            }
        }
        /* the subject itself may come nearer: what flow() compares with follows slowly */
        h->k.flow_at = act == A_KEEP ? h->k.flow_at + lim(got - h->k.flow_at, unit) / 2 : act == A_HOLD ? h->k.flow_at : got;
        h->k.firm_at = act == A_KEEP ? h->k.firm_at + (got - h->k.firm_at) / (quick ? 8 : 2) : act == A_HOLD ? h->k.firm_at : got;
        h->k.target = got;
        h->k.time = t;
        h->k.seq = seq;
        h->k.on = 1;
        h->k.cols = cols;
        h->k.rows = n / cols;
        if (mode && n <= 117u)
            find_box(h, fresh || act == A_SWITCH || h->k.out, (u32)felt, mx, my, h->k.target, unit, n, cols);
        if (mode && n <= 117u)
            gather(h, fresh || act == A_START || act == A_SWITCH || !cols || h->k.regrid, (s32)(h->k.square % cols) - (s32)(was_square % cols) - with_x,
                   (s32)(h->k.square / cols) - (s32)(was_square / cols) - with_y, h->k.target, unit, n, cols);
        /* A pan of less than a square per record adds up until it shows; then start again from here. */
        if (act == A_SWITCH && !again) {
            h->k.from_out = out_in_frame(h, h->k.square, cols, n / cols);
            h->k.pan_x = h->k.pan_y = h->k.pan_fx = h->k.pan_fy = 0;
        }
        if (mode && !h->k.picks) {
            if (h->k.ref_age == NONE || h->k.ref_age >= 8u || slid || h->k.square != h->k.ref_square) {
                if (4u * have >= n || h->k.ref_age == NONE)
                    remember(h, n);
            } else {
                h->k.ref_age++;
            }
        }
        steer = mode != 0u;
    }
    if (mode)
        h->k.aim = aim(h, act, t, fresh ? 0u : dt, felt, n, cols);
    return steer;
}

uint32_t FM_SubjectHold_lit(const struct FM_SubjectHold *h, uint32_t mode, const uint32_t at[2], uint32_t squares[FM_SUBJECT_HOLD_LIT][2])
{
    if (!h->k.on || !mode || h->k.cols * h->k.rows < 2u || h->k.lit >= 0x75u || h->k.square >= 0x75u)
        return 0u;
    if (h->k.picks && (h->k.lost || h->k.leaving)) { /* choosing again: one calm square in the middle; a group means locked */
        const u32 only = h->k.rows / 2u * h->k.cols + h->k.cols / 2u;
        const u32 x = at[0] + only % h->k.cols - h->k.lit % h->k.cols, y = at[1] + only / h->k.cols - h->k.lit / h->k.cols;
        if (x < 13u && y < 9u) {
            squares[0][0] = x;
            squares[0][1] = y;
            return 1u;
        }
    }
    if (h->k.out && !h->k.picks) { /* it left the box: one square where it did */
        const u32 x = at[0] + h->k.square % h->k.cols - h->k.lit % h->k.cols, y = at[1] + h->k.square / h->k.cols - h->k.lit / h->k.cols;
        if (x < 13u && y < 9u) {
            squares[0][0] = x;
            squares[0][1] = y;
            return 1u;
        }
    }
    /* The subject: every square of its group (gather()), the lock's own first. */
    const s32 left = (s32)at[0] - (s32)(h->k.lit % h->k.cols), top = (s32)at[1] - (s32)(h->k.lit / h->k.cols);
    const s32 cx = (s32)(h->k.square % h->k.cols), cy = (s32)(h->k.square / h->k.cols);
    u32 kept = 0, others = 0;
    for (u32 o = 0; o < GROUP * GROUP; ++o)
        others += h->shown[o];
    for (s32 far = h->own_off && others ? 1 : 0; far <= 2 * REACH_LIT * REACH_LIT && kept < MOST_LIT; ++far) /* the closest first */
        for (u32 o = 0; o < GROUP * GROUP && kept < MOST_LIT; ++o) {
            const s32 dx = (s32)(o % GROUP) - REACH_LIT, dy = (s32)(o / GROUP) - REACH_LIT, x = cx + dx, y = cy + dy;
            if (dx * dx + dy * dy != far || (far && !h->shown[o]) || x < 0 || y < 0 || x >= (s32)h->k.cols || y >= (s32)h->k.rows ||
                left + x < 0 || left + x > 12 || top + y < 0 || top + y > 8)
                continue;
            squares[kept][0] = (u32)(left + x);
            squares[kept][1] = (u32)(top + y);
            ++kept;
        }
    if (!kept) {                        /* the others are outside the box */
        const s32 x = left + cx, y = top + cy;
        if (x < 0 || y < 0 || x > 12 || y > 8)
            return 0u;
        squares[kept][0] = (u32)x;
        squares[kept++][1] = (u32)y;
    }
    /* A record shows the picture of some time ago; put the squares where that part of the picture is now. */
    const s32 ax = whole(h->k.vx * LEAD_MS / 1000), ay = whole(h->k.vy * LEAD_MS / 1000);
    if (ax || ay) {
        u32 in = 0;
        for (u32 i = 0; i < kept; ++i) {
            const s32 x = (s32)squares[i][0] + ax, y = (s32)squares[i][1] + ay;
            in += x >= left && x < left + (s32)h->k.cols && y >= top && y < top + (s32)h->k.rows;
        }
        if (in == kept)                 /* all still in the box */
            for (u32 i = 0; i < kept; ++i) {
                squares[i][0] = (u32)((s32)squares[i][0] + ax);
                squares[i][1] = (u32)((s32)squares[i][1] + ay);
            }
    }
    return kept;
}

/* Stock's guess may go as far as the lock saw the subject move, and a little: 3 step scales and what its speed makes in 0.2 s. */
#define GUESS_MS 200
int FM_SubjectHold_refusesGuess(const struct FM_SubjectHold *h, uint32_t mode, uint32_t time, int32_t guess, int32_t scale)
{
    return h->k.on && mode && h->k.time == time && mag(guess) > 3 * scale + mag(h->k.speed) * GUESS_MS / 1000;
}

void FM_SubjectHold_rest(struct FM_SubjectHold *h, const int32_t turn[2])
{
    (void)rate_of(h, turn, 0);
    (void)rate_of(h, turn, 1);
}
