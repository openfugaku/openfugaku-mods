/* X-Processor 5: the recorder publishes the focal length of the lens's current
 * zoom row beside the exposure values, and writes it again when the lens
 * reports another row. */
#include "api.h"
#include "../include/fm_lens_optics.h"

uint32_t FM_Lens_focalLength(void)
{
    return rec_published_focal_length_x100;
}
