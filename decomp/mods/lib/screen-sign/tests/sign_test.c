#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "fm_screen_sign.h"

enum { W = 40, H = 30, OWN = 0xffffffffu, EDGE = 0x000000c0u };

/* A plus of three by three cells. */
static const uint32_t plus_rows[] = {0x2, 0x7, 0x2};
static const struct FM_ScreenSign plus = {3, 3, plus_rows};

static void render(const struct FM_ScreenSignPlace *place, char picture[H][W + 1])
{
    struct osd_rle_span spans[FM_SCREEN_SIGN_SPANS];
    for (unsigned int y = 0; y < H; ++y) {
        memset(picture[y], '.', W);
        picture[y][W] = 0;
        unsigned int count = FM_ScreenSign_row(place, y, spans);
        assert(count <= FM_SCREEN_SIGN_SPANS);
        for (unsigned int i = 0; i < count; ++i) {
            assert(spans[i].x0 < spans[i].x1 && spans[i].x1 <= W);
            /* Sorted, disjoint, and neighbors of one color joined. */
            if (i) {
                assert(spans[i - 1].x1 <= spans[i].x0);
                assert(spans[i - 1].x1 < spans[i].x0 || spans[i - 1].color != spans[i].color);
            }
            for (unsigned int x = spans[i].x0; x < spans[i].x1; ++x)
                picture[y][x] = spans[i].color == OWN ? '#' : 'o';
        }
    }
}

static void expect(char picture[H][W + 1], unsigned int left, unsigned int top, const char *const *want,
                   unsigned int rows)
{
    unsigned int width = (unsigned int)strlen(want[0]);
    for (unsigned int y = 0; y < H; ++y)
        for (unsigned int x = 0; x < W; ++x) {
            char wanted = '.';
            if (y >= top && y < top + rows && x >= left && x < left + width)
                wanted = want[y - top][x - left];
            if (picture[y][x] != wanted) {
                fprintf(stderr, "pixel %u,%u is %c, expected %c\n", x, y, picture[y][x], wanted);
                assert(0);
            }
        }
}

/* The standard display keeps the sign's own color, whatever the style's
 * color words hold; a styled display gives the style's color, opaque, each
 * channel in its own byte. */
static void check_color(void)
{
    assert(FM_ScreenSign_color(OWN, 0, 0, 0, 0) == OWN);
    assert(FM_ScreenSign_color(OWN, 0, 0xff, 0x14, 0x00) == OWN);
    assert(FM_ScreenSign_color(0x11223344u, 0, 1, 2, 3) == 0x11223344u);
    assert(FM_ScreenSign_color(OWN, 1, 0xff, 0x14, 0x00) == 0xff1400ffu);
    assert(FM_ScreenSign_color(OWN, 1, 0x01, 0x02, 0x03) == 0x010203ffu);
    assert(FM_ScreenSign_color(OWN, 7, 0, 0, 0) == 0x000000ffu);
}

/* What the display that was composed last shows, as the painter told it. */
static unsigned int display;
static unsigned int composes;

/* One composition of the shooting display: the painter paints the state of
 * that moment and tells it. */
static void compose(struct FM_ScreenSignSync *sync, unsigned int state)
{
    display = state;
    ++composes;
    FM_ScreenSign_showed(sync, state);
}

/* A sign that changes on a key: each change asks for exactly one
 * composition, on whichever display stock composes for; a display composed
 * for stock's own reasons needs none; a request that led to no composition
 * is asked again. */
static void check_sync(void)
{
    struct FM_ScreenSignSync sync = {0, 0, 0};
    unsigned int state = 0;

    /* Nothing changed: nothing to ask, before and after a first paint. */
    assert(!FM_ScreenSign_stale(&sync));
    compose(&sync, state);
    assert(!FM_ScreenSign_stale(&sync) && sync.requests == 0);

    /* The key: the state changes with the eye at the viewfinder and stock
     * has nothing to draw. One request, and the composition shows it. */
    state = 1;
    FM_ScreenSign_want(&sync, state);
    assert(FM_ScreenSign_stale(&sync) && sync.requests == 1);
    assert(display == 0);
    compose(&sync, state);
    assert(display == 1 && !FM_ScreenSign_stale(&sync) && sync.requests == 1);

    /* The eye leaves: stock composes the rear screen by itself, the painter
     * paints the same state there, and nothing is asked. */
    compose(&sync, state);
    assert(display == 1 && !FM_ScreenSign_stale(&sync) && sync.requests == 1);

    /* Back at the viewfinder, the key again: one request for that display. */
    compose(&sync, state);
    state = 0;
    FM_ScreenSign_want(&sync, state);
    assert(FM_ScreenSign_stale(&sync) && sync.requests == 2);
    compose(&sync, state);
    assert(display == 0 && !FM_ScreenSign_stale(&sync));

    /* A request that led to no composition is still open at the next look. */
    state = 1;
    FM_ScreenSign_want(&sync, state);
    assert(FM_ScreenSign_stale(&sync) && FM_ScreenSign_stale(&sync) && sync.requests == 4);
    compose(&sync, state);
    assert(!FM_ScreenSign_stale(&sync) && sync.requests == 4);

    /* Changed and changed back before any composition: the display is
     * right as it is. */
    FM_ScreenSign_want(&sync, 0);
    FM_ScreenSign_want(&sync, 1);
    assert(!FM_ScreenSign_stale(&sync) && sync.requests == 4);

    /* Stock composed for its own reason between the change and the look
     * (a readout changed): the sign is already right. */
    FM_ScreenSign_want(&sync, 0);
    compose(&sync, 0);
    assert(display == 0 && !FM_ScreenSign_stale(&sync) && sync.requests == 4);
    assert(composes == 7);
}

int main(void)
{
    char picture[H][W + 1];

    /* One pixel per cell: the plus with an edge around every cell, diagonal
     * neighbors too; the box's corners touch no cell and stay clear. */
    struct FM_ScreenSignPlace place = {&plus, 10, 5, 1, OWN, EDGE};
    assert(FM_ScreenSign_valid(&place));
    render(&place, picture);
    static const char *const edged[] = {
        ".ooo.",
        "oo#oo",
        "o###o",
        "oo#oo",
        ".ooo.",
    };
    expect(picture, 9, 4, edged, 5);

    /* Two pixels per cell: every cell twice as wide and twice as high, the
     * edge two pixels. */
    place.scale = 2;
    render(&place, picture);
    static const char *const doubled[] = {
        "..oooooo..", "..oooooo..",
        "oooo##oooo", "oooo##oooo",
        "oo######oo", "oo######oo",
        "oooo##oooo", "oooo##oooo",
        "..oooooo..", "..oooooo..",
    };
    expect(picture, 8, 3, doubled, 10);

    /* No edge color: the cells alone. */
    place.scale = 1;
    place.edge = 0;
    render(&place, picture);
    static const char *const bare[] = {".#.", "###", ".#."};
    expect(picture, 10, 5, bare, 3);

    /* The widest sign: a full row is one span with an edge cell on each end. */
    static const uint32_t wide_rows[] = {0x3fffffff};
    static const struct FM_ScreenSign wide = {FM_SCREEN_SIGN_CELLS, 1, wide_rows};
    struct FM_ScreenSignPlace widest = {&wide, 2, 2, 1, OWN, EDGE};
    struct osd_rle_span spans[FM_SCREEN_SIGN_SPANS];
    assert(FM_ScreenSign_row(&widest, 2, spans) == 3);
    assert(spans[0].x0 == 1 && spans[0].x1 == 2 && spans[0].color == EDGE);
    assert(spans[1].x0 == 2 && spans[1].x1 == 32 && spans[1].color == OWN);
    assert(spans[2].x0 == 32 && spans[2].x1 == 33 && spans[2].color == EDGE);
    assert(FM_ScreenSign_row(&widest, 1, spans) == 1 && spans[0].x0 == 1 && spans[0].x1 == 33);
    assert(FM_ScreenSign_row(&widest, 0, spans) == 0);
    assert(FM_ScreenSign_row(&widest, 4, spans) == 0);

    /* Places that cannot be drawn give no rows. */
    struct FM_ScreenSignPlace bad = place;
    bad.scale = 0;
    assert(!FM_ScreenSign_valid(&bad) && !FM_ScreenSign_row(&bad, 5, spans));
    bad = place;
    bad.left = 0;
    assert(!FM_ScreenSign_valid(&bad) && !FM_ScreenSign_row(&bad, 5, spans));
    static const struct FM_ScreenSign too_wide = {FM_SCREEN_SIGN_CELLS + 1, 1, wide_rows};
    bad = place;
    bad.sign = &too_wide;
    assert(!FM_ScreenSign_valid(&bad) && !FM_ScreenSign_row(&bad, 5, spans));
    assert(!FM_ScreenSign_valid(0) && !FM_ScreenSign_row(0, 5, spans));

    check_color();
    check_sync();
    return 0;
}
