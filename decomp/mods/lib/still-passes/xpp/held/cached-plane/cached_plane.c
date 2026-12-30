/* X-T4: playback has the image memory uncached, and a pass takes about 20 times as long there. The memory's provider knows when
 * that is so and what may be mapped; it does nothing for a photo that has just been taken. */
#include "../../include/fm_still_queries.h"
#include "fm_memory_picture.h"

static void opening(const struct FM_XppStillPlaneOpening *plane)
{
    FM_MemoryPicture_open(plane->pixels, plane->bytes);
}
static void closed(void)
{
    FM_MemoryPicture_close();
}
FM_ON(FM_XppStillPlaneOpening, opening);
FM_ON(FM_XppStillPlaneClosed, closed);
