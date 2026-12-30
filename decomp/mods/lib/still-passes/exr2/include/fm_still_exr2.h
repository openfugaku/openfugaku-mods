#ifndef FM_STILL_EXR2_H
#define FM_STILL_EXR2_H

#include "target/fm_still_link.h"
#include "target/fm_still_row_probe.h"
#include "../../include/fm_still_feature.h"
#include "fm_still_exr2_plane.h"
#include "fm_event.h"

/* The largest scratch a pass gets from spare memory when the effect arena refuses it (exr2/stock.c). */
#define FM_STILL_EXR2_SPARE_SCRATCH 24608u

/* The stock plane behind a shot, for code that still works on it. */
static inline const struct x70_still_plane *FM_StillExr2Plane(const FM_StillShot *shot)
{
    return shot->source;
}

/* How a pass was traversed: 0 shared with core 1, 1 CPU0 alone, 2 core 1
 * canceled, 3 not on core 1's path (or withheld); and the rows core 1 processed. */
struct x70_still_fused {
    unsigned int status;
    unsigned int core1_rows;
};
/* The pass at this order in the latest run, from its FM_StillRunFinished on:
 * true when it changed the picture. */
bool FM_StillExr2Traversal(uint32_t order, struct x70_still_fused *out);

/* A core-1 row job missed its deadline and may still write: CPU0 works alone. */
bool FM_StillExr2RowsBusy(void);

/* Asked as the color pass prepares, once the passes before it have: a film's
 * table that has the color look of this picture composed in it answers, and
 * the pass leaves the picture alone. */
struct FM_StillColorFoldedAsked { const FM_StillShot *shot; bool *folded; };
FM_EVENT(FM_StillColorFoldedAsked, FM_EVENT_TASK, "still pass preparation", 0, 0);

#if __SIZEOF_POINTER__ == 4
/* decomp/tools/mod_core1_code.py follows these records to every stage core 1
 * runs (feature -> pass -> stages -> run) in the linked image. */
_Static_assert(__builtin_offsetof(FM_StillLink, feature) == 0 &&
               __builtin_offsetof(FM_StillFeature, pass) == 0 &&
               __builtin_offsetof(FM_StillPass, stages) == 20 &&
               __builtin_offsetof(FM_StillPass, stage_count) == 24 &&
               sizeof(FM_StillStage) == 20 && __builtin_offsetof(FM_StillStage, kind) == 0 &&
               __builtin_offsetof(FM_StillStage, margin) == 4 && __builtin_offsetof(FM_StillStage, run) == 12 &&
               FM_STILL_ORDERED == 2 && FM_STILL_SEQUENTIAL == 3, "decomp/tools/mod_core1_code.py, STAGE_* layout");
#endif

#endif
