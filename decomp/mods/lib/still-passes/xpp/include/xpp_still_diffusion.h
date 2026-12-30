#ifndef XPP_STILL_DIFFUSION_H
#define XPP_STILL_DIFFUSION_H

#include "target/fm_still_link.h"
#include "../../include/fm_still_diffusion.h"
#include "x70_mist.h"

/* The tables for a look and the workspace beside them, held until unpinned,
 * or NULL when they are not ready. */
struct x70_mist_tables *FM_XppDiffusionPin(const FM_StillDiffusionLook *, const struct x70_mist_workspace **);
void FM_XppDiffusionUnpin(void);
/* The most cell columns the accumulators hold. */
unsigned int FM_XppDiffusionColumns(void);

/* A grade with a row in lib/mist's style table. OFF has none. */
static inline bool FM_XppDiffusionOn(const FM_StillDiffusionLook *look)
{
    return look->grade != X70_MIST_OFF && (unsigned int)look->grade < X70_MIST_GRADES &&
           (unsigned int)look->type < X70_MIST_TYPES;
}

#endif
