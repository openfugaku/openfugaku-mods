#ifndef FOCALIZED_STOCK_ARTWORK_PAINTS_X70_110_H
#define FOCALIZED_STOCK_ARTWORK_PAINTS_X70_110_H

#include "x70_vectors.h"

/* Every stock vector Focalized UI draws is a GVFF template; the place that
 * draws it supplies the three paint colors. These are the stock palette
 * entries resolved in the artwork catalog
 * (fujimod/catalog/firmware/x70/1.10/stock-artwork-colors.generated.json,
 * palette) and in the stock drawing functions named at each place. */
enum Focalized_StockPlace {
    FOCALIZED_STOCK_PLACE_NONE,
    /* A menu row's or picker strip's ink: palette 7 (255 white), with the
     * plate and exported red outline transparent. */
    FOCALIZED_STOCK_PLACE_MENU,
    /* A held or unavailable value's indicator: palette 8 (255, 255, 0)
     * primary and a transparent secondary (selection_captions.c
     * overlay_select_primary_palette_color(8)). */
    FOCALIZED_STOCK_PLACE_INDICATOR,
    /* A shooting-display status icon in the standard view: white ink, a
     * black outline at 80%, and a transparent plate (catalog places
     * digital_teleconverter and wide_conversion_lens, mode "standard"). */
    FOCALIZED_STOCK_PLACE_STATUS,
    /* The same icon in INFO: 100 gray ink, transparent plate and outline
     * (catalog mode "INFO"). */
    FOCALIZED_STOCK_PLACE_STATUS_INFO,
};

static inline const struct x70_vector_paints *Focalized_stockPlacePaints(
    enum Focalized_StockPlace place)
{
    static const struct x70_vector_paints menu = {
        .black = {255, 255, 255, 255},
        .white = {0, 0, 0, 0},
        .red = {0, 0, 0, 0},
    };
    static const struct x70_vector_paints indicator = {
        .black = {255, 255, 0, 255},
        .white = {255, 255, 0, 0},
        .red = {255, 255, 0, 0},
    };
    static const struct x70_vector_paints status = {
        .black = {255, 255, 255, 255},
        .white = {0, 0, 0, 0},
        .red = {0, 0, 0, 204},
    };
    static const struct x70_vector_paints status_info = {
        .black = {100, 100, 100, 255},
        .white = {100, 100, 100, 0},
        .red = {100, 100, 100, 0},
    };
    switch (place) {
    case FOCALIZED_STOCK_PLACE_MENU: return &menu;
    case FOCALIZED_STOCK_PLACE_INDICATOR: return &indicator;
    case FOCALIZED_STOCK_PLACE_STATUS: return &status;
    case FOCALIZED_STOCK_PLACE_STATUS_INFO: return &status_info;
    default: return 0;
    }
}

/* The stock artwork ID's place. The status icons are the catalog's records
 * (0xff00001f..0xff000022 and the wide conversion lens, 0xff0000e7); the
 * palette-8 group is the stock resources whose drawing code names their
 * palette above. Every other stock vector is menu or picker artwork. */
static inline enum Focalized_StockPlace Focalized_stockPlace(unsigned int artwork_id)
{
    if (artwork_id >= 0xff00001fu && artwork_id <= 0xff000022u) return FOCALIZED_STOCK_PLACE_STATUS;
    if (artwork_id == 0xff0000e7u) return FOCALIZED_STOCK_PLACE_STATUS;
    if (artwork_id == 0xff000420u || artwork_id == 0xff0005dbu ||
        artwork_id == 0xff00046cu || artwork_id == 0xff000566u) return FOCALIZED_STOCK_PLACE_INDICATOR;
    return artwork_id >> 24 == 0xffu ? FOCALIZED_STOCK_PLACE_MENU : FOCALIZED_STOCK_PLACE_NONE;
}

static inline int Focalized_stockIndicator(unsigned int artwork_id)
{
    return Focalized_stockPlace(artwork_id) == FOCALIZED_STOCK_PLACE_INDICATOR;
}

/* Register a place's colors and return the atlas key's paint set. */
static inline unsigned int Focalized_stockPlacePaintSet(enum Focalized_StockPlace place)
{
    int set = x70_vectors_paint_set(Focalized_stockPlacePaints(place));
    return set > 0 ? (unsigned int)set : 0;
}

#endif
