#include "framing_guides_drawing.h"
#include "framing_guides.h"

#include <assert.h>

#define S FRAMING_GUIDES_SUBPIXEL

/* Every shape of one guide, collected from the sink. */
struct drawing {
    unsigned int boxes, strokes;
    struct framing_guides_box box[16];
    struct framing_guides_stroke stroke[80];
};

static void collect_box(void *context, const struct framing_guides_box *box)
{
    struct drawing *d = context;
    assert(d->boxes < 16);
    d->box[d->boxes++] = *box;
}

static void collect_stroke(void *context, const struct framing_guides_stroke *stroke)
{
    struct drawing *d = context;
    assert(d->strokes < 80);
    d->stroke[d->strokes++] = *stroke;
}

static int draw(struct drawing *d, int guide, int l, int t, int w, int h)
{
    const struct framing_guides_sink sink = {collect_box, collect_stroke, d};
    d->boxes = d->strokes = 0;
    return framing_guides_draw(&sink, guide, l, t, w, h);
}

/* Every stroke ends inside the picture, give or take half a stroke. */
static void check_inside(const struct drawing *d, int l, int t, int w, int h)
{
    for (unsigned int i = 0; i < d->boxes; ++i) {
        const struct framing_guides_box *b = &d->box[i];
        assert(b->x >= l && b->y >= t && b->x + b->width <= l + w && b->y + b->height <= t + h);
    }
    for (unsigned int i = 0; i < d->strokes; ++i) {
        const struct framing_guides_stroke *s = &d->stroke[i];
        const int slack = s->width / 2 + 1;
        assert(s->x0 >= l * S - slack && s->x1 >= l * S - slack);
        assert(s->x0 <= (l + w) * S + slack && s->x1 <= (l + w) * S + slack);
        assert(s->y0 >= t * S - slack && s->y1 >= t * S - slack);
        assert(s->y0 <= (t + h) * S + slack && s->y1 <= (t + h) * S + slack);
    }
}

int main(void)
{
    struct drawing d;

    /* GRID 9 over the 720x480 3:2 picture: the X70 overlay's 2-pixel lines. */
    assert(draw(&d, FRAMING_GUIDES_GRID_9, 0, 0, 720, 480));
    assert(d.boxes == 4 && d.strokes == 0);
    assert(d.box[0].x == 239 && d.box[0].width == 2 && d.box[0].height == 480);
    assert(d.box[1].x == 479);
    assert(d.box[2].y == 159 && d.box[2].width == 720 && d.box[3].y == 319);

    /* GRID 24 is six columns by four rows. */
    assert(draw(&d, FRAMING_GUIDES_GRID_24, 0, 0, 720, 480));
    assert(d.boxes == 8 && d.box[0].x == 119 && d.box[5].y == 119);

    /* HD FRAMING: horizontals on 3:2, verticals on a wider picture. */
    assert(draw(&d, FRAMING_GUIDES_HD_FRAMING, 0, 0, 720, 480));
    assert(d.boxes == 2 && d.box[0].y == 37 && d.box[0].width == 720 && d.box[1].y == 440);
    assert(draw(&d, FRAMING_GUIDES_HD_FRAMING, 0, 105, 720, 270));
    assert(d.boxes == 2 && d.box[0].height == 270 && d.box[0].x == 120 && d.box[1].x == 598);

    /* GOLDEN RATIO at 0.382 from each edge. */
    assert(draw(&d, FRAMING_GUIDES_GOLDEN_RATIO, 0, 0, 720, 480));
    assert(d.boxes == 4 && d.box[0].y == 183 && d.box[1].y == 480 - 183 - 2);
    assert(d.box[2].x == 275 && d.box[3].x == 720 - 275 - 2);

    /* Every guide fits its arrays and stays inside the picture. */
    for (int guide = FRAMING_GUIDES_GRID_9; guide <= FRAMING_GUIDES_DYNAMIC_SYMMETRY; ++guide) {
        assert(draw(&d, guide, 40, 20, 640, 427));
        assert(d.boxes + d.strokes > 0);
        check_inside(&d, 40, 20, 640, 427);
    }

    /* A spiral is its golden rectangle's outline, a divider per square and
     * the arcs, and BOTTOM RIGHT mirrors BOTTOM LEFT across the picture. */
    {
        struct drawing left, right;
        assert(draw(&left, FRAMING_GUIDES_SPIRAL_BOTTOM_LEFT, 0, 0, 720, 480));
        assert(draw(&right, FRAMING_GUIDES_SPIRAL_BOTTOM_LEFT + 1, 0, 0, 720, 480));
        assert(left.boxes == 4 && left.strokes > 20 && left.strokes == right.strokes);
        for (unsigned int i = 0; i < left.strokes; ++i) {
            assert(left.stroke[i].x0 + right.stroke[i].x0 == 720 * S);
            assert(left.stroke[i].y0 == right.stroke[i].y0);
        }
        /* A 3:2 picture is narrower than golden: its golden rectangle is 720x445, centered. */
        assert(left.box[0].width == 720 && left.box[0].y == 17 && left.box[2].height == 445 - 4);
        /* The first arc starts at the bottom-right corner of the bottom-left spiral. */
        assert(left.stroke[1].x0 == 720 * S && left.stroke[1].y0 == (17 + 445) * S);
    }

    /* DYNAMIC SYMMETRY: six lines, four eye lines, four dots of eight strokes. */
    assert(draw(&d, FRAMING_GUIDES_DYNAMIC_SYMMETRY, 0, 0, 720, 480));
    assert(d.boxes == 0 && d.strokes == 10 + 4 * 8);
    assert(d.stroke[2].x1 == 320 * S && d.stroke[2].y1 == 480 * S);   /* 480 * 480 / 720 */

    /* NONE and the other values draw nothing; nor does a tiny picture. */
    assert(!draw(&d, 0, 0, 0, 720, 480));
    assert(!draw(&d, 10, 0, 0, 720, 480));
    assert(!draw(&d, FRAMING_GUIDES_GRID_9, 0, 0, 4, 4));
    assert(d.boxes == 0 && d.strokes == 0);
    return 0;
}
