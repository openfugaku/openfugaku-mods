#include "screen_stock.h"
#include "x70mod.h"
#include "plane.h"

static int install(int index, const void *size, void *rows, uint16_t *lengths, int zero, int present)
{
    FM_Screen_overlayPlane(size, rows, lengths);
    return osd_install_plane(index, size, rows, lengths, zero, present);
}
FM_HOOK_CALL(osd_convert_install, osd_install_plane, 1, install);
