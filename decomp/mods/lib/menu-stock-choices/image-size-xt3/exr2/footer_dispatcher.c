/* Stock's list footer where one routine both chooses and draws it (X70, X-E2S, X-E2, X-T10). IMAGE SIZE's
 * follows the chosen aspect ratio; stock draws every other setting's. IMAGE SIZE and the movie size draw one at
 * three overlay events, and the movie size at two more. Those footers fill the help bar, so other overlays (the
 * Fujimod build footer) keep clear of them. */
#include "x70mod.h"
#include "shape_aspect_ratio_stock_ids.generated.h"
#include "ui/menus/ui_drawing.h"
#include "x70_menu.h"
#include "pixel_footer.h"

enum { LABEL_ONE_FRAME = 0x32c, LABEL_FRAMES = 0x32d };

extern void overlay_draw_choice_resolution_footer(unsigned int event, int setting, unsigned int selection);

static void draw_choice_footer(unsigned int event, int setting, unsigned int selection)
{
    const int both = event == 1 || event == 0x82 || event == 0x87;
    const int movie_only = event == 0x1e || event == 0x90;

    if (setting == SHAPE_ASPECT_RATIO_NATIVE_PIXEL_SETTING && both) {
        FM_ImageSize_drawPixelFooter(selection, LABEL_ONE_FRAME, LABEL_FRAMES);
        return;
    }
    if (setting == SHAPE_ASPECT_RATIO_NATIVE_MOVIE_PIXEL_MODE_SETTING && (both || movie_only))
        x70_menu_footer_cover(0, 720);
    FM_STOCK(overlay_draw_choice_resolution_footer)(event, setting, selection);
}
FM_HOOK_ENTRY(overlay_draw_choice_resolution_footer, draw_choice_footer);
