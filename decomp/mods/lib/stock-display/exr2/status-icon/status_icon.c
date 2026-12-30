#include "api.h"
#include "x70mod.h"
#include "x70_bitmaps.h"
#include "fm_camera_state.h"
#include "ui/core/ui_core_frame_state.h"
#include "ui/render/ui_presets.h"
#include "../../include/fm_stock_display.h"
#include "../../include/fm_stock_display_status.h"

/* Set on the UI task, read on stock's display task. */
X70_SHARED static volatile uint32_t icon;

void FM_StockDisplay_setStatusIcon(uint32_t resource) { icon = resource; }

/* The icon's packet lives in this helper's frame only while it draws, not
 * under the anchor's own draw or any other packet's (UILIB stack). */
static void __attribute__((noinline)) draw_icon(const struct overlay_canvas_packet *anchor, uint32_t resource,
                                                const struct FM_StockDisplayChain *next)
{
    struct overlay_canvas_packet packet = *anchor;
    packet.id = resource;
    packet.x = 52;
    packet.y = 432;
    packet.width = 36;
    packet.height = 36;
    packet.scale_x = packet.scale_y = 100;
    packet.horizontal_alignment = packet.vertical_alignment = 0;
    FM_StockDisplay_next(&packet, next);
}

static void status_icon(void *source, const struct FM_StockDisplayChain *next)
{
    const struct overlay_canvas_packet *packet = source;
    uint32_t resource = icon;
    unsigned int image = packet->id;
    /* The native status and INFO photometry anchors retain stock OSD gates.
     * Their REC pass supplies the theme and clipping. Playback never adds it.
     * The status photometry icon is one of 04f, 050, 051..053 and 0e1..0e3
     * (stock's sprite tables; the X-E2S drew 0e1 with the focus switch on S). */
    int anchor = (image >= X70_STOCK_BITMAP(0x4f) && image <= X70_STOCK_BITMAP(0x53)) ||
                 (image >= X70_STOCK_BITMAP(0xe1) && image <= X70_STOCK_BITMAP(0xe3)) ||
                 (image >= X70_STOCK_BITMAP(0x1ec) && image <= X70_STOCK_BITMAP(0x1ee));
    int draw = anchor && resource &&
        FM_CameraState_mode() == FM_CAMERA_STATE_REC &&
        !*(const volatile int *)&menu_cursor.active_1368;
    FM_StockDisplay_next(source, next);
    if (draw) draw_icon(packet, resource, next);
}
FM_STOCK_DISPLAY_FILTER(160, status_icon);
