/* The exposure ladder: a tick per stop, a longer one at 0 and a marker at the
 * value stock's needle would point to, drawn in the needle's box. A value
 * beyond the ladder holds the marker at that end with an arrow past it,
 * pointing away from the ladder; stock's own scale never shows. */
#include "fm_features.h"
#include "fm_ladder_gauge.h"
#include "fm_stock_display.h"

FM_FEATURE("EVF EXPOSURE LADDER");

enum {
    THIRDS_PER_STOP = 3,
    MARKER_EDGE = 1,
};

static const struct FM_StockDisplayColor tick_color = {140, 42, 28};
static const struct FM_StockDisplayColor zero_color = {215, 215, 215};
static const struct FM_StockDisplayColor marker_color = {255, 70, 36};
static const struct FM_StockDisplayColor marker_edge_color = {25, 8, 6};

static void draw(const struct FM_StockDisplayReplaced *item, struct FM_LadderGaugeBox box, int inset,
                 struct FM_StockDisplayColor color)
{
    FM_StockDisplay_box(item, (int16_t)(box.left + inset), (int16_t)(box.top + inset),
                        (uint16_t)(box.width - 2 * inset), (uint16_t)(box.height - 2 * inset), color);
}

static void paint(void *self, const struct FM_StockDisplayReplaced *item)
{
    (void)self;
    const struct FM_LadderGauge gauge = {
        .width = item->width,
        .height = item->height,
        .reach = item->reach,
        .tick_every = THIRDS_PER_STOP,
        .tick_width = 16,
        .tick_height = 2,
        .zero_width = 30,
        .marker_width = 26,
        .marker_height = 8,
        .end_space = 14,
        .arrow_width = 20,
        .arrow_bar_height = 3,
        .arrow_gap = 2,
        .arrow_bars = 3,
    };
    if (!FM_LadderGauge_valid(&gauge))
        return;
    int ticks = FM_LadderGauge_tickCount(&gauge);
    for (int tick = -ticks; tick <= ticks; ++tick)
        draw(item, FM_LadderGauge_tick(&gauge, tick), 0, tick ? tick_color : zero_color);
    if (!item->valued)
        return;
    struct FM_LadderGaugeBox marker = FM_LadderGauge_marker(&gauge, item->value);
    draw(item, marker, 0, marker_edge_color);
    draw(item, marker, MARKER_EDGE, marker_color);
    int side = FM_LadderGauge_beyond(&gauge, item->value);
    if (side)
        for (int bar = 0; bar < gauge.arrow_bars; ++bar)
            draw(item, FM_LadderGauge_arrow(&gauge, side, bar), 0, marker_color);
}

/* Hidden under HIDE FEATURES: stock's needle, untouched. */
static void evf_exposure_ladder(void *packet, const struct FM_StockDisplayChain *next)
{
    if (FM_FEATURE_HIDDEN())
        FM_StockDisplay_next(packet, next);
    else
        FM_StockDisplay_replace(packet, next, FM_STOCK_DISPLAY_PLACE_EXPOSURE_NEEDLE, paint, 0);
}
FM_STOCK_DISPLAY_FILTER(300, evf_exposure_ladder);
