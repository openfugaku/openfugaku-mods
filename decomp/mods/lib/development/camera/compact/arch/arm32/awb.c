#include "fm_hook.h"
#include "fm_awb_blend.h"
#include <target/fm_awb_calibration.h>

int FM_Development_prepare(unsigned int *args)
{
    const unsigned char *source = (const unsigned char *)args[0];
    FM_Development_latch((const void *)args[1], args[2], source[9]);
    return 0;
}
FM_HOOK_ENTRY_ARGS(awb_prepare_request, FM_Development_prepare);

int FM_Development_select(unsigned int *args)
{
    const unsigned char *request = (const unsigned char *)args[0];
    unsigned int flash = request[6];
    if (request[0] == 0x1c || flash == 1 ||
        (flash >= 2 && flash <= 4 && request[7] != 3))
        return 0;
    return FM_Development_blend(request, request[0x26], (const unsigned char **)args[1],
                                (unsigned short *)args[2], FM_Development_nodes);
}
FM_HOOK_ENTRY_ARGS(awb_select_blend_curve, FM_Development_select);
