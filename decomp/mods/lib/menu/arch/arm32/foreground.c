/* Foreground screens retire native outlines through stock's cache flush. */
#include "ui/render/command_views.h"

void x70_menu_foreground_clear_outlines(void)
{
    unsigned int bank,index;
    ov48b_command_cache_view.count=0;
    /* Banks 0/1 use display-controller rectangles, above the OSD bitmap.
     * Handles already collected outside the command list must retire too.
     * The old cache is kept so ov48b_flush_draw_cache sends their disables. */
    for(bank=0;bank<2;bank++)for(index=0;index<60;index++)
        ov48b_new_draw_cache.banks[bank][index].handle=0;
}
