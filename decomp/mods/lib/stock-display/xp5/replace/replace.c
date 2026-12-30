/* FM_StockDisplay_replace and FM_StockDisplay_box for the X-Processor 5
 * widget draw.
 *
 * The exposure needle is one record of the body's needle kind and size, in
 * one of three sets of atlas frames: the narrow scale, one frame per third of
 * a stop around STOCK_EXPOSURE_NEEDLE_CENTER out to REACH; the wide scale,
 * the same around WIDE_CENTER out to WIDE_REACH; and one picture of the
 * empty scale (OFF_SCALE) that stock shows instead of the narrow scale's
 * needle for a value beyond REACH. That picture does not tell the side, so
 * the value comes from stock's own reader of the needle's position
 * (POSITION: 0 .. 2 * WIDE_REACH, WIDE_REACH at 0), which stock's meter
 * draw calls just before, on the same task. The reader gives WIDE_REACH
 * also for a value beyond the wide scale; there the value is the metered
 * deviation itself, a signed byte in thirds at DEVIATION_OFFSET into the
 * block DEVIATION_BASE points to, which is what the reader reads in manual
 * exposure (exposure compensation, its other source, stays within the wide
 * scale). A painter's boxes are records
 * of their own, sent down the rest of the chain in the needle's place; the
 * needle's record is read and never written (stock passes records that are
 * its static data).
 *
 * FM_StockDisplay_styleColor: the needle is the Classic Display's own item,
 * and stock draws it in every display update of that display. A filter of
 * this part's own, ahead of every mod's, notes the display update a needle
 * was drawn in; the display is the Classic Display while that is the last
 * finished update or the one under way. Its color is the foreground stock's
 * static records of the display's readouts carry (CLASSIC_COLOR: red, green,
 * blue from bit 16 down); the needle's own records are black, their
 * pictures carry the color. */
#include <stdbool.h>
#include "../../include/fm_stock_display.h"
#include "../../include/fm_stock_display_style.h"
#include "fm_stock_display_xp5_chain.h"
#include "fm_stock_display_xp5_item.h"
#include "fm_stock_display_xp5_update.h"
#include "stock_display_xp5_replace_target.generated.h"

#define KIND STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_KIND
#define WIDTH STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_WIDTH
#define HEIGHT STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_HEIGHT
#define CENTER STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_CENTER
/* The reaches are compared with signed values: the generator writes every
 * number unsigned. */
#define REACH ((int)STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_REACH)
#define WIDE_CENTER STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_WIDE_CENTER
#define WIDE_REACH ((int)STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_WIDE_REACH)
#define OFF_SCALE STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_OFF_SCALE
#define POSITION STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_POSITION
#define DEVIATION_BASE STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_DEVIATION_BASE
#define DEVIATION_OFFSET STOCK_DISPLAY_XP5_REPLACE_STOCK_EXPOSURE_NEEDLE_DEVIATION_OFFSET
#define CLASSIC_COLOR STOCK_DISPLAY_XP5_REPLACE_STOCK_CLASSIC_DISPLAY_COLOR

typedef uint32_t (*position_fn)(void);

/* What FM_StockDisplay_box needs beside the painter's view, which is first so
 * the painter's pointer is this one. */
struct painting {
    struct FM_StockDisplayReplaced item;
    int16_t left, top;
    const struct FM_StockDisplayChain *next;
};

static bool on(uint64_t resource, uint64_t center, uint64_t reach)
{
    return resource - (center - reach) <= 2u * reach;
}

static bool needle(const struct FM_StockDisplayXp5Item *record)
{
    return record->kind == KIND && record->width == WIDTH && record->height == HEIGHT &&
           (on(record->resource, CENTER, REACH) || on(record->resource, WIDE_CENTER, WIDE_REACH) ||
            record->resource == OFF_SCALE);
}

/* When the needle was last drawn: the display updates finished by then, plus
 * 1; 0 before the first. Then, for checks and emulator runs: needles seen,
 * and the most display updates that ended between two of them (1 while
 * stock draws the needle in every update). */
struct FM_StockDisplayXp5Style {
    uint32_t stamp;
    uint32_t needles, widest;
};
volatile struct FM_StockDisplayXp5Style FM_StockDisplayXp5_style;

static void note_style(void)
{
    volatile struct FM_StockDisplayXp5Style *style = &FM_StockDisplayXp5_style;
    uint32_t stamp = FM_StockDisplayXp5_updates() + 1u;
    if (style->stamp && stamp - style->stamp > style->widest)
        style->widest = stamp - style->stamp;
    style->stamp = stamp;
    ++style->needles;
}

/* Stock's own draws only: a collecting run draws nothing. */
void FM_StockDisplayXp5_styleFilter(void *packet, const struct FM_StockDisplayChain *next);
void FM_StockDisplayXp5_styleFilter(void *packet, const struct FM_StockDisplayChain *next)
{
    if (needle(packet) && !FM_StockDisplay_collecting(next))
        note_style();
    FM_StockDisplay_next(packet, next);
}
FM_STOCK_DISPLAY_FILTER(010, FM_StockDisplayXp5_styleFilter);

int FM_StockDisplay_styleColor(struct FM_StockDisplayColor *color)
{
    uint32_t stamp = FM_StockDisplayXp5_style.stamp;
    /* Drawn in the update under way (0) or in the last finished one (1). */
    if (!stamp || FM_StockDisplayXp5_updates() + 1u - stamp > 1u)
        return 0;
    *color = (struct FM_StockDisplayColor){(uint8_t)(CLASSIC_COLOR >> 16), (uint8_t)(CLASSIC_COLOR >> 8),
                                           (uint8_t)CLASSIC_COLOR};
    return 1;
}

/* The metered deviation in thirds, or 0 when stock has no block. */
static int deviation(void)
{
    const int8_t *block = *(const int8_t *const *)(uintptr_t)DEVIATION_BASE;
    return block ? block[DEVIATION_OFFSET] : 0;
}

/* The value the record shows; for the empty scale, stock's position, or
 * past the wide scale the deviation, which must lie off the narrow scale
 * (the picture says so) or it is not used. */
static void value_of(const struct FM_StockDisplayXp5Item *record, struct FM_StockDisplayReplaced *item)
{
    int value;
    if (on(record->resource, CENTER, REACH)) {
        value = (int)(record->resource - CENTER);
    } else if (on(record->resource, WIDE_CENTER, WIDE_REACH)) {
        value = (int)(record->resource - WIDE_CENTER);
    } else {
        uint32_t position = ((position_fn)(uintptr_t)POSITION)();
        value = position <= 2u * (uint32_t)WIDE_REACH ? (int)position - WIDE_REACH : 0;
        if (value == 0)
            value = deviation();
        if (value >= -REACH && value <= REACH)
            return;
    }
    item->value = (int16_t)value;
    item->valued = 1;
}

void FM_StockDisplay_box(const struct FM_StockDisplayReplaced *item, int16_t left, int16_t top,
                         uint16_t width, uint16_t height, struct FM_StockDisplayColor color)
{
    const struct painting *painting = (const struct painting *)item;
    int right = left + width, bottom = top + height;
    if (left < 0)
        left = 0;
    if (top < 0)
        top = 0;
    if (right > item->width)
        right = item->width;
    if (bottom > item->height)
        bottom = item->height;
    if (left >= right || top >= bottom)
        return;
    struct FM_StockDisplayXp5Item record;
    FM_StockDisplayXp5_box(&record, (uint16_t)(painting->left + left), (uint16_t)(painting->top + top),
                           (uint16_t)(right - left), (uint16_t)(bottom - top),
                           (struct FM_StockDisplayXp5Color){100, color.blue, color.green, color.red});
    FM_StockDisplay_next(&record, painting->next);
}

/* The painting lives in this frame only while the painter runs. */
static void __attribute__((noinline)) paint(const struct FM_StockDisplayXp5Item *record,
                                            const struct FM_StockDisplayChain *next,
                                            FM_StockDisplayPainter painter, void *self)
{
    /* Stock draws at the sum of the two position pairs. */
    int left = record->x + record->left, top = record->y + record->top;
    if (left < 0 || top < 0) {
        FM_StockDisplay_next((void *)record, next);
        return;
    }
    struct painting painting = {
        .item = {
            .width = WIDTH,
            .height = HEIGHT,
            .reach = REACH,
        },
        .left = (int16_t)left,
        .top = (int16_t)top,
        .next = next,
    };
    value_of(record, &painting.item);
    painter(self, &painting.item);
}

void FM_StockDisplay_replace(void *packet, const struct FM_StockDisplayChain *next,
                             enum FM_StockDisplayPlace place, FM_StockDisplayPainter painter, void *self)
{
    if (place == FM_STOCK_DISPLAY_PLACE_EXPOSURE_NEEDLE && needle(packet))
        paint(packet, next, painter, self);
    else
        FM_StockDisplay_next(packet, next);
}
