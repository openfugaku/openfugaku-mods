#include "fm_matte_frame.h"
#include "fm_matte_inset.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- The layouts. ---- */

static const unsigned int stills[][2] = {
    {6240, 4160}, {4416, 2944}, {3120, 2080}, {4992, 3328},       /* 3:2 L, M, S and SPORTS FINDER */
    {6240, 3512}, {4416, 2488}, {3120, 1760}, {4992, 2808},       /* 16:9 */
    {4160, 4160}, {2944, 2944}, {2080, 2080}, {3328, 3328},       /* 1:1 */
    {6240, 2304}, {5536, 4160}, {5200, 4160}, {2160, 2080},       /* crops */
    {4160, 6240}, {2080, 3120},
};
static const unsigned int ratios[][2] = {
    {17, 6}, {65, 24}, {47, 20}, {7, 3}, {16, 9}, {3, 2}, {4, 3}, {5, 4}, {7, 6}, {1, 1},
};
enum { STILLS = sizeof stills / sizeof *stills, RATIOS = sizeof ratios / sizeof *ratios };

/* The scratch memory of the four taps; 0: they do not draw this layout. */
static size_t plain_bytes(const struct FM_crop_layout *g)
{
    struct FM_MatteInset inset;
    return FM_Matte_insetPlan(*g, &FM_Matte_fourTaps, &inset) ? FM_Matte_insetScratch(&inset) : 0;
}

static int within(struct FM_crop_rect a, struct FM_crop_rect b)
{
    return b.left >= a.left && b.top >= a.top && b.left + b.width <= a.left + a.width &&
           b.top + b.height <= a.top + a.height && b.width && b.height;
}

static double worst_share, worst_bend, least_used = 1, worst_scaled_share, worst_scaled_bend;
static const unsigned int as_photo[2];          /* instead of a ratio: the border that keeps the photo's proportions */

static void check_small(const struct FM_crop_layout *layout, unsigned int w, unsigned int h);

static void check_plan(unsigned int w, unsigned int h, unsigned int percent, const unsigned int *ratio)
{
    struct FM_crop_layout g;
    assert(ratio == as_photo ? FM_MatteFrame_scaled(w, h, percent, &g) :
           FM_MatteFrame_plan(w, h, percent, ratio ? ratio[0] : 0, ratio ? ratio[1] : 0, &g));
    assert(within(g.picture, g.window) && within(g.window, g.photo));
    assert(g.picture.width == w && g.picture.height == h);
    assert(g.window.width % 16 == 0 && g.window.height % 8 == 0 && g.window.left % 8 == 0);
    assert((g.photo.left | g.photo.width) % 2 == 0);
    unsigned int left = g.photo.left - g.window.left, top = g.photo.top - g.window.top;
    unsigned int right = g.window.width - g.photo.width - left, bottom = g.window.height - g.photo.height - top;
    assert(left == right && top == bottom);
    unsigned int longer = g.photo.width > g.photo.height ? g.photo.width : g.photo.height;
    double share = 100.0 * (left < top ? left : top) / longer;
    double bend = fabs((double)g.photo.width * h / w - g.photo.height);
    if (ratio == as_photo) {
        /* The whole picture's size, each border its share of its own side, and the photo's proportions to half a row;
         * one crop finds none so near and takes the best. */
        const double across = fabs(100.0 * left / g.photo.width - percent) * g.photo.width / 100;
        const double down = fabs(100.0 * top / g.photo.height - percent) * g.photo.height / 100;
        assert(g.window.width == w / 16 * 16 && g.window.height == h / 8 * 8 && left && top);
        assert(across <= 7 && down <= 7 && bend <= (w == 2160 ? 0.67 : 0.5));
        worst_scaled_share = fmax(worst_scaled_share, fmax(across, down));
        worst_scaled_bend = fmax(worst_scaled_bend, bend);
    } else if (!ratio) {
        assert(left == top);
        assert(fabs(share - percent) * longer / 100 <= 1.51);       /* the nearest even pixel, and the photo gives way by as much */
        double used = w >= h ? (double)g.window.height / h : (double)g.window.width / w;
        if (used < least_used)
            least_used = used;
        assert(used > 0.9);
    } else {
        /* The window has the ratio to within the encoder's steps and the narrow border the share. */
        assert(fabs((double)g.window.height * ratio[0] / ratio[1] - g.window.width) <= 8 + 4.0 * ratio[0] / ratio[1]);
        assert(g.window.width == w / 16 * 16 || g.window.height == h / 8 * 8);
        assert(fabs(share - percent) * longer / 100 <= 5);
    }
    assert(bend <= 2.01);
    if (ratio != as_photo && fabs(share - percent) > worst_share)
        worst_share = fabs(share - percent);
    if (bend > worst_bend)
        worst_bend = bend;
    assert(plain_bytes(&g) && plain_bytes(&g) < 160 * 1024);

    check_small(&g, w, h);
}

static void check_small(const struct FM_crop_layout *layout, unsigned int w, unsigned int h)
{
    const struct FM_crop_layout g = *layout;
    static const unsigned int frames[][2] = {{640, 480}, {160, 120}};
    for (unsigned int i = 0; i < 2; ++i) {
        struct FM_crop_layout s;
        struct FM_crop_rect frame = {0, 0, frames[i][0], frames[i][1]};
        assert(FM_MatteFrame_small(&g, g.picture, w, h, frame.width, frame.height, &s));
        assert(within(frame, s.picture) && within(frame, s.window) && within(s.window, s.photo) &&
               within(s.picture, s.photo));
        assert((s.photo.left | s.photo.width | s.window.left | s.window.width | s.picture.left | s.picture.width) % 2 == 0);
        assert(s.photo.left - s.window.left == s.window.left + s.window.width - s.photo.left - s.photo.width);
        assert(s.photo.top - s.window.top == s.window.top + s.window.height - s.photo.top - s.photo.height);
        assert(s.photo.left - s.window.left >= 2 && s.photo.top - s.window.top >= 1);
        /* The proportions of the saved file, to within the steps of so small a frame. */
        assert(fabs((double)s.window.width * g.window.height / g.window.width - s.window.height) <= 4.1);
        assert(abs((int)(2 * s.window.left + s.window.width) - (int)frame.width) <= 2);
        assert(abs((int)(2 * s.window.top + s.window.height) - (int)frame.height) <= 1);
        assert(plain_bytes(&s));
    }
}

/* The border around a picture that keeps its size: even, in the encoder's and the engine's steps, and in the small pictures. */
static void check_around(unsigned int w, unsigned int h, unsigned int percent, const unsigned int *ratio)
{
    struct FM_crop_layout g;
    const bool own = ratio == as_photo;
    if ((w & 15) || (h & 7)) {
        assert(!FM_MatteFrame_around(w, h, percent, own, 0, 0, &g));
        return;
    }
    assert(FM_MatteFrame_around(w, h, percent, own, ratio && !own ? ratio[0] : 0, ratio && !own ? ratio[1] : 0, &g));
    const unsigned int side = g.photo.left, end = g.photo.top, longer = w > h ? w : h;
    assert(!g.window.left && !g.window.top && g.photo.width == w && g.photo.height == h && g.picture.width == w && g.picture.height == h);
    assert(g.window.width == w + 2 * side && g.window.height == h + 2 * end && side >= 8 && end >= 4);
    assert(!(g.window.width & 31) && !(g.window.height & 7) && !(side & 7) && !(end & 3) && (!own || !(g.window.height & 15)));
    if (own)
        assert(fabs(side - w * percent / 100.) <= 12 && fabs(end - h * percent / 100.) <= 6 + 12. * h / w);
    else if (!ratio)
        assert(side == end && fabs(side - longer * percent / 100.) <= 12);
    else {
        assert(fabs((side < end ? side : end) - longer * percent / 100.) <= 12);
        assert(fabs((double)g.window.height * ratio[0] / ratio[1] - g.window.width) <= 24 + 4.0 * ratio[0] / ratio[1]);
    }
    if (g.window.width <= 7200 && g.window.height <= 4800)
        check_small(&g, w, h);
}

static void check_layouts(void)
{
    for (unsigned int i = 0; i < STILLS; ++i)
        for (unsigned int percent = 1; percent <= FM_MATTE_FRAME_MAX_PERCENT; ++percent) {
            check_plan(stills[i][0], stills[i][1], percent, 0);
            check_plan(stills[i][0], stills[i][1], percent, as_photo);
            check_around(stills[i][0], stills[i][1], percent, 0);
            check_around(stills[i][0], stills[i][1], percent, as_photo);
            for (unsigned int r = 0; r < RATIOS; ++r)
                check_around(stills[i][0], stills[i][1], percent, ratios[r]);
            for (unsigned int r = 0; r < RATIOS; ++r)
                check_plan(stills[i][0], stills[i][1], percent, ratios[r]);
        }
    struct FM_crop_layout g;
    assert(!FM_MatteFrame_plan(6240, 4160, 0, 0, 0, &g) && !FM_MatteFrame_plan(6240, 4160, 26, 0, 0, &g));
    assert(!FM_MatteFrame_scaled(6240, 4160, 0, &g) && !FM_MatteFrame_scaled(6240, 4160, 26, &g));
    assert(!FM_MatteFrame_scaled(0, 4160, 5, &g) && !FM_MatteFrame_scaled(8192, 8192, 5, &g));
    assert(!FM_MatteFrame_plan(0, 4160, 5, 0, 0, &g) && !FM_MatteFrame_plan(8192, 8192, 5, 0, 0, &g));
    assert(!FM_MatteFrame_plan(6240, 4160, 5, 3, 0, &g) && !FM_MatteFrame_plan(6240, 4160, 5, 0, 2, &g));

    assert(!FM_MatteFrame_around(6240, 4160, 0, false, 0, 0, &g) && !FM_MatteFrame_around(6240, 4160, 26, false, 0, 0, &g) &&
           !FM_MatteFrame_around(6240, 4160, 5, true, 3, 2, &g) && !FM_MatteFrame_around(6240, 4160, 5, false, 3, 0, &g));
    assert(FM_MatteFrame_around(6240, 4160, 5, true, 0, 0, &g) && g.window.width == 6880 && g.window.height == 4592);
    assert(FM_MatteFrame_around(6240, 4160, 5, false, 0, 0, &g) && g.window.width == 6880 && g.window.height == 4800);
    /* A 65:24 crop of a 3:2 plane: its thumbnail is made from the crop's rows only. */
    struct FM_crop_layout crop, s;
    assert(FM_MatteFrame_plan(6240, 2304, 5, 0, 0, &crop));
    assert(FM_MatteFrame_small(&crop, (struct FM_crop_rect){0, 928, 6240, 2304}, 6240, 4160, 640, 480, &s));
    assert(s.picture.top >= 28 + 928 * 424 / 4160 && s.picture.top + s.picture.height <= 28 + 3232 * 424 / 4160 + 1);
    assert(FM_MatteFrame_plan(6240, 4160, 5, 0, 0, &g));
    printf("5%% of 6240x4160: file %ux%u photo %ux%u border %u; share within %.3f %%, bend within %.2f rows, "
           "at least %.3f of the short side used\n", g.window.width, g.window.height, g.photo.width, g.photo.height,
           g.photo.left - g.window.left, worst_share, worst_bend, least_used);
    assert(FM_MatteFrame_scaled(6240, 4160, 5, &g));
    printf("the photo's own proportions: file %ux%u photo %ux%u borders %u and %u; borders within %.2f pixels, bend within %.2f rows\n",
           g.window.width, g.window.height, g.photo.width, g.photo.height, g.photo.left - g.window.left,
           g.photo.top - g.window.top, worst_scaled_share, worst_scaled_bend);
}

/* ---- The pixels, against a floating-point model that reads an untouched copy. ---- */

enum { WIDTH = 256, HEIGHT = 176, PITCH = 2 * WIDTH + 32 };
static _Alignas(8) uint8_t original[PITCH * HEIGHT], plane[PITCH * HEIGHT], work[64 * 1024];

static double cubic(double x, double b)
{
    double c = (1 - b) / 2;
    x = fabs(x);
    if (x < 1)
        return ((12 - 9 * b - 6 * c) * x * x * x + (-18 + 12 * b + 6 * c) * x * x + 6 - 2 * b) / 6;
    if (x < 2)
        return ((-b - 6 * c) * x * x * x + (6 * b + 30 * c) * x * x + (-12 * b - 48 * c) * x + 8 * b + 24 * c) / 6;
    return 0;
}

/* Channel 0 is luma, 1 and 2 the colors, one per two pixels. */
static double channel(int x, int y, unsigned int c)
{
    return original[y * PITCH + (c ? x * 4 + (int)c + 1 : x / 2 * 4 + x % 2)];
}

static double tap(double at, int i, int size, int *index)
{
    int place = (int)floor(at) + i;
    (void)size;
    *index = place < 0 ? 0 : place >= size ? size - 1 : place;
    return at - place;
}

static double expected(const struct FM_crop_layout *g, unsigned int x, unsigned int y, unsigned int c)
{
    double sx = (double)g->picture.width / g->photo.width, sy = (double)g->picture.height / g->photo.height;
    double b = ((sx > sy ? sx : sy) - 1) * 4 / 3, sum = 0;
    if (b > 1)
        b = 1;
    int width = (int)g->picture.width / (c ? 2 : 1), column = (int)(x - g->photo.left) / (c ? 2 : 1);
    double u = (column + 0.5) * sx - 0.5, v = (y - g->photo.top + 0.5) * sy - 0.5;
    for (int j = -1; j < 3; ++j) {
        int row, col;
        double wy = cubic(tap(v, j, (int)g->picture.height, &row), b), line = 0;
        for (int i = -1; i < 3; ++i) {
            double wx = cubic(tap(u, i, width, &col), b);
            line += wx * channel((int)g->picture.left / (c ? 2 : 1) + col, (int)g->picture.top + row, c);
        }
        sum += wy * (line < 0 ? 0 : line > 255 ? 255 : line);
    }
    return sum < 0 ? 0 : sum > 255 ? 255 : sum;
}

static double largest, squares;
static unsigned long samples;

static void draw(const struct FM_crop_layout *g, uint8_t luma, unsigned int rows)
{
    size_t bytes = plain_bytes(g);
    struct FM_MatteInset inset;
    assert(bytes && bytes <= sizeof work - 64);
    memcpy(plane, original, sizeof plane);
    memset(work, 0xa5, sizeof work);
    assert(!FM_Matte_inset(plane, sizeof plane, PITCH, *g, &FM_Matte_fourTaps, luma, work, bytes - 1));
    assert(FM_Matte_insetPlan(*g, &FM_Matte_fourTaps, &inset) && FM_Matte_insetSteps(&inset) == g->window.height);
    assert(FM_Matte_insetFits(&inset, plane, PITCH));
    FM_Matte_insetBegin(plane, PITCH, &inset, work);
    assert(!memcmp(plane, original, sizeof plane));
    for (unsigned int step = 0; step < g->window.height + rows; step += rows)
        FM_Matte_insetRows(plane, PITCH, &inset, luma, work, step, rows);
    for (size_t i = bytes; i < sizeof work; ++i)
        assert(work[i] == 0xa5);
    for (unsigned int y = 0; y < HEIGHT; ++y)
        for (unsigned int i = 0; i < PITCH; ++i) {
            unsigned int x = i / 4 * 2 + (i % 4 == 1), c = i % 4 >= 2 ? i % 4 - 1 : 0;
            uint8_t got = plane[PITCH * y + i];
            if (x - g->window.left >= g->window.width || y - g->window.top >= g->window.height)
                assert(got == original[PITCH * y + i]);
            else if (x - g->photo.left >= g->photo.width || y - g->photo.top >= g->photo.height)
                assert(got == (c ? 128 : luma));
            else {
                double error = fabs(got - expected(g, x, y, c));
                if (error > largest)
                    largest = error;
                squares += error * error;
                ++samples;
            }
        }
}

/* The rows around the one that keeps its place are there already: the others come out as if all had been drawn here. */
static void check_resumed(const struct FM_crop_layout *g)
{
    static uint8_t whole[sizeof plane];
    const unsigned int height = g->photo.height, below_top = g->photo.top - g->picture.top;
    struct FM_MatteInset all, rest;
    unsigned int checked = 0;
    draw(g, 40, 1000);
    memcpy(whole, plane, sizeof plane);
    assert(FM_Matte_insetPlan(*g, &FM_Matte_fourTaps, &all));
    rest = all;
    assert(!FM_Matte_insetResume(&rest, 0, height + 1) && !FM_Matte_insetResume(&rest, all.up + 1, height) &&
           !FM_Matte_insetResume(&rest, 0, all.down - 1) && !memcmp(&rest, &all, sizeof all));
    for (unsigned int first = 0; first <= all.up; first += 3)
        for (unsigned int end = all.down; end <= height; end += 5) {
            /* Only where the next rows read none of those rows of the picture. */
            if ((first && (FM_Matte_insetSource(&all, first - 1) >> 16) + 2 >= below_top + first) ||
                (end < height && (FM_Matte_insetSource(&all, end) >> 16) < below_top + end + 1))
                continue;
            rest = all;
            assert(FM_Matte_insetResume(&rest, first, end) && FM_Matte_insetSteps(&rest) == g->window.height - (end - first));
            memcpy(plane, original, sizeof plane);
            for (unsigned int row = first; row < end; ++row)
                memcpy(plane + (g->photo.top + row) * PITCH + 2 * g->window.left,
                       whole + (g->photo.top + row) * PITCH + 2 * g->window.left, 2 * g->window.width);
            FM_Matte_insetBegin(plane, PITCH, &rest, work);
            for (unsigned int step = 0; step < FM_Matte_insetSteps(&rest); step += 7)
                FM_Matte_insetRows(plane, PITCH, &rest, 40, work, step, 7);
            assert(!memcmp(plane, whole, sizeof plane));
            ++checked;
        }
    printf("%u pictures finished from a row on\n", checked);
    assert(checked > 10);
}

static void check_pixels(int kind, double most, double typical)
{
    for (unsigned int y = 0; y < HEIGHT; ++y)
        for (unsigned int i = 0; i < PITCH; ++i) {
            unsigned int x = i / 4 * 2 + (i % 4 == 1);
            double wave = 128 + 100 * sin(x * 0.31 + i % 4) * cos(y * 0.27);
            original[y * PITCH + i] = kind == 0 ? (uint8_t)((y * PITCH + i) * 747796405u >> 19) :
                                      kind == 1 ? (uint8_t)wave : (uint8_t)(i % 4 < 2 ? 235 : i % 4 == 2 ? 90 : 255);
        }
    largest = squares = 0;
    samples = 0;
    static const struct FM_crop_layout layouts[] = {
        {{0, 0, 256, 176}, {8, 0, 240, 176}, {20, 12, 216, 152}, 0},          /* even border */
        {{0, 0, 256, 176}, {40, 0, 176, 176}, {68, 60, 120, 82}, 0},          /* wide border */
        {{16, 24, 224, 128}, {16, 24, 224, 128}, {80, 100, 72, 42}, 0},       /* off center, inside a crop */
        {{16, 24, 224, 128}, {0, 0, 256, 176}, {18, 26, 220, 126}, 0},        /* border larger than the picture */
        {{32, 32, 200, 120}, {32, 32, 200, 120}, {32, 32, 200, 118}, 0},      /* pulled to the first row */
        {{32, 32, 200, 120}, {32, 32, 200, 120}, {40, 36, 192, 116}, 0},      /* pulled to the last row */
        {{32, 32, 200, 120}, {32, 32, 200, 120}, {32, 32, 200, 120}, 0},      /* the same size: no change */
        {{0, 0, 256, 176}, {0, 0, 256, 176}, {90, 60, 58, 40}, 0},            /* 4.4 to 1 */
    };
    static const unsigned int steps[] = {1, 3, 16, 1000};
    for (unsigned int i = 0; i < sizeof layouts / sizeof *layouts; ++i)
        for (unsigned int k = 0; k < 4; ++k)
            draw(&layouts[i], (uint8_t)(k * 85), steps[k]);
    check_resumed(&layouts[1]);
    check_resumed(&layouts[7]);
    double rms = sqrt(squares / samples);
    printf("picture %d: largest difference %.2f, rms %.3f\n", kind, largest, rms);
    assert(largest <= most && rms <= typical);
}

int main(void)
{
    check_layouts();
    check_pixels(0, 9, 1.4);        /* noise: weights and positions in steps of 1/128 and 1/64 */
    check_pixels(1, 3, 0.6);
    check_pixels(2, 0.51, 0.01);    /* a flat color stays exactly that color */
    struct FM_crop_layout bad = {{0, 0, 64, 64}, {0, 0, 64, 64}, {8, 8, 80, 40}, 0};
    assert(!plain_bytes(&bad));
    bad.photo = (struct FM_crop_rect){9, 8, 40, 40};
    assert(!plain_bytes(&bad));
    bad.photo = (struct FM_crop_rect){8, 8, 8, 8};
    assert(!plain_bytes(&bad));                /* eight to one */
    puts("ok");
    return 0;
}
