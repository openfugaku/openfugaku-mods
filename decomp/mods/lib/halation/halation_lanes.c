/* HALATION on several processors (include/fm_halation_lanes.h), for a body with lanes to share the picture between.
 * One compile unit with the plain engine: the tile set-up, the mask's steps and the geometry are the plain ones, so
 * only the two pixel loops and the sharing out are written here. */
#define FM_HALO_TILE_CHOICE
#include "xpp/halation_regs.c"
#include "fm_halation_lanes.h"

#define LINE 64u
#define LIGHT_ROWS 4u                   /* rows of cells a lane takes at a time for the light */
#define TABLE_PARTS 4u                  /* parts the turned table is made in, beside the extraction */

/* ---- The pixel loops: arch/arm32/lanes.S, or their models. ---- */

#if defined(__arm__)
void FM_haloExtractRow(const u32 *row, u32 *sum_e, u32 *sum_b, u32 cells, u32 words, const u32 *table);
void FM_haloTile(u32 *row, u32 stride, u32 rows, u32 pairs, const unsigned char *light, struct tile_walk *w);
#else
static void FM_haloExtractRow(const u32 *row, u32 *sum_e, u32 *sum_b, u32 cells, u32 words, const u32 *table)
{
    for (; cells; --cells, row += words, ++sum_e, ++sum_b) {
        u32 sum = 0, i;
        for (i = 0; i < words; ++i)
            sum += table[row[i] & 255] + table[row[i] >> 8 & 255];
        if (sum >> 16)
            x70_halo_extract_row(row, sum_e, sum_b, 1, words, table);
        else
            *sum_b += sum;
    }
}

static u32 folded(u32 n) { return (n ^ n >> 16) & 65535; }

static void FM_haloTile(u32 *row, u32 stride, u32 rows, u32 pairs, const unsigned char *add, struct tile_walk *w)
{
    const struct FM_HaloLight *light = (const void *)add;
    u32 *dither = light->dither + 64 - 2 * pairs, i, k;
    if (!pairs)
        return;
    for (i = 0; i < 2 * pairs; ++i)
        dither[i] = folded(w->xh + i * 0x1f123bb5u);
    for (; rows; --rows, row = (u32 *)((unsigned char *)row + stride)) {
        s32 h[4], b = w->b + 32768, c = w->c + 32768;
        u32 yf = folded(w->yh);
        h[0] = w->v[0][0];
        for (k = 1; k < 4; ++k)
            h[k] = w->v[k][0] >> w->carry[k - 1];
        for (k = 0; k < 4; ++k)
            STEP(w->v[k]);
        w->b += w->db; w->c += w->dc;
        for (i = 0; i < w->skip; ++i) { STEP(h); STEP(h); b += w->sb; c += w->sr; }
        for (i = 0; i < pairs; ++i, b += w->sb, c += w->sr) {
            u32 pixel = row[i], d0, d1, sum, code;
            code = clip8(((h[0] >> 7) + (s32)(dither[2 * i] ^ yf)) >> 16);
            STEP(h);
            d0 = light->added[code << 8 | (pixel & 255)];
            code = clip8(((h[0] >> 7) + (s32)(dither[2 * i + 1] ^ yf)) >> 16);
            STEP(h);
            d1 = light->added[code << 8 | (pixel >> 8 & 255)];
            sum = d0 + d1;
            if (sum)
                row[i] = ((pixel + d0 + (d1 << 8)) & 0xffff) |
                    clip8((s32)(pixel >> 16 & 255) + (((s32)sum * (b >> 16) + 256) >> 9)) << 16 |
                    clip8((s32)(pixel >> 24) + (((s32)sum * (c >> 16) + 256) >> 9)) << 24;
        }
        w->sb += w->dsb; w->sr += w->dsr;
        w->yh += 0x5f356495u;
    }
}
#endif

/* The set-up's tile loop: the lane's own, which also notes how far the lit tiles of the row reach. */
static void lane_tile(u32 *row, u32 stride, u32 rows, u32 pairs, const unsigned char *add, struct tile_walk *w)
{
    struct FM_HaloLane *own = (struct FM_HaloLane *)(address)add;
    if (row < own->from) own->from = row;
    if (row + pairs > own->to) own->to = row + pairs;
    FM_haloTile(row, stride, rows, pairs, (const unsigned char *)&own->light, w);
}

/* ---- The block. ---- */

struct room { address at; };

static void *take(struct room *room, u32 bytes)
{
    address at = room->at;
    room->at += (bytes + LINE - 1) & ~(LINE - 1);
    return (void *)at;
}

/* Every part of the block from `at`; the end. The dither blocks come first after the struct, on their boundary. */
static address lay_out(struct FM_HaloLanes *l, address at, u32 copy_bytes)
{
    struct room room = {at + ((sizeof *l + FM_HALO_LANES_ALIGN - 1) & ~(FM_HALO_LANES_ALIGN - 1))};
    u32 cells = l->columns * l->rows, k;
    unsigned char *added;
    for (k = 0; k < FM_HALO_LANES; ++k)
        l->lane[k].light.dither = take(&room, 256);
    added = take(&room, 65536);
    for (k = 0; k < FM_HALO_LANES; ++k) {
        l->lane[k].light.added = added;
        l->lane[k].accumulators = take(&room, l->columns * 8);
        l->lane[k].setup = take(&room, sizeof(struct composite_setup));
        l->lane[k].copy = copy_bytes ? take(&room, copy_bytes) : 0;
    }
    for (k = 0; k < 4; ++k)
        l->workspace.plane[k] = take(&room, cells * 2);
    l->core = take(&room, cells * 2);
    l->halo_temporary = take(&room, cells * 2);
    l->core_temporary = take(&room, cells * 2);
    for (k = 0; k < 3; ++k)
        l->spread_columns[k] = take(&room, l->columns * 4);
    l->workspace.columns = l->spread_columns[0];
    l->workspace.cells = cells;
    l->workspace.column_capacity = l->columns;
    return room.at;
}

static u32 copy_bytes(const struct x70_halo_raster *p, const struct x70_halo_tables *t, int check)
{
    return check ? t->config.reduction * p->stride : 0;
}

unsigned int FM_HaloLanes_bytes(const struct x70_halo_raster *p, const struct x70_halo_tables *t, int check)
{
    struct FM_HaloLanes l;
    if (x70_halo_cells(p, t, &l.columns, &l.rows))
        return 0;
    return (u32)lay_out(&l, 0, copy_bytes(p, t, check));
}

struct FM_HaloLanes *FM_HaloLanes_open(const struct x70_halo_raster *p, const struct x70_halo_tables *t, void *block,
    unsigned int bytes, int check, void (*written)(void *row, unsigned int bytes))
{
    struct FM_HaloLanes *l = block;
    u32 need = FM_HaloLanes_bytes(p, t, check), k;
    if (!l || !need || need > bytes || ((address)block & (FM_HALO_LANES_ALIGN - 1)))
        return 0;
    l->raster = *p;
    l->tables = t;
    l->checking = check != 0;
    l->written = written;
    (void)x70_halo_cells(p, t, &l->columns, &l->rows);
    (void)lay_out(l, (address)block, copy_bytes(p, t, check));
    if (x70_halo_extract(p, t, &l->workspace, 0, 0, l->lane[0].accumulators))
        return 0;
    for (k = 0; k < FM_HALO_LANES; ++k) {
        struct composite_setup *s = l->lane[k].setup;
        l->lane[k].lit = l->lane[k].bad = 0;
        composite_begin(s, t, &l->workspace);
        if (k)
            *s = *(struct composite_setup *)l->lane[0].setup;
        else
            composite_setup(s, t->config.reduction);
        s->tile = lane_tile;
        s->add = (const unsigned char *)&l->lane[k];
    }
    return l;
}

/* ---- The passes. A crew's job is the block's struct and, for the tile rows, the first one and the pixel it is drawn from. ---- */

struct shared { struct FM_HaloLanes *l; u32 first, x0; };

static int share(struct FM_HaloLanes *l, const struct FM_RowCrew *crew, FM_RowWork work, u32 first, u32 rows)
{
    struct shared job = {l, first, 0};
    return !rows || crew->run(crew, work, &job, sizeof job, rows);
}

/* A quarter of the add table turned round. */
static void turn_table(const struct FM_HaloLanes *l, u32 part)
{
    unsigned char *out = (unsigned char *)l->lane[0].light.added + part * (65536 / TABLE_PARTS);
    u32 code, y;
    for (code = part * (256 / TABLE_PARTS); code < (part + 1) * (256 / TABLE_PARTS); ++code) {
        const unsigned char *in = &l->tables->add[0][code];
        for (y = 0; y < 256; ++y, in += 256)
            *out++ = *in;
    }
}

/* One row of cells: x70_halo_extract's sums and planes. The last column, when it is cut, goes through the same loop as
 * one narrower cell if it has an even number of pairs, which is the loop's step. */
static void extract_cells(const struct FM_HaloLanes *l, u32 *sums, u32 by)
{
    const struct x70_halo_raster *p = &l->raster;
    const struct x70_halo_tables *t = l->tables;
    u32 mw = l->columns, r = t->config.reduction, full_cells = p->width / r, pairs = (p->width - full_cells * r) / 2;
    u32 y_end = by * r + r > p->height ? p->height : by * r + r, y, bx, x;
    u32 *sum_e = sums, *sum_b = sums + mw;
    if (pairs & 1) {                    /* the plain loop for an odd one */
        (void)x70_halo_extract(p, t, &l->workspace, by, 1, sums);
        return;
    }
    for (bx = 0; bx < 2 * mw; ++bx) sums[bx] = 0;
    for (y = by * r; y < y_end; y += 2) {
        const u32 *row = (const u32 *)(p->data + y * p->stride);
        FM_haloExtractRow(row, sum_e, sum_b, full_cells, r >> 1, t->extract);
        if (pairs)
            FM_haloExtractRow(row + full_cells * (r >> 1), sum_e + full_cells, sum_b + full_cells, 1, pairs, t->extract);
    }
    y = (y_end - by * r + 1) >> 1;
    x = by * mw;
    for (bx = 0; bx < mw; ++bx) {
        u32 n = y * (bx < full_cells ? r : 2 * pairs);
        l->workspace.plane[0][x + bx] = (u16)((sum_e[bx] << EXCESS_BITS) / n);
        l->workspace.plane[1][x + bx] = (u16)((sum_b[bx] << 8) / n);
    }
}

static void extract_rows(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    const struct FM_HaloLanes *l = ((const struct shared *)job)->l;
    for (; first < last && FM_RowLane_live(lane); ++first)
        if (first < l->rows)
            extract_cells(l, l->lane[lane->index].accumulators, first);
        else
            turn_table(l, first - l->rows);
}

int FM_HaloLanes_extract(struct FM_HaloLanes *l, const struct FM_RowCrew *crew)
{
    return share(l, crew, extract_rows, 0, l->rows + TABLE_PARTS);
}

#if FM_HALATION_EVEN
static void gather_rows(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    const struct FM_HaloLanes *l = ((const struct shared *)job)->l;
    const struct even m = even_places(&l->workspace, l->columns, l->rows);
    for (; first < last && FM_RowLane_live(lane); ++first)
        even_gather(&l->raster, l->tables, &m, first, first + 1);
}

static void weigh_rows(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    const struct FM_HaloLanes *l = ((const struct shared *)job)->l;
    const struct even m = even_places(&l->workspace, l->columns, l->rows);
    for (; first < last && FM_RowLane_live(lane); ++first) {
        u32 y = first * LIGHT_ROWS;
        even_weigh(l->tables, &m, y, y + LIGHT_ROWS < l->rows ? y + LIGHT_ROWS : l->rows);
    }
}

int FM_HaloLanes_source(struct FM_HaloLanes *l, const struct FM_RowCrew *crew)
{
    const struct even m = even_places(&l->workspace, l->columns, l->rows);
    if (even_begin(l->tables, &m)) {
        if (!share(l, crew, gather_rows, 0, m.bh)) return -1;
        even_maps(l->tables, &m, l->workspace.columns);
        if (!share(l, crew, weigh_rows, 0, (l->rows + LIGHT_ROWS - 1) / LIGHT_ROWS)) return -1;
    }
    return mask_source(&l->raster, l->tables, &l->workspace, &l->spreads, 1) > 0;
}
#else
int FM_HaloLanes_source(struct FM_HaloLanes *l, const struct FM_RowCrew *crew)
{
    (void)crew;
    return x70_halo_mask_source(&l->raster, l->tables, &l->workspace, &l->spreads) > 0;
}
#endif

/* Red -> plane 1 (temporary 2), halo -> plane 3, core -> its own plane: all three read plane 0. */
static void spread_rows(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    const struct FM_HaloLanes *l = ((const struct shared *)job)->l;
    unsigned short *const *plane = l->workspace.plane;
    for (; first < last && FM_RowLane_live(lane); ++first)
        x70_halo_spread(&l->spreads, first, plane[0],
            first == X70_HALO_SPREAD_CORE ? l->core : first == X70_HALO_SPREAD_HALO ? plane[3] : plane[1],
            first == X70_HALO_SPREAD_CORE ? l->core_temporary : first == X70_HALO_SPREAD_HALO ? l->halo_temporary : plane[2],
            l->spread_columns[first]);
}

int FM_HaloLanes_spread(struct FM_HaloLanes *l, const struct FM_RowCrew *crew)
{
    return share(l, crew, spread_rows, 0, 3);
}

/* LIGHT_ROWS rows of cells as a frame of their own: x70_halo_mask_light clears what lies outside the spreads'
 * rectangle in the rows it is given. */
static void light_rows(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    struct FM_HaloLanes *l = ((const struct shared *)job)->l;
    const struct x70_halo_spreads *s = &l->spreads;
    for (; first < last && FM_RowLane_live(lane); ++first) {
        u32 y = first * LIGHT_ROWS, end = y + LIGHT_ROWS < l->rows ? y + LIGHT_ROWS : l->rows, at = y * s->stride;
        u32 y0 = s->y0 > y ? s->y0 : y, y1 = s->y1 < end ? s->y1 : end;
        struct x70_halo_spreads band = *s;
        struct x70_halo_workspace w = l->workspace;
        band.rows = end - y;
        band.y0 = y0 < y1 ? y0 - y : 0;
        band.y1 = y0 < y1 ? y1 - y : 0;
        w.plane[2] += at;
        l->lane[lane->index].lit += (u32)x70_halo_mask_light(l->tables, &w, &band, l->core + at,
            l->workspace.plane[3] + at, l->workspace.plane[1] + at);
    }
}

int FM_HaloLanes_light(struct FM_HaloLanes *l, const struct FM_RowCrew *crew)
{
    u32 k, lit = 0;
    int done = share(l, crew, light_rows, 0, (l->rows + LIGHT_ROWS - 1) / LIGHT_ROWS);
    for (k = 0; k < FM_HALO_LANES; ++k) {
        lit += l->lane[k].lit;
        l->lane[k].lit = 0;
    }
    return done ? (int)lit : -1;
}

/* Words from one place to another; `differ` counts the bytes changed there. */
static u32 put_words(u32 *to, const u32 *from, u32 words)
{
    u32 differ = 0;
    for (; words; --words, ++to, ++from) {
        u32 x = *to ^ *from;
        if (x) {
            differ += !!(x & 255) + !!(x >> 8 & 255) + !!(x >> 16 & 255) + !!(x >> 24);
            *to = *from;
        }
    }
    return differ;
}

static void composite_rows(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    const struct shared *shared = job;
    struct FM_HaloLanes *l = shared->l;
    struct FM_HaloLane *own = &l->lane[lane->index];
    const struct x70_halo_raster *p = &l->raster;
    u32 r = l->tables->config.reduction, ti;
    for (; first < last && FM_RowLane_live(lane); ++first) {
        s32 top;
        u32 ys, ye, y, lit, x0 = first ? 0 : shared->x0;
        unsigned char *rows;
        ti = shared->first + first;
        top = (s32)(ti * r) - (s32)(r / 2);
        ys = top < 0 ? 0 : (u32)top;
        ye = top + (s32)r > (s32)p->height ? p->height : (u32)(top + (s32)r);
        if (ys >= ye || x0 >= p->width)
            continue;
        rows = p->data + ys * p->stride;
        if (l->checking)
            for (y = 0; y < ye - ys; ++y)
                (void)put_words((u32 *)(own->copy + y * p->stride), (const u32 *)(rows + y * p->stride), p->width / 2);
        own->from = (u32 *)(rows + p->width * 2);
        own->to = (u32 *)rows;
        lit = composite_tile_row(p, l->tables, l->workspace.plane[2], l->columns, l->rows, own->setup, ti, ys, ye, rows + x0 * 2,
            x0, p->width, 0, 0, 0);
        if (l->checking) {
            u32 bad = 0;
            (void)x70_halo_composite_rows(p, l->tables, &l->workspace, ys, ye - ys, own->copy + x0 * 2, x0, p->width, 0);
            for (y = 0; y < ye - ys; ++y)
                bad += put_words((u32 *)(rows + y * p->stride), (const u32 *)(own->copy + y * p->stride), p->width / 2);
            own->bad += bad;
            if (bad) {
                own->from = (u32 *)rows;
                own->to = (u32 *)(rows + p->width * 2);
            }
        }
        if (l->written && own->from < own->to)
            for (y = 0; y < ye - ys; ++y)
                l->written((unsigned char *)own->from + y * p->stride, (u32)((address)own->to - (address)own->from));
        own->lit += lit;
    }
}

int FM_HaloLanes_compositeFrom(struct FM_HaloLanes *l, const struct FM_RowCrew *crew, unsigned int first, unsigned int column,
    unsigned int end)
{
    u32 r = l->tables->config.reduction;
    struct shared job = {l, first, column ? column * r - r / 2 : 0};         /* the tile's left edge */
    if (end > l->rows + 1)
        end = l->rows + 1;
    return first >= end || crew->run(crew, composite_rows, &job, sizeof job, end - first);
}

int FM_HaloLanes_composite(struct FM_HaloLanes *l, const struct FM_RowCrew *crew, unsigned int first, unsigned int end)
{
    return FM_HaloLanes_compositeFrom(l, crew, first, 0, end);
}

/* The set-up's tile loop when only the start values are wanted. */
struct noted { const u32 *row; struct FM_HaloTileStart *out; u32 count, most; };

static void note_tile(u32 *row, u32 stride, u32 rows, u32 pairs, const unsigned char *add, struct tile_walk *w)
{
    struct noted *n = (struct noted *)(address)add;
    struct FM_HaloTileStart *o = n->out + n->count;
    u32 i, k;
    (void)stride; (void)pairs;
    if (n->count >= n->most)
        return;
    ++n->count;
    for (i = 0; i < 4; ++i)
        for (k = 0; k < 4; ++k)
            o->light[i][k] = w->v[i][k];
    o->cb = w->b; o->cb_step = w->sb; o->cr = w->c; o->cr_step = w->sr;
    o->cb_down = w->db; o->cb_step_down = w->dsb; o->cr_down = w->dc; o->cr_step_down = w->dsr;
    o->x = (u32)(row - n->row) * 2; o->rows = rows; o->skip = w->skip;
    o->carry = w->carry[0] | w->carry[1] << 8 | w->carry[2] << 16;
    o->dither_x = w->xh; o->dither_y = w->yh;
    o->none[0] = o->none[1] = 0;
}

unsigned int FM_HaloLanes_tiles(const struct FM_HaloLanes *l, unsigned int lane, unsigned int ti, struct FM_HaloTileStart *out)
{
    const struct FM_HaloLane *own = &l->lane[lane];
    const struct x70_halo_raster *p = &l->raster;
    struct composite_setup *s = own->setup;
    u32 r = l->tables->config.reduction;
    s32 top = (s32)(ti * r) - (s32)(r / 2);
    u32 ys = top < 0 ? 0 : (u32)top, ye = top + (s32)r > (s32)p->height ? p->height : (u32)(top + (s32)r);
    struct noted noted = {0, out, 0, l->columns + 1};
    if (ti > l->rows || ys >= ye)
        return 0;
    noted.row = (const u32 *)(p->data + ys * p->stride);
    s->tile = note_tile;
    s->add = (const unsigned char *)&noted;
    (void)composite_tile_row(p, l->tables, l->workspace.plane[2], l->columns, l->rows, s, ti, ys, ye, p->data + ys * p->stride,
        0, p->width, 0, 0, 0);
    s->tile = lane_tile;
    s->add = (const unsigned char *)own;
    return noted.count;
}

unsigned int FM_HaloLanes_lightDiffers(const struct FM_HaloLanes *l, const unsigned short *plain)
{
    u32 k, differ = 0;
    for (k = 0; k < l->columns * l->rows; ++k)
        differ += l->workspace.plane[2][k] != plain[k];
    return differ;
}

unsigned int FM_HaloLanes_bad(const struct FM_HaloLanes *l)
{
    u32 k, bad = 0;
    for (k = 0; k < FM_HALO_LANES; ++k)
        bad += l->lane[k].bad;
    return bad;
}
