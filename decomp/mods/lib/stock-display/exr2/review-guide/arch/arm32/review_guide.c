/* The MULTIPLE EXPOSURE review page's guide, X-E2S 1.11. Stock draws it as
 * plates, then key labels (NEXT above RETRY on the left, EXIT on the right),
 * then key icons (multiple-exposure-control/NOTES.md). */
#include "x70mod.h"
#include "ui/render/ui_presets.h"
#include "ui/render/ov48b_state.h"
#include "../../../../include/fm_stock_display.h"
#include "../../../../include/fm_stock_display_guide.h"

#define GUIDE_NEXT 0xbfau           /* X_REC_MD_MLTI_EXPO_NEXT, beside the MENU/OK key */
#define GUIDE_OK_KEY 0xff00003au    /* the MENU/OK key icon, the guide's last item */
#define GUIDE_PLATE 0xff000000u
#define GUIDE_TEXT_STYLE 7
#define GUIDE_ICON_STYLE 5
#define GUIDE_PLATE_WIDTH 238
#define GUIDE_PLATE_HEIGHT 30
#define GUIDE_ROW 32                /* NEXT's row is one row above RETRY and EXIT */
#define GUIDE_TEXT_INSET 30         /* EXIT's label x past its plate's left edge, past the key icon */

static FM_StockDisplayGuideDraw cell_draw;

/* The guide as stock last drew it: four plates (NEXT above RETRY on the
 * left, EXIT on the right and one below the screen) and NEXT's label,
 * kept whole for the cell's. */
#define GUIDE_PLATES 4
static struct { short x, y; } plates[GUIDE_PLATES];
static unsigned int plate_count;
static struct overlay_canvas_packet label;

static int plate_at(int x, int y)
{
    unsigned int i;
    for (i = 0; i < GUIDE_PLATES; ++i)
        if (plates[i].x == x && plates[i].y == y) return 1;
    return 0;
}

/* EXIT's plate: in the row below NEXT, right of NEXT's column. */
static int exit_column(void)
{
    unsigned int i;
    for (i = 0; i < GUIDE_PLATES; ++i)
        if (plates[i].y == label.y + GUIDE_ROW && plates[i].x > label.x + GUIDE_PLATE_WIDTH / 2)
            return plates[i].x;
    return -1;
}

/* A mod text id has no catalog font, so stock's own label lends its font and
 * fit. A plate drawn here does not show (NOTES.md). */
void FM_StockDisplay_guideLabel(const struct FM_StockDisplayGuideCell *cell)
{
    struct overlay_canvas_packet packet = label;
    unsigned char flags = ov48b_palette.flags;
    packet.x = (short)(cell->column + GUIDE_TEXT_INSET);
    ov48b_palette.flags = flags | 0x40;
    FM_StockDisplay_next(&packet, cell->next);
    ov48b_palette.flags = flags;
}

/* After the guide's last item: stock matches the objects it reuses from
 * pass to pass in drawing order, so an item drawn among its own moves the
 * stock items after it. */
static void __attribute__((noinline)) draw_cell(int column, const struct FM_StockDisplayChain *next)
{
    const struct FM_StockDisplayGuideCell cell = {GUIDE_NEXT, column, next};
    cell_draw(&cell);
}

static void __attribute__((noinline)) keep(const struct overlay_canvas_packet *packet)
{
    if (packet->id == GUIDE_NEXT) {
        label = *packet;
        return;
    }
    plates[plate_count % GUIDE_PLATES].x = packet->x;
    plates[plate_count % GUIDE_PLATES].y = packet->y;
    ++plate_count;
}

/* Only while the cell above EXIT is empty. */
static void guide_packet(void *data, const struct FM_StockDisplayChain *next)
{
    const struct overlay_canvas_packet *packet = data;
    int column;
    FM_StockDisplay_next(data, next);
    if (packet->type) return;
    if ((packet->id == GUIDE_PLATE && packet->style == GUIDE_ICON_STYLE &&
         packet->width == GUIDE_PLATE_WIDTH && packet->height == GUIDE_PLATE_HEIGHT) ||
        (packet->id == GUIDE_NEXT && packet->style == GUIDE_TEXT_STYLE))
        keep(packet);
    else if (packet->id == GUIDE_OK_KEY && packet->style == GUIDE_ICON_STYLE && packet->y == label.y &&
             (column = exit_column()) >= 0 && !plate_at(column, label.y) && cell_draw)
        draw_cell(column, next);
}
FM_STOCK_DISPLAY_FILTER(300, guide_packet);

void FM_StockDisplay_reviewGuide(FM_StockDisplayGuideDraw draw) { cell_draw = draw; }
