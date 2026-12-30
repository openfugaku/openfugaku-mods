#include "fm_exr2_canvas.h"

int FM_Exr2Canvas_compose(const struct image_input *primary, struct image_input *adjusted,
                          struct current_resize_packet *packet)
{
    (void)primary;
    (void)adjusted;
    (void)packet;
    return 0;
}

void FM_Exr2Canvas_finish(void) {}
