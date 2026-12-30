#include "../../../include/fm_stock_display.h"
#include "ui/render/ui_presets.h"

/* FM_STOCK_DISPLAY_PLACE_DRIVE, X-E2S 1.11 LCD: stock's BKT DRIVE icon covers
 * (4,283)-(34,306), drawn after the REC photometry icon at (139,455), or
 * (118,439) in the other layout. 45x40 menu artwork in this box covers the same.
 * The photometry icon is one of eight resources: stock's sprite tables place
 * 0xff00004f, 0xff000050, 0xff000051..53 and 0xff0000e1..e3 at both positions,
 * and the X-E2S camera drew 0xff0000e1 with the focus switch on S. */
static const uint32_t drive_anchor_ids[] = {
    0xff00004fu, 0xff000050u, 0xff000051u, 0xff000052u, 0xff000053u, 0xff0000e1u, 0xff0000e2u, 0xff0000e3u,
};
#define DRIVE_X 4
#define DRIVE_Y 276
#define DRIVE_WIDTH 31
#define DRIVE_HEIGHT 32

static int anchor_id(uint32_t id)
{
    unsigned int i;
    for (i = 0; i < sizeof drive_anchor_ids / sizeof drive_anchor_ids[0]; ++i)
        if (drive_anchor_ids[i] == id) return 1;
    return 0;
}

static int anchors(const struct overlay_canvas_packet *packet, enum FM_StockDisplayPlace place)
{
    return place == FM_STOCK_DISPLAY_PLACE_DRIVE && !packet->type && anchor_id(packet->id) &&
           ((packet->x == 139 && packet->y == 455) || (packet->x == 118 && packet->y == 439));
}

/* The copy lives in this frame only while the item draws. */
static void __attribute__((noinline)) draw(const struct overlay_canvas_packet *anchor, uint32_t resource,
                                           const struct FM_StockDisplayChain *next)
{
    struct overlay_canvas_packet packet = *anchor;
    packet.id = resource;
    packet.style = 5;
    packet.x = DRIVE_X;
    packet.y = DRIVE_Y;
    packet.width = DRIVE_WIDTH;
    packet.height = DRIVE_HEIGHT;
    packet.horizontal_alignment = packet.vertical_alignment = 0;
    FM_StockDisplay_next(&packet, next);
}

void FM_StockDisplay_add(void *packet, const struct FM_StockDisplayChain *next,
                         enum FM_StockDisplayPlace place, FM_StockDisplayArtwork artwork, void *self)
{
    uint32_t resource;
    FM_StockDisplay_next(packet, next);
    if (anchors(packet, place) && (resource = artwork(self)))
        draw(packet, resource, next);
}
