#ifndef FM_LV3D_WORKER_H
#define FM_LV3D_WORKER_H

enum {
    FM_LV3D_WIDTH = 720,
    FM_LV3D_ROWS = 480,
    FM_LV3D_ROW_WORDS = FM_LV3D_WIDTH / 2,
    FM_LV3D_EVF_WIDTH = 1024,
    FM_LV3D_EVF_ROWS = 682,
    FM_LV3D_SEGMENT_ROWS = 40,
    /* EVF planes leased outside the graphics pool (target symbol
     * xpp_lv3d_evf_external_planes), taken as the first extra planes. */
    FM_LV3D_EXTERNAL_PLANES = 2,
};
enum { BAND_READ, BAND_TRANSFORM, BAND_STORE, BAND_PHASES };

#include "xpp_live_view_handoff.h"

enum { DONE, SOURCE_CHANGED, DEADLINE_MISSED, REVISION_CHANGED, LEASE_LOST, LATE_REASONS };

struct FM_Lv3dTiming {
    unsigned int last, min, max;
};
extern struct FM_Lv3dTiming FM_Lv3dBandTicks[BAND_PHASES];
extern unsigned int FM_Lv3dTaskRuns;
extern unsigned int FM_Lv3dSource;
extern unsigned int *FM_Lv3dOutput;

/* The stream's gate around each band store (stream.c). Begin returns 0 when
 * the output plane must not be written any more; otherwise the worker stores
 * one band and calls end. */
int FM_Lv3dStoreBegin(void);
void FM_Lv3dStoreEnd(void);

/* Read only by the worker task after FULL starts. The stream retains
 * ownership of the status checks, plane lease and pinned nodes. */
extern unsigned int (*const FM_Lv3dRenderJob)(unsigned int revision, unsigned int gray, int evf,
    const unsigned int *(*pin)(unsigned int), void (*unpin)(void),
    unsigned int (*source_status)(void), unsigned int (*job_status)(unsigned int));

enum {
    FM_LV3D_REJECT_UNIT, FM_LV3D_REJECT_RANGE, FM_LV3D_REJECT_ALIGNMENT,
    FM_LV3D_REJECT_DESCRIPTOR, FM_LV3D_REJECT_REASONS,
};
extern void (*const FM_Lv3dRecordReject)(unsigned int reason, unsigned int unit,
    unsigned int stock_address, const struct FM_XppLiveViewFrame *desc);

#endif
