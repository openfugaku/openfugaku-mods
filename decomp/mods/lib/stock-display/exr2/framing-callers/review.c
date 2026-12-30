/* The picture after a shot, drawn with what the JPEG leaves out covered. */
#include "fm_exr2_framing.h"
#include "fm_hook.h"
#include "api.h"

/* The 20x24 solid block the X70-family grid is drawn with. */
static const struct FM_Exr2FramingGrid grid = {0xff000000u, 0};

void FM_Exr2Framing_reviewCompact(short first, unsigned short second)
{
    FM_Exr2Framing_review(&grid, 0);
    update_descriptor_pair_01a49490(first, second);
}
FM_HOOK_CALL(ov48b_metadata_draw_variant3, update_descriptor_pair_01a49490, 1, FM_Exr2Framing_reviewCompact);

void FM_Exr2Framing_reviewWide(short first, unsigned short second)
{
    FM_Exr2Framing_review(&grid, 1);
    update_descriptor_pair_01a4a9d0(first, second);
}
FM_HOOK_CALL(ov48b_metadata_draw_variant4, update_descriptor_pair_01a4a9d0, 1, FM_Exr2Framing_reviewWide);
