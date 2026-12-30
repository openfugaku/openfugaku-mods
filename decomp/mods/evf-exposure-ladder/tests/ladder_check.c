/* The ladder in each state stock's Classic Display needle can be in, as the
 * painter draws it in the 60x220 needle box with stock's narrow reach of 9
 * thirds: on the ladder, at its ends, just and far beyond it on both sides,
 * and off the scale with no value read; and the hidden feature passing
 * stock's needle on untouched. */
#include <stdio.h>
#include <string.h>
#include "fm_stock_display.h"

int check_feature_hidden;

enum { CAPACITY = 32 };
static struct drawn {
    int left, top, width, height;
    struct FM_StockDisplayColor color;
} boxes[CAPACITY];
static int box_count, forwarded, replaced;
static struct FM_StockDisplayReplaced state;

void FM_StockDisplay_box(const struct FM_StockDisplayReplaced *item, int16_t left, int16_t top,
                         uint16_t width, uint16_t height, struct FM_StockDisplayColor color)
{
    (void)item;
    if (box_count < CAPACITY)
        boxes[box_count] = (struct drawn){left, top, width, height, color};
    ++box_count;
}

void FM_StockDisplay_next(void *packet, const struct FM_StockDisplayChain *next)
{
    (void)packet;
    (void)next;
    ++forwarded;
}

void FM_StockDisplay_replace(void *packet, const struct FM_StockDisplayChain *next,
                             enum FM_StockDisplayPlace place, FM_StockDisplayPainter painter, void *self)
{
    (void)packet;
    (void)next;
    if (place == FM_STOCK_DISPLAY_PLACE_EXPOSURE_NEEDLE) {
        ++replaced;
        painter(self, &state);
    }
}

/* The mod itself, so the check calls the filter it declares (a static). */
#include "../ladder.c"

static int failures;

static void run(int value, int valued)
{
    state = (struct FM_StockDisplayReplaced){.width = 60, .height = 220, .value = (int16_t)value, .reach = 9,
                                            .valued = (uint8_t)valued};
    box_count = forwarded = replaced = 0;
    memset(boxes, 0, sizeof boxes);
    int packet = 0;
    fm_stock_display_filter_evf_exposure_ladder(&packet, 0);
}

static int is_marker_color(struct FM_StockDisplayColor color)
{
    return color.red == 255 && color.green == 70 && color.blue == 36;
}

/* Rows of the marker's red fill (box 8, inside its edge at box 7). */
static int marker_top(void)
{
    return boxes[8].top - 1;
}

static void expect(const char *name, int condition)
{
    if (!condition) {
        printf("%s\n", name);
        ++failures;
    }
}

int main(void)
{
    /* Ticks 0..6 (bottom to top), marker edge 7, marker 8, arrow 9..11. */
    static const struct {
        const char *name;
        int value, valued;
        int boxes, marker_top, arrow_top;
    } states[] = {
        {"0", 0, 1, 9, 106, -1},
        {"+1 stop", 3, 1, 9, 75, -1},
        {"top end", 9, 1, 9, 14, -1},
        {"bottom end", -9, 1, 9, 198, -1},
        {"just over", 10, 1, 12, 14, 9},
        {"over the wide scale", 15, 1, 12, 14, 9},
        {"far over", 40, 1, 12, 14, 9},
        {"just under", -10, 1, 12, 198, 208},
        {"far under", -40, 1, 12, 198, 208},
        {"off the scale, no side", 0, 0, 7, -1, -1},
    };
    for (unsigned i = 0; i < sizeof states / sizeof states[0]; ++i) {
        run(states[i].value, states[i].valued);
        char name[96];
        snprintf(name, sizeof name, "%s: %d boxes, expected %d", states[i].name, box_count, states[i].boxes);
        expect(name, replaced == 1 && !forwarded && box_count == states[i].boxes);
        if (states[i].marker_top >= 0) {
            snprintf(name, sizeof name, "%s: marker at row %d, expected %d", states[i].name, marker_top(),
                     states[i].marker_top);
            expect(name, marker_top() == states[i].marker_top && is_marker_color(boxes[8].color));
        }
        if (states[i].arrow_top >= 0) {
            snprintf(name, sizeof name, "%s: arrow at row %d, expected %d", states[i].name, boxes[9].top,
                     states[i].arrow_top);
            expect(name, boxes[9].top == states[i].arrow_top && boxes[9].width == 20 &&
                             is_marker_color(boxes[9].color) && is_marker_color(boxes[11].color) &&
                             boxes[11].width < boxes[10].width && boxes[10].width < boxes[9].width);
        }
        /* Every box inside the needle's box: nothing of stock shows around it. */
        for (int b = 0; b < box_count && b < CAPACITY; ++b) {
            snprintf(name, sizeof name, "%s: box %d outside", states[i].name, b);
            expect(name, boxes[b].left >= 0 && boxes[b].top >= 0 && boxes[b].left + boxes[b].width <= 60 &&
                             boxes[b].top + boxes[b].height <= 220);
        }
    }
    /* The over arrow sits above the top tick, the under arrow below the bottom one. */
    run(12, 1);
    int top_tick = boxes[6].top;
    expect("over arrow above the top tick", boxes[11].top + boxes[11].height <= top_tick && boxes[11].top < boxes[9].top);
    run(-12, 1);
    int bottom_tick = boxes[0].top + boxes[0].height;
    expect("under arrow below the bottom tick", boxes[9].top >= bottom_tick && boxes[11].top > boxes[9].top);

    /* Hidden: stock's needle goes on, nothing is painted. */
    check_feature_hidden = 1;
    run(15, 1);
    expect("hidden: forwarded unchanged", forwarded == 1 && !replaced && box_count == 0);
    check_feature_hidden = 0;

    return failures ? 1 : 0;
}
