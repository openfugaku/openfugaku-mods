#include "framing_guides.h"

#include <assert.h>

/* Every planned row's spans are sorted, disjoint and inside the picture. */
static void check_rows(const struct framing_guides_plan *plan, unsigned int *painted)
{
    struct osd_rle_span spans[FRAMING_GUIDES_ROW_SPANS];
    for (int y = plan->top - 2; y < plan->bottom + 2; ++y) {
        unsigned int n = framing_guides_row(plan, y, 0xffffffd0u, spans);
        if (y < plan->top || y >= plan->bottom)
            assert(n == 0);
        for (unsigned int i = 0; i < n; ++i) {
            assert((int)spans[i].x0 >= plan->left && (int)spans[i].x1 <= plan->right);
            assert(spans[i].x0 < spans[i].x1 && spans[i].color == 0xffffffd0u);
            if (i)
                assert(spans[i - 1].x1 < spans[i].x0);
            *painted += spans[i].x1 - spans[i].x0;
        }
    }
}

int main(void)
{
    struct framing_guides_plan plan;
    struct osd_rle_span spans[FRAMING_GUIDES_ROW_SPANS];
    int l, t, w, h;

    /* A 720x480 frame is 3:2 already; a 1280x960 frame letterboxes to 1280x853. */
    framing_guides_area(720, 480, &l, &t, &w, &h);
    assert(l == 0 && t == 0 && w == 720 && h == 480);
    framing_guides_area(1280, 960, &l, &t, &w, &h);
    assert(l == 0 && t == 53 && w == 1280 && h == 853);

    /* GOLDEN RATIO: verticals at 0.382 and 0.618, a full-width line on the horizontals. */
    assert(framing_guides_plan(&plan, FRAMING_GUIDES_GOLDEN_RATIO, 0, 0, 720, 480, 2));
    assert(plan.vertical[0] == 275 && plan.vertical[1] == 444);
    assert(plan.horizontal[0] == 183 && plan.horizontal[1] == 296);
    assert(framing_guides_row(&plan, 10, 1, spans) == 2);
    assert(spans[0].x0 == 274 && spans[0].x1 == 276 && spans[1].x0 == 443);
    assert(framing_guides_row(&plan, 183, 1, spans) == 1);
    assert(spans[0].x0 == 0 && spans[0].x1 == 720);

    /* The X-T5 walk saw 634 blank rows out of 640. They still need both verticals. */
    assert(framing_guides_plan(&plan, FRAMING_GUIDES_GOLDEN_RATIO, 0, 0, 960, 640, 2));
    unsigned int count = framing_guides_row(&plan, 10, 0xffffffd0u, spans);
    unsigned char encoded[64];
    assert(count == 2);
    assert(spans[0].x0 == 365 && spans[1].x0 == 592);
    unsigned int bytes = osd_rle_overlay_row(encoded, sizeof encoded, 0, 0, 960, spans, count, 1);
    assert(bytes == 7 * OSD_RLE_RUN_BYTES);
    unsigned int x = 0;
    for (unsigned int i = 0; i < bytes; i += OSD_RLE_RUN_BYTES) {
        for (unsigned int j = 0; j <= encoded[i + 4]; ++j, ++x) {
            int white = (365 <= x && x < 367) || (592 <= x && x < 594);
            assert(encoded[i] == (white ? 0xd0 : 0));
        }
    }
    assert(x == 960);
    assert(!osd_rle_overlay_row(encoded, bytes - 1, 0, 0, 960, spans, count, 0));

    /* Values that draw no guide, and a degenerate picture. */
    assert(!framing_guides_plan(&plan, -1, 0, 0, 720, 480, 2));
    assert(!framing_guides_plan(&plan, 3, 0, 0, 720, 480, 2));
    assert(!framing_guides_plan(&plan, FRAMING_GUIDES_GOLDEN_RATIO, 0, 0, 2, 2, 2));

    /* Every other guide plans and paints rows inside the picture. */
    for (int guide = FRAMING_GUIDES_SPIRAL_BOTTOM_LEFT; guide <= FRAMING_GUIDES_DYNAMIC_SYMMETRY; ++guide) {
        unsigned int painted = 0;
        assert(framing_guides_plan(&plan, guide, 0, 53, 1280, 853, 3));
        check_rows(&plan, &painted);
        assert(painted > 853 * 3);
    }
    /* BOTTOM LEFT and BOTTOM RIGHT mirror across the 720-wide golden rectangle's center. */
    {
        struct framing_guides_plan left, right;
        framing_guides_plan(&left, FRAMING_GUIDES_SPIRAL_BOTTOM_LEFT, 0, 0, 720, 480, 2);
        framing_guides_plan(&right, FRAMING_GUIDES_SPIRAL_BOTTOM_LEFT + 1, 0, 0, 720, 480, 2);
        assert(left.arcs == right.arcs && left.arcs > 4);
        for (unsigned int i = 0; i < left.arcs; ++i)
            assert(left.arc[i].cx + right.arc[i].cx == 720 && left.arc[i].cy == right.arc[i].cy);
    }
    return 0;
}
