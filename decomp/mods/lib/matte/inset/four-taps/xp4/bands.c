#include "fm_matte_bands.h"

enum {
    ONE = FM_MATTE_BAND_ONE,
    COLUMNS = 8, ROWS = 4,          /* the engine rounds other sizes up, past the end of what was asked for */
    CLEAN = 4, CLEAN_LEAST = 2,     /* rows a band makes beyond the used ones, where its filter reads past the band's end */
    STARTS = 96, HEIGHTS = 128,     /* rows a band's start and its height are varied by */
    CLOSE = 24, FINE = 64, NEAR = 128,          /* near enough: no further search for a band, for a step */
    SHORTEST = 64, STEPS = 28,
    OTHERS = 12, BEYOND = 12,                    /* rows an outer band may make above or below the box, from the rows of the picture left out there */
};

struct plan {
    uint32_t top, height, source_height;    /* the box */
    int32_t first;                          /* the place of its row 0, in 1/4096 source rows */
    uint32_t step, rows, worst;             /* the farthest a band may lie from the raster */
    struct FM_MatteBands *out;
};

static uint32_t larger(uint32_t a, uint32_t b) { return a > b ? a : b; }
static uint32_t smaller(uint32_t a, uint32_t b) { return a < b ? a : b; }
static uint32_t up_to(uint32_t rows) { return (rows + ROWS - 1) / ROWS * ROWS; }
static uint32_t distance(uint32_t a, uint32_t b) { return a > b ? a - b : b - a; }

/* Box row j's place, in 1/4096 source rows. */
static int32_t place(const struct plan *p, int32_t j) { return p->first + j * (int32_t)p->step; }

/* A pass that makes `made` rows from box row `start` on. The engine centers the two pictures on each other, so half of what
 * the whole step leaves over goes to the first row; an engine that began at the first pixel would not have that half. The
 * band is judged by the worse of the two. */
static bool fit(const struct plan *p, int32_t start, uint32_t made, struct FM_MatteBand *band, uint32_t *error)
{
    const uint32_t length = p->step * (made - 1), whole = (length + ONE - 1) / ONE, left = whole * ONE - length;
    const int32_t at = place(p, start), near = at + ONE / 2 - (int32_t)left / 4;
    if (left >= made - 1 || at < 0 || near < 0)     /* the engine would take a wider step; above the picture */
        return false;
    const uint32_t source = (uint32_t)near / ONE;
    if (source + up_to(whole + 1) > p->source_height)       /* the engine reads whole fours of rows */
        return false;
    band->source = source;
    band->source_rows = whole + 1;
    band->made = made;
    *error = larger(distance(source * ONE, (uint32_t)at), distance(source * ONE + left / 2, (uint32_t)at));
    return true;
}

/* The band at the box's lower or upper end. Its height is all there is to choose; the others are made to meet it. The seam
 * is the first (down) or behind the last (up) of its rows that is used. */
static bool outer_band(const struct plan *p, bool down, uint32_t clean, struct FM_MatteBand *best, uint32_t *least)
{
    struct FM_MatteBand band;
    uint32_t error;
    *least = p->worst + 1;
    for (uint32_t made = p->rows / ROWS * ROWS; made >= SHORTEST && *least > CLOSE; made -= ROWS)
        for (uint32_t beyond = 0; beyond <= BEYOND; ++beyond) {
            const int32_t start = down ? (int32_t)(p->height + beyond - made) : -(int32_t)beyond;
            if (start + (int32_t)made < (int32_t)SHORTEST || (down && start < 0))
                continue;
            const uint32_t seam = down ? up_to((uint32_t)start + clean) : (made - beyond - clean) / ROWS * ROWS;
            if (!fit(p, start, made, &band, &error) || error >= *least ||
                (down ? band.source < p->top + seam : band.source + band.source_rows > p->top + seam))
                continue;
            band.row = down ? seam : 0;
            band.rows = down ? p->height - seam : seam;
            band.skip = (uint32_t)((int32_t)band.row - start);
            *best = band;
            *least = error;
        }
    return *least <= p->worst;
}

/* A band whose used rows begin at `from` and go down as far as `target`, or end at `from` and go up to it, or less far when
 * the buffer ends. */
static bool band_between(const struct plan *p, bool down, uint32_t from, uint32_t target, uint32_t clean,
                         struct FM_MatteBand *best, uint32_t *least)
{
    const uint32_t written = p->top + from, left = down ? target - from : from - target, most = p->rows / ROWS * ROWS;
    struct FM_MatteBand band;
    uint32_t error;
    *least = p->worst + 1;
    for (uint32_t skip = clean; skip < clean + STARTS && *least > CLOSE; ++skip) {
        const uint32_t needed = smaller(up_to(left + skip + clean), most);
        const uint32_t tallest = smaller(needed + HEIGHTS, most), lowest = needed == most ? most - HEIGHTS : needed;
        for (uint32_t made = tallest; made >= larger(lowest, SHORTEST) && *least > CLOSE; made -= ROWS) {
            if (down ? from < skip : from + skip < made)
                continue;
            const uint32_t start = down ? from - skip : from + skip - made;
            if (start + made > p->height || !fit(p, (int32_t)start, made, &band, &error) || error >= *least ||
                (down ? band.source < written : band.source + band.source_rows > written))
                continue;
            band.rows = smaller(left, (made - skip - clean) / ROWS * ROWS);
            band.row = down ? from : from - band.rows;
            band.skip = band.row - start;
            *best = band;
            *least = error;
        }
    }
    return *least <= p->worst;
}

/* The band around the row that keeps its place, between the two outer ones. A higher `other` gives another one: its ends
 * decide whether the next bands can join. */
static bool middle_band(const struct plan *p, uint32_t high, uint32_t low, uint32_t clean, uint32_t other,
                        struct FM_MatteBand *best, uint32_t *least)
{
    const uint32_t most = p->rows / ROWS * ROWS;
    uint32_t split = 0, error, tall = smaller(low - high + up_to(2 * clean + STARTS / 2), most);
    struct FM_MatteBand band;
    *least = p->worst + 1;
    while (split < p->height && place(p, (int32_t)split) < (int32_t)((p->top + split) * ONE))
        ++split;
    uint32_t start = split > tall / 2 ? split - tall / 2 : 0;
    if (low - high + up_to(2 * clean + STARTS / 2) <= most)
        start = high - smaller(high, clean + STARTS / 4);       /* it fills all that is left */
    start = other & 1 ? start + 4 * other : start - smaller(start, 4 * other);
    for (uint32_t tried = 0; tried < STARTS && *least > CLOSE; ++tried) {
        const uint32_t at = tried & 1 ? start + tried / 2 + 1 : start - smaller(start, tried / 2);
        for (uint32_t made = tall; made + HEIGHTS / 2 >= tall && made >= SHORTEST; made -= ROWS) {
            if (at + made > p->height || !fit(p, (int32_t)at, made, &band, &error) || error >= *least)
                continue;
            band.row = larger(up_to(at + clean), high);
            const uint32_t end = smaller((at + made - clean) / ROWS * ROWS, low);
            if (end <= band.row)
                continue;
            band.rows = end - band.row;
            band.skip = band.row - at;
            *best = band;
            *least = error;
        }
    }
    return *least <= p->worst;
}

static bool add(struct plan *p, const struct FM_MatteBand *band, uint32_t error)
{
    if (p->out->count == FM_MATTE_BANDS)
        return false;
    p->out->band[p->out->count++] = *band;
    p->out->error = larger(p->out->error, error);
    return true;
}

/* The bands between the outer ones, behind the middle one: down to the box's row `low`, or up to `high`. */
static bool between(struct plan *p, bool down, uint32_t from, uint32_t target, uint32_t clean)
{
    struct FM_MatteBand band;
    uint32_t error;
    while (down ? from < target : from > target) {
        if (!band_between(p, down, from, target, clean, &band, &error) || !band.rows || !add(p, &band, error))
            return false;
        from = down ? band.row + band.rows : band.row;
    }
    return true;
}

static bool bands(struct plan *p, uint32_t clean)
{
    struct FM_MatteBand top, bottom, band;
    uint32_t top_error, bottom_error, error;
    if (!outer_band(p, true, clean, &bottom, &bottom_error) || !outer_band(p, false, clean, &top, &top_error) ||
        top.rows >= bottom.row)
        return false;
    for (uint32_t other = 0; other < OTHERS; ++other) {
        p->out->count = p->out->error = 0;
        if (middle_band(p, top.rows, bottom.row, clean, other, &band, &error) && add(p, &band, error) &&
            between(p, true, band.row + band.rows, bottom.row, clean) && add(p, &bottom, bottom_error) &&
            between(p, false, band.row, top.rows, clean) && add(p, &top, top_error))
            return true;
    }
    return false;
}

static bool steps_down(struct plan *p, uint32_t step, uint32_t clean)
{
    if (step < ONE)
        return false;
    p->step = p->out->step = step;
    p->first = (int32_t)((p->source_height - 1) * ONE - step * (p->height - 1)) / 2;
    return bands(p, clean);
}

static bool within(struct FM_crop_rect outer, struct FM_crop_rect inner)
{
    return inner.left >= outer.left && inner.top >= outer.top && inner.left + inner.width <= outer.left + outer.width &&
           inner.top + inner.height <= outer.top + outer.height;
}

bool FM_MatteBands_plan(const struct FM_crop_layout *layout, uint32_t rows, struct FM_MatteBands *out)
{
    struct plan p = {.rows = rows, .out = out};
    struct FM_crop_rect box;
    uint32_t best = UINT32_MAX, chosen = 0, clean = 0;
    struct FM_MatteInset inset;
    if (!layout || !out || !FM_Matte_insetPlan(*layout, &FM_Matte_fourTaps, &inset) || layout->picture.left || layout->picture.top ||
        layout->picture.width % (2 * COLUMNS) || layout->picture.height % ROWS || rows < 2 * SHORTEST)
        return false;
    box.left = layout->photo.left / COLUMNS * COLUMNS;
    box.width = (layout->photo.left + layout->photo.width + COLUMNS - 1) / COLUMNS * COLUMNS - box.left;
    box.height = (layout->photo.height + ROWS - 1) / ROWS * ROWS;
    if (layout->photo.top < (box.height - layout->photo.height) / 2)
        return false;
    box.top = layout->photo.top - (box.height - layout->photo.height) / 2;
    /* Twice as large and more: the engine halves the picture first, and the raster is another one. */
    if (!within(layout->window, box) || box.height < SHORTEST || layout->picture.height < box.height ||
        layout->picture.width < box.width || layout->picture.height - 1 >= 2 * (box.height - 1) ||
        layout->picture.width - 1 >= 2 * (box.width - 1))
        return false;
    out->box = box;
    p.top = box.top;
    p.height = box.height;
    p.source_height = layout->picture.height;
    const uint32_t widest = (p.source_height - 1) * ONE / (box.height - 1);
    out->source_left = 0;
    out->source_width = layout->picture.width;
    if (box.height <= rows / ROWS * ROWS) {         /* one pass: no seam, any step */
        out->step = widest;
        out->error = out->first = 0;
        out->count = 1;
        out->band[0] = (struct FM_MatteBand){0, p.source_height, box.height, 0, 0, box.height};
        return true;
    }
    /* A step a little shorter leaves out some rows at the picture's ends, up to 3 in 1000 at each, and joins better. */
    for (uint32_t way = 0; way < 4 && best == UINT32_MAX; ++way) {
        clean = way & 1 ? CLEAN_LEAST : CLEAN;
        p.worst = way & 2 ? FM_MATTE_BAND_WORST : NEAR;
        for (uint32_t k = 0; k < STEPS && best > FINE; ++k)
            if (steps_down(&p, widest - k, clean) && out->error < best) {
                best = out->error;
                chosen = k;
            }
    }
    /* The best one once more: the plan left in `out`. */
    if (best == UINT32_MAX || !steps_down(&p, widest - chosen, clean))
        return false;
    /* As much is left out at the sides, in the steps an address can take, for the photo's proportions. */
    out->first = (uint32_t)p.first;
    out->source_left = (out->first / 256 * layout->picture.width / layout->picture.height + ONE / 256 * COLUMNS / 2) /
                       (ONE / 256 * COLUMNS) * COLUMNS;
    out->source_width -= 2 * out->source_left;
    return out->source_width >= box.width;
}
