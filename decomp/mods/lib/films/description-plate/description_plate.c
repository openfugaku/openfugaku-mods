#include "api.h"
#include "x70mod.h"

static void film_description_background(void *packet)
{
    unsigned int resource=apply_menu_action_seven();
    if (resource && ov48b_resource_variants(resource)>0) overlay_draw_canvas_packet(packet);
}
/* The film-style Fn scene queues its description plate independently of
 * the text packet. Do not draw that plate for a description-free choice. */
FM_HOOK_CALL(ov48_draw_status_panel_01b04024, overlay_draw_canvas_packet, 10,
              film_description_background);
