/* The three items of the standard LCD shooting display; on the X70 1.10:
 *
 *   battery              bottom row (609,444) -> top-right corner (685,18)
 *   film icon            top left (32,7)      -> bottom-right corner (682,433)
 *   digital focal length top left (70,7)      -> above the film icon (682,395)
 *
 * A body's stock places are in <target/fm_stock_display_corner_places.h>, and
 * packets are read through its canvas packet layout
 * (fm_stock_display_packet.h).
 *
 * The move is a filter, so every item keeps its stock artwork, palette,
 * blinking and visibility rules (DISP. CUSTOM SETTING, movie, AUTO): only the
 * packet position changes, and only for a packet that stock (or lib/films)
 * placed at its exact stock position. Layouts that place these items
 * elsewhere (the INFO display, HDMI output) do not match and stay stock. The
 * film icon is lib/films' indicator packet, whatever artwork the chosen FILM
 * ICONS pack gives it; this filter runs after it (order 230 > 150).
 *
 * Free space, measured in every DISP/BACK state (hud-layout's
 * walkthroughs/layout.py): the right column of stock status icons (white
 * balance, film, DR, ...) occupies x 682-718 from y 132 down to at most y 348,
 * the touch-screen mode button x 671-721, y 60-170, the histogram x 520-639,
 * y 340-389 and the bottom plate ends at x 640, so the column x 682-718 below
 * y 350 and the corner above the touch button are free in every state. */
#include "api.h"
#include "x70mod.h"
#include "fm_camera_state.h"
#include "x70_menu.h"
#include "../../../../include/fm_stock_display.h"
#include "../../../../include/fm_stock_display_corners.h"
#include "../../../../include/fm_stock_display_packet.h"
#include "corners.h"

/* The body's stock canvas packet, as words; the filter reads the type, id,
 * style, position and size and rewrites only the position. */
struct corner_packet { unsigned int word[FM_STOCK_DISPLAY_PACKET_BYTES / 4]; };
typedef char corner_packet_size[FM_STOCK_DISPLAY_PACKET_BYTES % 4 == 0 ? 1 : -1];
#define PACKET_WORD(packet, field) ((packet)->word[FM_STOCK_DISPLAY_PACKET_##field / 4])

static FM_StockDisplayCornersWanted wanted_query;
/* Packets moved per item, for walkthrough diagnostics (no draw cost). */
X70_SHARED unsigned int FM_StockDisplay_cornerMoves[CORNER_ITEMS];

/* Stock's display being drawn, in pixels: 720 for the LCD, 1024 for a viewfinder. */
int ov48b_display_width(void);

/* The packet copy lives in this helper's frame only while a moved item
 * draws: every packet that passes unchanged tail-calls the chain with no
 * frame of ours left on UILIB's stack (lib/stock-display README). */
static void __attribute__((noinline)) move(const struct corner_packet *original, int item,
                                           const struct FM_StockDisplayChain *next)
{
    struct corner_packet packet = *original;
    PACKET_WORD(&packet, POSITION) = (unsigned short)corners[item].x | (unsigned int)corners[item].y << 16;
    ++FM_StockDisplay_cornerMoves[item];
    FM_StockDisplay_next(&packet, next);
}

/* Stock's shooting display on the LCD, with no menu up. lib/films places its
 * icon at the same coordinates in the viewfinder's 640-wide layout. The
 * X100T's viewfinder is 1024 wide too, electronic or optical. */
static int __attribute__((noinline)) moves(void)
{
    const FM_CameraStateSample sample = FM_CameraState_sample(FM_CAMERA_STATE_MODE);
    return (sample.valid & FM_CAMERA_STATE_MODE) && sample.values.mode == FM_CAMERA_STATE_REC &&
           !x70_menu_cursor_active() && ov48b_display_width() == LCD_WIDTH &&
           wanted_query && wanted_query();
}

/* The item a packet is, or -1: no text (typed packets), sprites in style 5 only. */
static int packet_item(const struct corner_packet *packet)
{
    const unsigned int position = PACKET_WORD(packet, POSITION), size = PACKET_WORD(packet, SIZE);
    if ((FM_STOCK_DISPLAY_PACKET_TYPE_WORD && (unsigned short)packet->word[0]) || PACKET_WORD(packet, STYLE) != 5)
        return -1;
    return corner_item(PACKET_WORD(packet, ID), (short)position, (short)(position >> 16),
                       (unsigned short)size, size >> 16);
}

static void corner_filter(void *data, const struct FM_StockDisplayChain *next)
{
    const int item = packet_item(data);
    if (item < 0 || !moves()) {
        FM_StockDisplay_next(data, next);
        return;
    }
    move(data, item, next);
}
FM_STOCK_DISPLAY_FILTER(230, corner_filter);

void FM_StockDisplay_cornersMove(FM_StockDisplayCornersWanted wanted) { wanted_query = wanted; }
