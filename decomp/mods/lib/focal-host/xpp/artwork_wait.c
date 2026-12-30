/* A page whose artwork waited for graphics memory lays out again once stock
 * gives some back. */
#include "../include/fm_focal_host.h"
#include "fm_event.h"
#include "xpp_gl.h"

static void graphics_available(void)
{
    if (xpp_gl_artwork_wait_record) FM_FocalHost_changed();
}
FM_ON(FM_XppGraphicsAvailable, graphics_available);
