/* A checked target map supplies screen IDs, resource ranges and source and
 * destination boxes. lib/menu owns the drawing entry and forwards unhandled
 * objects to this chain. Matching objects are copied only during the
 * synchronous stock draw; all artwork, palette, clipping and visibility
 * behavior remains stock. Other outputs and display modes do not match. */
#include "x70mod.h"
#include "../../../../include/fm_stock_display.h"
#include "../../../../include/fm_stock_display_corners.h"
#include "fm_stock_display_xpp_corners.h"
#include "corners.h"

#define UI_MODE_REC 3

extern volatile unsigned char ui_mode;
extern volatile unsigned char menu_open[];          /* stock: nonzero while a menu or the Q menu is up */

static FM_StockDisplayCornersWanted wanted_query;
/* Objects moved per row of the map, for checks. */
X70_SHARED unsigned int FM_StockDisplay_cornerMoves[CORNER_MOVES];

int __attribute__((noinline)) FM_StockDisplayXpp_cornersMoved(void)
{
    return ui_mode == UI_MODE_REC && !menu_open[0] && wanted_query && wanted_query();
}

static void __attribute__((noinline)) move_object(const unsigned char *original, const struct corner_move *move,
                                                  const struct FM_StockDisplayChain *next)
{
    short h[OBJECT_BYTES / 2] __attribute__((aligned(4)));
    const short *from = (const short *)original;
    int i, dx, dy;
    for (i = 0; i < OBJECT_BYTES / 2; ++i) h[i] = from[i];
    dx = move->to_x - move->x;
    dy = move->to_y - move->y;
    h[OBJECT_X / 2] = (short)(h[OBJECT_X / 2] + dx);
    h[OBJECT_Y / 2] = (short)(h[OBJECT_Y / 2] + dy);
    if (h[OBJECT_CLIP_W / 2]) {   /* a clipped object keeps its clip around it */
        h[OBJECT_CLIP_X / 2] = (short)(h[OBJECT_CLIP_X / 2] + dx);
        h[OBJECT_CLIP_Y / 2] = (short)(h[OBJECT_CLIP_Y / 2] + dy);
    }
    ++FM_StockDisplay_cornerMoves[move - corner_moves];
    FM_StockDisplay_next(h, next);
}

static void corner_object(void *data, const struct FM_StockDisplayChain *next)
{
    const struct corner_move *move = corner_match(FM_STOCK_DISPLAY_DRAWN_SCREEN, data);
    if (!move || !FM_StockDisplayXpp_cornersMoved()) {
        FM_StockDisplay_next(data, next);
        return;
    }
    move_object(data, move, next);
}
/* After the art and id rewriters (X70 orders: films 150/220, raw-view 160); see lib/stock-display. */
FM_STOCK_DISPLAY_FILTER(230, corner_object);

void FM_StockDisplay_cornersMove(FM_StockDisplayCornersWanted wanted) { wanted_query = wanted; }
