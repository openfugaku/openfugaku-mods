/* The film icons of the X-T3's stock menu as glyph cells (xt3_film_icons.h). The artwork is the
 * stock icon records' own, read through the stock getters that also answer the mod films' icons
 * (lib/films/xt3-icons). Mods on this body are built without a floating point unit, so the
 * rasterizer is integer: it keeps the filled paths whose paint is dark (a film icon is a white
 * backing under a dark plate with the letters cut out) and covers each pixel by four sub-scanlines
 * of exact horizontal spans. Strokes, gradients and light paints are not drawn. */
#include "xt3_film_icons.h"
#include "focal_xt3_stock_ids.h"
#include "x70_glyphs.h"
#include "x70mod.h"
#include "fm_graphics_pool.h"
#include "x70_lifetime.h"

#include <string.h>

/* Stock's getters lie beyond a direct branch's reach of the mod region. */
#define STOCK __attribute__((long_call))
extern STOCK unsigned int icon_kind(unsigned int id);
extern STOCK const void *icon_data(unsigned int id);
/* lib/focal-host: the pixels the layout is drawn at; 0 where they are the layout's own. */
extern void FM_FocalHostProvider_renderViewport(unsigned short *width, unsigned short *height);

enum {
    ICON_ID_BASE = FOCALIZED_XT3_ICON_ID_BASE,
    ICON_ID_MASK = FOCALIZED_XT3_ICON_ID_MASK,        /* the 4095 ids below the 0xff001000 bound of icon ids */
    PICKER_PLANE = FOCALIZED_XT3_PLANE_PICKER,     /* last plane private use: one code point per icon id */
    BADGE_PLANE = FOCALIZED_XT3_PLANE_BADGE,
    QUICK_PLANE = FOCALIZED_XT3_PLANE_QUICK,
    GVFF_MAGIC = FOCALIZED_XT3_GVFF_MAGIC,
};
/* Apart from the ids: newer compilers make every constant of an enum with a value beyond int unsigned. */
enum {
    GVFF_KIND = 1,
    GVFF_HEADER = 56, GVFF_PAINT = 36, GVFF_PATH = 52,
    /* A sanity bound on the two counts: paths are read one at a time. WB's lamps have more than 8. */
    GVFF_MAX_PATHS = 64, GVFF_MAX_PAINTS = 64, GVFF_MAX_SEGMENTS = 400,
    FILL_EVEN_ODD = FOCALIZED_XT3_GVFF_FILL_EVEN_ODD,
    SEG_CLOSE = 0, SEG_MOVE = 2, SEG_LINE = 4, SEG_CUBIC = 12,
    FRAC = 8,                       /* fixed-point bits of the decoded floats */
    SUBPIXEL = 16,                  /* point resolution: 1/16 pixel */
    SAMPLES = 4,                    /* sub-scanlines per pixel row */
    CUBIC_STEPS = 8,
    MAX_POINTS = 2000, MAX_SUBPATHS = 48, MAX_CROSSINGS = 96,
    CLOSING = 0x8000,               /* of an edge link: the edge ends at its subpath's first point */
    /* The stock cells measured on the stock film picker (the 36x36 icon's 32x28 ink is 39 pixels
     * wide and 30 high) and its I.Q. row (the 150x42 badge's 57x38 ink is 56 by 28): the icons
     * are drawn stretched, not at their record size. */
    PICKER_WIDTH = 44, PICKER_HEIGHT = FOCALIZED_XT3_ICON_PICKER_HEIGHT,
    SCREEN_WIDTH = 720,             /* the screen width the picker's and the badge's cells are measured on */
    /* A badge cell is its ink's width: the widest stock ink (F-Log/HLG's SD and HDMI pair in a
     * 498-wide box, the 4K and FULL HD outputs, the bracket steps) is 180 pixels, 225 on a 900-wide screen. */
    BADGE_HEIGHT = FOCALIZED_XT3_ICON_BADGE_HEIGHT, BADGE_MAX_WIDTH = 240,
    BADGE_MAX_BOX = 640,            /* keeps the fixed-point placement within an int */
    QUICK_WIDTH = FOCALIZED_XT3_ICON_QUICK_WIDTH, QUICK_HEIGHT = FOCALIZED_XT3_ICON_QUICK_HEIGHT,
    QUICK_MAX_HEIGHT = QUICK_HEIGHT * 15 / 8, /* 150 by 90: the X-T4's set of four large tiles */
    BADGE_MAX_HEIGHT = (BADGE_HEIGHT + 7) * 5 / 4 + 1, /* a wide badge box scales a little taller (150 by 35) */
    ALPHA_BYTES = QUICK_WIDTH * QUICK_MAX_HEIGHT * QUICK_MAX_HEIGHT / QUICK_HEIGHT, /* more than the largest badge */
    MAX_LINES = QUICK_MAX_HEIGHT * SAMPLES,
    WHEEL_ART_WIDTH = 66, WHEEL_ART_HEIGHT = 32, WHEEL_WIDTH = 95,
};
_Static_assert((int)BADGE_MAX_HEIGHT <= (int)QUICK_MAX_HEIGHT && 2 * (int)PICKER_HEIGHT <= (int)QUICK_MAX_HEIGHT, "MAX_LINES");

/* The last icon the artwork could not draw, for tools: its code point, the plane's size, the step
 * that refused it and that step's numbers. */
volatile struct { unsigned int count, code, size, reason, width, height; } Focalized_xt3IconFailure;
struct point { short x, y; };
struct crossing { short x; signed char direction; };
/* An edge that crosses the current line: edge `index` runs from point `index` to the next one of its
 * subpath, and crosses no line from `bottom` on. */
struct edge { struct point from, to; short bottom; unsigned short index; };

/* 1 on a body whose uncached pool leaves the painter without tables: the mods' own data has no room for them there
 * (the X-T4), so they are a cached block of stock's heap, held for one icon (target fact). */
#ifndef FOCAL_XT3_ICON_WORK_LENT
#define FOCAL_XT3_ICON_WORK_LENT 0
#endif

/* The rasterizer's scratch and the cell it hands the glyph atlas: in the graphics-pool reservation, taken
 * once, or in the mods' own memory where the CPU does not cache that pool (target fact). Each read of an
 * uncached pool goes to memory, and an icon painted there kept the X-S10's UI task busy for 0.3 to 0.4 s
 * (camera, 2026-12-26); the icons of a first Q took about a second on the X-T4. */
struct icon_work {
    struct point points[MAX_POINTS];
    unsigned short subpaths[MAX_SUBPATHS + 1];
    unsigned short links[MAX_POINTS]; /* per edge: the next edge (index + 1, or 0) that starts at its line */
    unsigned short first[MAX_LINES];  /* per line: the first edge that starts there (index + 1, or 0) */
    unsigned short coverage[BADGE_MAX_WIDTH];
    struct crossing crossing[MAX_CROSSINGS];
    struct edge active[MAX_CROSSINGS]; /* the edges that cross the current line */
    unsigned char alpha[ALPHA_BYTES];
};
static struct icon_work icon_work_cached[FM_GRAPHICS_POOL_UNCACHED && !FOCAL_XT3_ICON_WORK_LENT]
    X70_DATA_REGION_LATE(focal_icon_work);
static struct icon_work *icon_work, *icon_work_kept, *icon_work_lent;
static unsigned char *icon_alpha_kept; /* the cell of an icon painted in a lent block, until the atlas has copied it */
static struct x70_glyph_bitmap icon_cell;
#define icon_points (icon_work->points)
#define icon_subpaths (icon_work->subpaths)
#define icon_alpha (icon_work->alpha)

static int icon_work_ready(void)
{
    if (FOCAL_XT3_ICON_WORK_LENT) {
        if (!icon_alpha_kept) icon_alpha_kept = FM_graphics_pool_data(ALPHA_BYTES);
        if (!icon_alpha_kept) return 0;
        icon_work = icon_work_lent = x70_malloc_stock(sizeof *icon_work);
        if (icon_work) return 1; /* x70_malloc_stock leaves stock the room its screens need; then the pool serves */
    }
    if (!icon_work_kept)
        icon_work_kept = FM_GRAPHICS_POOL_UNCACHED && !FOCAL_XT3_ICON_WORK_LENT ? icon_work_cached
                                                                               : FM_graphics_pool_data(sizeof *icon_work_kept);
    icon_work = icon_work_kept;
    return icon_work != 0;
}

/* A lent block goes back; a drawn icon's cell stays. */
static void icon_work_done(int drawn)
{
    if (!FOCAL_XT3_ICON_WORK_LENT || !icon_work_lent) return;
    if (drawn) icon_cell.alpha = memcpy(icon_alpha_kept, icon_alpha, icon_cell.width * icon_cell.height);
    x70_free(icon_work_lent);
    icon_work = icon_work_lent = 0;
}

static unsigned int word(const unsigned char *bytes)
{
    return bytes[0] | (unsigned int)bytes[1] << 8 | (unsigned int)bytes[2] << 16 |
           (unsigned int)bytes[3] << 24;
}

/* The IEEE single `bits` as a fixed-point number of FRAC fraction bits (no floating point). */
static int fixed(unsigned int bits)
{
    int exponent = (int)((bits >> 23) & 255u) - 127, shift = exponent - 23 + FRAC;
    unsigned int mantissa = (bits & FOCALIZED_XT3_IEEE_SINGLE_MANTISSA_MASK) |
                            FOCALIZED_XT3_IEEE_SINGLE_IMPLICIT_BIT, magnitude;
    if (!((bits >> 23) & 255u) || shift <= -32 || shift > 8) return 0;
    magnitude = shift >= 0 ? mantissa << shift : mantissa >> -shift;
    return bits >> 31 ? -(int)magnitude : (int)magnitude;
}

struct canvas {
    int x_min, y_max, width, height; /* the GVFF's bounds, fixed point */
    int columns;                     /* the bounds' width in pixels */
    int left;                        /* the cell's left edge from the bounds', 1/16 pixels */
    int cell_width, cell_height;
};

static short place(int value, int origin, int extent, int cells, int direction)
{
    int offset = direction ? origin - value : value - origin;
    return (short)(offset * cells * SUBPIXEL / extent);
}

static void add_point(unsigned int *count, int x, int y, const struct canvas *c)
{
    if (*count < MAX_POINTS)
        icon_points[(*count)++] = (struct point){
            (short)(place(x, c->x_min, c->width, c->columns, 0) - c->left),
            place(y, c->y_max, c->height, c->cell_height, 1)};
}

/* The filled path's subpaths as points in 1/16 pixels: icon_subpaths[i] starts subpath i, and
 * icon_subpaths[count] ends the last. Cubic segments take CUBIC_STEPS straight pieces. 0 when the
 * path does not fit the buffers or holds an unknown segment. */
static int flatten(const unsigned char *segments, unsigned int segment_count,
                   const unsigned char *p, const struct canvas *c, unsigned int *points,
                   unsigned int *subpaths)
{
    int x = 0, y = 0, start_x = 0, start_y = 0, open = 0;
    unsigned int s, step;
    *points = *subpaths = 0;
    for (s = 0; s < segment_count; ++s) {
        unsigned int code = segments[s];
        if (code == SEG_CLOSE) {
            x = start_x;
            y = start_y;
            open = 0;
            continue;
        }
        if (code != SEG_MOVE && code != SEG_LINE && code != SEG_CUBIC) {
            Focalized_xt3IconFailure.width = 1, Focalized_xt3IconFailure.height = code;
            return 0;
        }
        /* A segment after a close starts a subpath at the close's point. */
        if (code == SEG_MOVE || !open) {
            if (*subpaths >= MAX_SUBPATHS) {
                Focalized_xt3IconFailure.width = 2, Focalized_xt3IconFailure.height = segment_count;
                return 0;
            }
            icon_subpaths[(*subpaths)++] = (unsigned short)*points;
            if (code != SEG_MOVE) add_point(points, x, y, c);
            open = 1;
        }
        if (code == SEG_CUBIC) {
            int x1 = fixed(word(p)), y1 = fixed(word(p + 4)), x2 = fixed(word(p + 8)),
                y2 = fixed(word(p + 12)), x3 = fixed(word(p + 16)), y3 = fixed(word(p + 20));
            p += 24;
            for (step = 1; step <= CUBIC_STEPS; ++step) {
                int a = CUBIC_STEPS - (int)step, b = (int)step;
                int w0 = a * a * a, w1 = 3 * a * a * b, w2 = 3 * a * b * b, w3 = b * b * b;
                add_point(points, (w0 * x + w1 * x1 + w2 * x2 + w3 * x3) / 512,
                          (w0 * y + w1 * y1 + w2 * y2 + w3 * y3) / 512, c);
            }
            x = x3;
            y = y3;
        } else {
            x = fixed(word(p));
            y = fixed(word(p + 4));
            p += 8;
            add_point(points, x, y, c);
            if (code == SEG_MOVE) start_x = x, start_y = y;
        }
    }
    icon_subpaths[*subpaths] = (unsigned short)*points;
    if (*points >= MAX_POINTS) Focalized_xt3IconFailure.width = 3, Focalized_xt3IconFailure.height = segment_count;
    return *points < MAX_POINTS;
}

static void add_span(unsigned short *coverage, int from, int to, int width)
{
    int first, last, pixel;
    if (from < 0) from = 0;
    if (to > width * SUBPIXEL) to = width * SUBPIXEL;
    if (to <= from) return;
    first = from / SUBPIXEL;
    last = (to - 1) / SUBPIXEL;
    if (first == last) {
        coverage[first] = (unsigned short)(coverage[first] + to - from);
        return;
    }
    coverage[first] = (unsigned short)(coverage[first] + SUBPIXEL - from % SUBPIXEL);
    for (pixel = first + 1; pixel < last; ++pixel) coverage[pixel] += SUBPIXEL;
    coverage[last] = (unsigned short)(coverage[last] + to - last * SUBPIXEL);
}

static short upper(struct point a, struct point b) { return a.y < b.y ? a.y : b.y; }
static short lower(struct point a, struct point b) { return a.y < b.y ? b.y : a.y; }
static int line_height(int line) { return line * (SUBPIXEL / SAMPLES) + SUBPIXEL / (2 * SAMPLES); }

/* File every edge under the first of `lines` lines it crosses, each line's in the order of the points.
 * An edge crosses the lines from its upper end on and above its lower end. */
static void file_edges(unsigned int subpaths, int lines)
{
    unsigned int sub = subpaths;
    memset(icon_work->first, 0, (unsigned int)lines * sizeof icon_work->first[0]);
    while (sub--) {
        unsigned int first = icon_subpaths[sub], i = icon_subpaths[sub + 1], closing = CLOSING;
        struct point to;
        if (i == first) continue;
        to = icon_points[first];
        while (i-- > first) {
            struct point from = icon_points[i];
            int top = upper(from, to), line = top <= line_height(0) ? 0 :
                (top - line_height(0) + SUBPIXEL / SAMPLES - 1) / (SUBPIXEL / SAMPLES);
            if (line < lines && line_height(line) < lower(from, to)) {
                icon_work->links[i] = (unsigned short)(icon_work->first[line] | closing);
                icon_work->first[line] = (unsigned short)(i + 1u);
            }
            to = from;
            closing = 0;
        }
    }
}

static struct edge edge_at(unsigned int index, struct point to)
{
    struct point from = icon_points[index];
    return (struct edge){from, to, lower(from, to), (unsigned short)index};
}

/* The edges that cross the line at `height`, in the order of the points: those of the line before
 * that still do and those that start at `line`. MAX_CROSSINGS + 1 when they are more than fit. */
static unsigned int advance_edges(unsigned int count, int line, int height)
{
    unsigned int kept = 0, i, link;
    for (i = 0; i < count; ++i)
        if (icon_work->active[i].bottom > height) {
            if (kept != i) icon_work->active[kept] = icon_work->active[i];
            ++kept;
        }
    for (link = icon_work->first[line]; link; link = icon_work->links[i] & ~(unsigned int)CLOSING) {
        unsigned int at, next;
        i = link - 1u;
        next = i + 1u;
        if (icon_work->links[i] & CLOSING) {
            unsigned int sub = 0;
            while (icon_subpaths[sub + 1] <= i) ++sub;
            next = icon_subpaths[sub];
        }
        if (kept == MAX_CROSSINGS) return MAX_CROSSINGS + 1;
        for (at = kept++; at && icon_work->active[at - 1].index > i; --at)
            icon_work->active[at] = icon_work->active[at - 1];
        icon_work->active[at] = edge_at(i, icon_points[next]);
    }
    return kept;
}

/* The same from all points, for a path with a line that more than MAX_CROSSINGS edges cross: the
 * first of them count. */
static unsigned int search_edges(unsigned int subpaths, int height)
{
    unsigned int count = 0, sub, i;
    for (sub = 0; sub < subpaths; ++sub) {
        unsigned int first = icon_subpaths[sub], end = icon_subpaths[sub + 1];
        for (i = first; i < end; ++i) {
            struct point from = icon_points[i], to = icon_points[i + 1 < end ? i + 1 : first];
            if (upper(from, to) > height || lower(from, to) <= height) continue;
            icon_work->active[count++] = edge_at(i, to);
            if (count == MAX_CROSSINGS) return count;
        }
    }
    return count;
}

/* Where the active edges cross the line at `height` (1/16 pixels), by x. */
static void sort_crossings(unsigned int count, int height)
{
    struct crossing *out = icon_work->crossing;
    unsigned int i, at;
    for (i = 0; i < count; ++i) {
        struct point a = icon_work->active[i].from, b = icon_work->active[i].to;
        struct crossing found;
        found.x = a.x == b.x ? a.x : (short)(a.x + (height - a.y) * (b.x - a.x) / (b.y - a.y));
        found.direction = b.y > a.y ? 1 : -1;
        for (at = i; at && out[at - 1].x > found.x; --at) out[at] = out[at - 1];
        out[at] = found;
    }
}

/* Add the filled subpaths' coverage to the cell's alpha, or take it away (erase): paths paint in
 * order, so a light path over a dark one clears the ink it covers. */
static void fill(const struct canvas *c, unsigned int subpaths, int even_odd, int erase)
{
    int row, sample, width = c->cell_width, crowded = 0;
    unsigned int count = 0;
    file_edges(subpaths, c->cell_height * SAMPLES);
    for (row = 0; row < c->cell_height; ++row) {
        unsigned short *coverage = icon_work->coverage;
        unsigned char *alpha = icon_alpha + row * width;
        int column, covered = 0;
        for (sample = 0; sample < SAMPLES; ++sample) {
            const struct crossing *crossing = icon_work->crossing;
            int line = row * SAMPLES + sample, height = line_height(line), winding = 0, start = 0;
            unsigned int i;
            if (!crowded) count = advance_edges(count, line, height);
            crowded |= count > MAX_CROSSINGS;
            if (crowded) count = search_edges(subpaths, height);
            if (!count) continue;
            if (!covered) memset(coverage, 0, (unsigned int)width * sizeof *coverage);
            covered = 1;
            sort_crossings(count, height);
            for (i = 0; i < count; ++i) {
                int before = even_odd ? (int)(i & 1u) : winding != 0, after;
                winding += crossing[i].direction;
                after = even_odd ? !before : winding != 0;
                if (!before && after) start = crossing[i].x;
                else if (before && !after) add_span(coverage, start, crossing[i].x, width);
            }
        }
        for (column = 0; covered && column < width; ++column) {
            unsigned int cover = coverage[column] * 255u / (SUBPIXEL * SAMPLES), value;
            if (!cover) continue;
            if (erase) value = alpha[column] > cover ? alpha[column] - cover : 0u;
            else value = alpha[column] + cover;
            alpha[column] = (unsigned char)(value > 255u ? 255u : value);
        }
    }
}

int Focalized_xt3IconGlyph(unsigned int id, enum Focalized_Xt3IconStyle style, char out[5])
{
    if ((id & ~ICON_ID_MASK) != ICON_ID_BASE) return 0;
    return x70_utf8_encode(out, (style == FOCALIZED_XT3_ICON_QUICK   ? QUICK_PLANE
                                 : style == FOCALIZED_XT3_ICON_BADGE ? BADGE_PLANE
                                                                     : PICKER_PLANE) +
                                    (id & ICON_ID_MASK)) != 0;
}

#define FAIL(why) (Focalized_xt3IconFailure.reason = (why), -1)

static int artwork(unsigned int code, unsigned int size, struct x70_glyph_bitmap **glyph);

/* Draw the icon's filled paths into the cell, or, given `ink`, only measure from where to where
 * (1/16 pixels from the bounds' left edge, within them) the dark paths reach. 0, or a failure. */
static int paint_paths(const unsigned char *bytes, unsigned int paths, unsigned int paints,
                       const struct canvas *c, int ink[2])
{
    unsigned int cursor = GVFF_HEADER + paints * GVFF_PAINT, path, points, subpaths, i;
    int inked = 0;
    for (path = 0; path < paths; ++path) {
        const unsigned char *record = bytes + cursor, *segments, *coordinates;
        unsigned int flags = word(record), paint = word(record + 16), rule = word(record + 24);
        unsigned int segment_count = word(record + 44), coordinate_bytes = word(record + 48);
        const unsigned char *color;
        int light;
        cursor += GVFF_PATH;
        segments = bytes + cursor;
        cursor += (segment_count & ~3u) + 4u;
        coordinates = bytes + cursor;
        cursor += coordinate_bytes;
        if ((flags & 2u) == 0 || paint >= paints) continue;
        /* A dark paint is ink, a light one clears ink drawn before it: the X-T3's own icons paint
         * their light backing first (nothing to clear), the X100VI's added-film icons cut their
         * letters out of a dark plate with light paths drawn after it. */
        color = bytes + GVFF_HEADER + paint * GVFF_PAINT;
        light = (word(color + 8) >= FOCALIZED_XT3_IEEE_SINGLE_HALF) + (word(color + 12) >= FOCALIZED_XT3_IEEE_SINGLE_HALF) +
                (word(color + 16) >= FOCALIZED_XT3_IEEE_SINGLE_HALF) >= 2;
        if (light && (!inked || ink)) continue; /* nothing to clear, or nothing to measure */
        if (segment_count > GVFF_MAX_SEGMENTS) {
            Focalized_xt3IconFailure.width = 4, Focalized_xt3IconFailure.height = segment_count;
            return FAIL(4);
        }
        if (!flatten(segments, segment_count, coordinates, c, &points, &subpaths)) return FAIL(4);
        inked |= !light;
        if (!ink) {
            fill(c, subpaths, rule == FILL_EVEN_ODD, light);
            continue;
        }
        for (i = 0; i < points; ++i) {
            int x = icon_points[i].x < 0 ? 0 : icon_points[i].x;
            if (x > c->columns * SUBPIXEL) x = c->columns * SUBPIXEL;
            if (x < ink[0]) ink[0] = x;
            if (x > ink[1]) ink[1] = x;
        }
    }
    return 0;
}

/* A failure draws nothing for that icon: the atlas takes an empty cell, so one icon the artwork
 * cannot draw never takes down the menu that shows it. */
int x70_glyphs_artwork(unsigned int code, unsigned int size, struct x70_glyph_bitmap **glyph)
{
    const unsigned int plane = code & ~ICON_ID_MASK;
    int result;
    if (plane != PICKER_PLANE && plane != BADGE_PLANE && plane != QUICK_PLANE) return 0;
    if (!icon_work_ready()) return 0;
    result = artwork(code, size, glyph);
    icon_work_done(result > 0);
    if (result >= 0) return result;
    Focalized_xt3IconFailure.code = code;
    Focalized_xt3IconFailure.size = size;
    ++Focalized_xt3IconFailure.count;
    icon_cell = (struct x70_glyph_bitmap){0};
    *glyph = &icon_cell;
    return 1;
}

static int artwork(unsigned int code, unsigned int size, struct x70_glyph_bitmap **glyph)
{
    unsigned int plane = code & ~ICON_ID_MASK, id = ICON_ID_BASE | (code & ICON_ID_MASK);
    unsigned int paths, paints, ramps, last = 0;
    const unsigned char *bytes;
    struct canvas c;
    int x0, y0, x1, y1, source_height, row, column, first, result, quick_scale = QUICK_HEIGHT;
    bytes = icon_data(id);
    if (!bytes || icon_kind(id) != GVFF_KIND || word(bytes) != GVFF_MAGIC ||
        word(bytes + 0x10) != GVFF_HEADER) return FAIL(1);
    paths = word(bytes + 0x14);
    paints = word(bytes + 0x18);
    ramps = word(bytes + 0x1c);
    x0 = fixed(word(bytes + 0x28));
    y0 = fixed(word(bytes + 0x2c));
    x1 = fixed(word(bytes + 0x30));
    y1 = fixed(word(bytes + 0x34));
    c.x_min = x0 < x1 ? x0 : x1;
    c.y_max = y0 > y1 ? y0 : y1;
    c.width = x0 < x1 ? x1 - x0 : x0 - x1;
    c.height = y0 < y1 ? y1 - y0 : y0 - y1;
    if (paths > GVFF_MAX_PATHS || paints > GVFF_MAX_PAINTS || ramps || !c.width || !c.height)
        return FAIL(2);
    source_height = c.height >> FRAC;
    c.left = 0;
    /* Glyphs are rasterized at the output's pixels: the same share of a finer screen (the X-T4's 900x600). */
    unsigned short output = 0, output_height = 0;
    FM_FocalHostProvider_renderViewport(&output, &output_height);
    if (!output) output = SCREEN_WIDTH;
    if (plane == PICKER_PLANE) {
        c.cell_width = c.columns = PICKER_WIDTH * output / SCREEN_WIDTH;
        c.cell_height = PICKER_HEIGHT * output / SCREEN_WIDTH;
    } else if (plane == QUICK_PLANE) {
        /* 1:1 where a layout unit is a pixel; larger with the text it stands in on a scaled screen
         * (the X-T4's 900x600), so the art keeps its share of the tile. */
        const int height = (int)X70_GLYPH_HEIGHT(size);
        quick_scale = height > QUICK_HEIGHT ? height : QUICK_HEIGHT;
        if (quick_scale > QUICK_MAX_HEIGHT) quick_scale = QUICK_MAX_HEIGHT;
        c.cell_width = c.columns = (c.width >> FRAC) * quick_scale / QUICK_HEIGHT;
        c.cell_height = source_height * quick_scale / QUICK_HEIGHT;
    } else {
        /* A badge sits left-aligned in a box up to 498 wide: its cell spans only its ink. */
        int ink[2] = {BADGE_MAX_BOX * SUBPIXEL, 0};
        c.columns = (c.width >> FRAC) * output / SCREEN_WIDTH;
        c.cell_height = (source_height * (int)BADGE_HEIGHT * output / SCREEN_WIDTH + 21) / 42;
        /* The X-T4 draws MOVIE MODE's wheel art (66 by 32) larger than its record: 118 by 39 pixels. */
        if (output > SCREEN_WIDTH && c.width >> FRAC == WHEEL_ART_WIDTH && source_height == WHEEL_ART_HEIGHT) {
            c.columns = WHEEL_WIDTH * output / SCREEN_WIDTH;
            c.cell_height = BADGE_HEIGHT * output / SCREEN_WIDTH;
        }
        if (c.columns < 1 || c.columns > BADGE_MAX_BOX) {
            Focalized_xt3IconFailure.width = (unsigned int)c.columns;
            Focalized_xt3IconFailure.height = (unsigned int)c.cell_height;
            return FAIL(3);
        }
        if ((result = paint_paths(bytes, paths, paints, &c, ink)) < 0) return result;
        if (ink[1] <= ink[0]) return FAIL(5);
        c.left = ink[0] / SUBPIXEL * SUBPIXEL;
        c.cell_width = (ink[1] - c.left + SUBPIXEL - 1) / SUBPIXEL;
    }
    if (c.cell_width < 1 || c.cell_width > BADGE_MAX_WIDTH || c.cell_height < 1 ||
        c.cell_height > (plane == QUICK_PLANE ? quick_scale :
                         plane == PICKER_PLANE ? 2 * (int)PICKER_HEIGHT : (int)BADGE_MAX_HEIGHT) ||
        c.cell_width * c.cell_height > (int)ALPHA_BYTES ||
        (plane == QUICK_PLANE && c.cell_width > (int)QUICK_WIDTH * quick_scale / QUICK_HEIGHT)) {
        Focalized_xt3IconFailure.width = (unsigned int)c.cell_width;
        Focalized_xt3IconFailure.height = (unsigned int)c.cell_height;
        return FAIL(3);
    }
    for (row = 0; row < c.cell_width * c.cell_height; ++row) icon_alpha[row] = 0;
    if ((result = paint_paths(bytes, paths, paints, &c, 0)) < 0) return result;
    /* The cell ends at the ink's last covered column. */
    if (plane == BADGE_PLANE) {
        for (row = 0; row < c.cell_height; ++row)
            for (column = 0; column < c.cell_width; ++column)
                if (icon_alpha[row * c.cell_width + column] > 8u && (unsigned int)column >= last)
                    last = (unsigned int)column + 1u;
        if (!last) return FAIL(5);
        /* An icon placed past its box's left edge (the frame rate beside the size) starts at its ink. */
        for (column = 0; column < (int)last; ++column) {
            for (row = 0; row < c.cell_height; ++row)
                if (icon_alpha[row * c.cell_width + column] > 8u) break;
            if (row < c.cell_height) break;
        }
        if ((int)last != c.cell_width || column) {
            int width = (int)last - column;
            for (row = 0; row < c.cell_height; ++row)
                for (first = 0; first < width; ++first)
                    icon_alpha[row * width + first] = icon_alpha[row * c.cell_width + column + first];
            c.cell_width = width;
        }
    }
    /* A Q cell keeps its box's origin; only its ink is stored, so the atlas holds no empty margin. */
    if (plane == QUICK_PLANE) {
        int top = c.cell_height, bottom = 0, left = c.cell_width, right = 0, width, height;
        for (row = 0; row < c.cell_height; ++row)
            for (column = 0; column < c.cell_width; ++column)
                if (icon_alpha[row * c.cell_width + column]) {
                    if (row < top) top = row;
                    if (row >= bottom) bottom = row + 1;
                    if (column < left) left = column;
                    if (column >= right) right = column + 1;
                }
        if (top >= bottom) return FAIL(6);
        width = right - left;
        height = bottom - top;
        for (row = 0; row < height; ++row)
            for (column = 0; column < width; ++column)
                icon_alpha[row * width + column] =
                    icon_alpha[(top + row) * c.cell_width + left + column];
        icon_cell = (struct x70_glyph_bitmap){
            .width = (unsigned int)width, .height = (unsigned int)height, .left = left,
            .top = ((int)X70_GLYPH_HEIGHT(size) - c.cell_height) / 2 + top,
            .advance = (unsigned int)c.cell_width * X70_GLYPH_SUBPIXEL, .alpha = icon_alpha};
        *glyph = &icon_cell;
        return 1;
    }
    /* A text box is its font size high; the cell sits centered in it. */
    icon_cell = (struct x70_glyph_bitmap){
        .width = (unsigned int)c.cell_width, .height = (unsigned int)c.cell_height, .left = 0,
        .top = ((int)X70_GLYPH_HEIGHT(size) - c.cell_height) / 2,
        .advance = (unsigned int)c.cell_width * X70_GLYPH_SUBPIXEL, .alpha = icon_alpha};
    *glyph = &icon_cell;
    return 1;
}
