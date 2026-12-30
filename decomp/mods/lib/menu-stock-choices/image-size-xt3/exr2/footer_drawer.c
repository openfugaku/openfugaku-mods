/* Stock's list footer where the IMAGE SIZE part is a routine of its own: on the X100T the
 * dispatcher (0x019e794c) handles the other settings and calls this one for PIXEL alone. */
#include "x70mod.h"
#include "pixel_footer.h"

void overlay_draw_choice_resolution_pixel_footer(unsigned int selection)
{
    FM_ImageSize_drawPixelFooter(selection, 0x2e9, 0x2ea);
}
FM_OVERRIDE(overlay_draw_choice_resolution_pixel_footer);
