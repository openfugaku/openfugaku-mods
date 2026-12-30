#ifndef FM_STOCK_DISPLAY_H
#define FM_STOCK_DISPLAY_H

#include <stdint.h>

/* Stock's shooting display as the items it draws, one packet each. */
struct FM_StockDisplayChain;
typedef void (*FM_StockDisplayFilter)(void *packet, const struct FM_StockDisplayChain *next);

/* Continue synchronously with the continuation the chain passed in; packet
 * may live on the caller's stack. Each invocation has its own cursor,
 * including nested draws. The chain itself uses no stack: keep a filter's
 * pass-through path free of packet copies (copy in a noinline helper), since
 * its frame stays live under the whole draw. */
void FM_StockDisplay_next(void *packet, const struct FM_StockDisplayChain *next);
void FM_StockDisplay_draw(void *packet);

/* A collecting run (compiled for every body): the packet passes every
 * filter as in a stock draw, but whatever reaches the end of the chain goes
 * to sink(self, packet) instead of the stock draw. One task collects at a
 * time; stock's own draws run beside it unchanged. Returns 0 when the body
 * links more filters than a collecting run holds. */
typedef void (*FM_StockDisplaySink)(void *self, const void *packet);
int FM_StockDisplay_collect(void *packet, FM_StockDisplaySink sink, void *self);
/* In a filter: whether its continuation belongs to a collecting run. A
 * filter with effects beyond its packet (holding stock's display back,
 * counting stock's draws) keeps them to stock's own draws. */
int FM_StockDisplay_collecting(const struct FM_StockDisplayChain *next);

/* Three-digit order below 999, ascending, then name; 999 is the stock draw.
 * Forward unowned packets unchanged. */
#if defined(__APPLE__)
/* Host checks link Mach-O, which spells a section segment,section; they call
 * filters directly, so the table's order does not apply there. */
#define FM_STOCK_DISPLAY_FILTER(order, name) \
    static const FM_StockDisplayFilter fm_stock_display_filter_##name \
    __attribute__((used, section("__DATA,__fm_sd_filters"), aligned(4))) = name
#else
#define FM_STOCK_DISPLAY_FILTER(order, name) \
    static const FM_StockDisplayFilter fm_stock_display_filter_##name \
    __attribute__((used, section(".x70mod.stock_display_filters." #order "." #name), aligned(4))) = name
#endif

/* A stock item's place, where stock draws nothing in the current state. */
enum FM_StockDisplayPlace {
    /* The DRIVE icon stock shows in its BKT modes, in REC live view. */
    FM_STOCK_DISPLAY_PLACE_DRIVE = 1,
    /* The exposure needle of the viewfinder's Classic Display. Its value is
     * the exposure indication in thirds of a stop, positive for brighter. */
    FM_STOCK_DISPLAY_PLACE_EXPOSURE_NEEDLE = 2,
};

/* The artwork resource to draw at the place, or 0 for nothing. Asked only
 * when stock draws the display around that place. */
typedef uint32_t (*FM_StockDisplayArtwork)(void *self);

/* Forward packet, then draw artwork at place when packet anchors it. */
void FM_StockDisplay_add(void *packet, const struct FM_StockDisplayChain *next,
                         enum FM_StockDisplayPlace place, FM_StockDisplayArtwork artwork, void *self);

/* Add an item at a stock item's place: a filter at order that draws
 * artwork(self) there. */
#define FM_STOCK_DISPLAY_ADD(order, name, place, artwork, self) \
    static void name(void *packet, const struct FM_StockDisplayChain *next) \
    { \
        FM_StockDisplay_add(packet, next, place, artwork, self); \
    } \
    FM_STOCK_DISPLAY_FILTER(order, name)

/* A stock item that shows a value, as its painter sees it: the item's box in
 * the logical units of the display stock is drawing, the value in the
 * place's unit, and the reach of stock's scale each side of 0. A value off
 * that scale is handed over as it is, beyond reach (stock shows those with
 * other pictures, which are replaced too). valued is 0 only when stock shows
 * the item off its scale and the value could not be read: value is then 0
 * and the painter shows no value. */
struct FM_StockDisplayReplaced {
    uint16_t width, height;
    int16_t value;
    int16_t reach;
    uint8_t valued;
};

/* Draws what takes a stock item's place, with FM_StockDisplay_box. Runs on
 * stock's display task inside the stock draw: no state kept, a small frame. */
typedef void (*FM_StockDisplayPainter)(void *self, const struct FM_StockDisplayReplaced *item);

struct FM_StockDisplayColor {
    uint8_t red, green, blue;
};

/* One opaque box of color inside the replaced item's box, clipped to it; left
 * and top count from that box's corner. Only for the item a painter was
 * handed, while that painter runs. */
void FM_StockDisplay_box(const struct FM_StockDisplayReplaced *item, int16_t left, int16_t top,
                         uint16_t width, uint16_t height, struct FM_StockDisplayColor color);

/* When packet is the stock item at place, in any of the pictures stock
 * shows it with, on its scale or off it, run painter(self) instead of drawing
 * it; forward every other packet unchanged. */
void FM_StockDisplay_replace(void *packet, const struct FM_StockDisplayChain *next,
                             enum FM_StockDisplayPlace place, FM_StockDisplayPainter painter, void *self);

/* Replace a stock item with a painter's boxes: a filter at order. */
#define FM_STOCK_DISPLAY_REPLACE(order, name, place, painter, self) \
    static void name(void *packet, const struct FM_StockDisplayChain *next) \
    { \
        FM_StockDisplay_replace(packet, next, place, painter, self); \
    } \
    FM_STOCK_DISPLAY_FILTER(order, name)

#endif
