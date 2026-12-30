/* The stock icons' painter (xt3_film_icons.c) against the plain way to paint a path, which looks at
 * every edge for every line: the same pixels for many random paths, for paths with more crossings on
 * a line than it keeps, and for edges on and beyond the cell's border. */
#include "../../xt3_film_icons.c"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

unsigned int icon_kind(unsigned int id) { (void)id; return 0; }
const void *icon_data(unsigned int id) { (void)id; return 0; }
void FM_FocalHostProvider_renderViewport(unsigned short *width, unsigned short *height) { *width = *height = 0; }
void *x70_malloc_stock(unsigned int bytes) { (void)bytes; return 0; }
void x70_free(void *block) { (void)block; }
unsigned int x70_utf8_encode(char *out, unsigned int code) { (void)out; (void)code; return 0; }

static unsigned int plain_crossings(struct crossing *out, unsigned int subpaths, int line, unsigned int *all)
{
    unsigned int count = 0, sub, i;
    *all = 0;
    for (sub = 0; sub < subpaths; ++sub) {
        unsigned int first = icon_subpaths[sub], end = icon_subpaths[sub + 1];
        for (i = first; i < end; ++i) {
            struct point a = icon_points[i], b = icon_points[i + 1 < end ? i + 1 : first];
            struct crossing found;
            unsigned int at;
            if (a.y == b.y || (a.y <= line) == (b.y <= line)) continue;
            ++*all;
            if (count >= MAX_CROSSINGS) continue;
            found.x = (short)(a.x + (line - a.y) * (b.x - a.x) / (b.y - a.y));
            found.direction = b.y > a.y ? 1 : -1;
            for (at = count++; at && out[at - 1].x > found.x; --at) out[at] = out[at - 1];
            out[at] = found;
        }
    }
    return count;
}

/* Returns the most edges one line crosses. */
static unsigned int plain_fill(unsigned char *cell, const struct canvas *c, unsigned int subpaths, int even_odd,
                               int erase)
{
    int row, sample, width = c->cell_width;
    unsigned int most = 0;
    for (row = 0; row < c->cell_height; ++row) {
        unsigned short coverage[BADGE_MAX_WIDTH] = {0};
        unsigned char *alpha = cell + row * width;
        int column;
        for (sample = 0; sample < SAMPLES; ++sample) {
            struct crossing crossing[MAX_CROSSINGS];
            unsigned int all, i, count = plain_crossings(crossing, subpaths,
                row * SUBPIXEL + sample * (SUBPIXEL / SAMPLES) + SUBPIXEL / (2 * SAMPLES), &all);
            int winding = 0, start = 0;
            if (all > most) most = all;
            for (i = 0; i < count; ++i) {
                int before = even_odd ? (int)(i & 1u) : winding != 0, after;
                winding += crossing[i].direction;
                after = even_odd ? !before : winding != 0;
                if (!before && after) start = crossing[i].x;
                else if (before && !after) add_span(coverage, start, crossing[i].x, width);
            }
        }
        for (column = 0; column < width; ++column) {
            int cover = coverage[column] * 255 / (SUBPIXEL * SAMPLES);
            int value = erase ? alpha[column] - cover : alpha[column] + cover;
            alpha[column] = (unsigned char)(value > 255 ? 255 : value < 0 ? 0 : value);
        }
    }
    return most;
}

static unsigned int compare(const struct canvas *c, unsigned int subpaths, int even_odd, int erase)
{
    static unsigned char plain[ALPHA_BYTES];
    unsigned int cells = (unsigned int)(c->cell_width * c->cell_height), most;
    memcpy(plain, icon_alpha, cells);
    most = plain_fill(plain, c, subpaths, even_odd, erase);
    fill(c, subpaths, even_odd, erase);
    assert(!memcmp(plain, icon_alpha, cells));
    return most;
}

static int below(int limit) { return rand() % limit; }

/* A path of random subpaths: `reach` 1/16 pixels around the cell, steps of at most `step` or anywhere (0). */
static unsigned int random_path(const struct canvas *c, unsigned int points, int step)
{
    unsigned int count = 0, subpaths = 0, reach = 200;
    int x = 0, y = 0, wide = c->cell_width * SUBPIXEL + 2 * (int)reach, high = c->cell_height * SUBPIXEL + 2 * (int)reach;
    while (count < points && subpaths < MAX_SUBPATHS) {
        unsigned int length = below(8) ? 3u + (unsigned int)below(40) : (unsigned int)below(3);
        icon_subpaths[subpaths++] = (unsigned short)count;
        x = below(wide) - (int)reach;
        y = below(high) - (int)reach;
        while (length-- && count < points) {
            icon_points[count++] = (struct point){(short)x, (short)y};
            if (step) x += below(2 * step + 1) - step, y += below(4) ? below(2 * step + 1) - step : 0;
            else x = below(wide) - (int)reach, y = below(high) - (int)reach;
            if (abs(x) > 20000 || abs(y) > 20000) x = y = 0;
        }
    }
    icon_subpaths[subpaths] = (unsigned short)count;
    return subpaths;
}

int main(void)
{
    assert(icon_work_ready());
    static const short sizes[][2] = {{PICKER_WIDTH, PICKER_HEIGHT}, {QUICK_WIDTH, QUICK_HEIGHT},
                                     {BADGE_MAX_WIDTH, BADGE_MAX_HEIGHT}, {57, BADGE_HEIGHT}, {1, 1},
                                     {QUICK_WIDTH * 15 / 8, QUICK_MAX_HEIGHT}};
    static const short steps[] = {0, 6, 40, 200};
    unsigned int round, most = 0, crowded = 0, i;
    for (round = 0; round < 6000; ++round) {
        struct canvas c = {.cell_width = sizes[round % 6][0], .cell_height = sizes[round % 6][1]};
        unsigned int layer;
        for (i = 0; i < ALPHA_BYTES; ++i) icon_alpha[i] = (unsigned char)(round & 1u ? rand() : 0);
        for (layer = 0; layer < 3; ++layer) {
            unsigned int points = round % 7 ? 1u + (unsigned int)below(120) : 1u + (unsigned int)below(MAX_POINTS - 1);
            unsigned int subpaths = random_path(&c, points, steps[below(4)]);
            unsigned int edges = compare(&c, subpaths, below(2), layer == 1);
            crowded += edges > MAX_CROSSINGS;
            if (edges > most) most = edges;
        }
    }
    assert(crowded > 100 && most > 2 * MAX_CROSSINGS); /* the lists did overflow */
    printf("film icons: %u paths, %u of them crowded, at most %u edges on a line\n", 3 * round, crowded, most);
    return 0;
}
