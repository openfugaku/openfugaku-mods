#ifndef FM_LV3D_PROFILE_H
#define FM_LV3D_PROFILE_H

#include <stdint.h>

#include "worker.h"

enum {
    FM_LV3D_INVALIDATE, FM_LV3D_READ_COPY, FM_LV3D_EDGE_CAPTURE,
    FM_LV3D_DELTA, FM_LV3D_SMOOTH, FM_LV3D_STORE, FM_LV3D_JOB,
    FM_LV3D_PHASES, FM_LV3D_HISTOGRAM_BUCKETS = 24,
};

struct FM_Lv3dStats {
    unsigned int last, min, max, count;
    uint64_t sum;
};

struct FM_Lv3dReject {
    unsigned int unit, address, capture, tick;
    unsigned char descriptor[sizeof(struct FM_XppLiveViewFrame)];
};

struct FM_Lv3dProfile {
    unsigned int pmcr, pmcntenset;
    int pmu_status; /* 0 unattempted, 1 enabled, negative error */
    unsigned int segment_min, segment_max, segments;
    struct FM_Lv3dStats phase[FM_LV3D_PHASES];
    unsigned int finished[FM_LV3D_HISTOGRAM_BUCKETS], abandoned[FM_LV3D_HISTOGRAM_BUCKETS];
    unsigned int rejected[FM_LV3D_REJECT_REASONS];
    struct FM_Lv3dReject first_rejected, latest_rejected;
};

extern struct FM_Lv3dProfile FM_Lv3dProfile;

#endif
