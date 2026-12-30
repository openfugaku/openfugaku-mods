#ifndef FM_JPEG_SCALE_H
#define FM_JPEG_SCALE_H

#include "fm_event.h"

struct metadata_request;

/* EXR II: stock proposes a quality scale for the next attempt of an encode,
 * and its tables are about to be uploaded. A handler may change *scale, and
 * keeps the request's own history true to it. */
struct FM_JpegScaleProposed {
    struct metadata_request *request;
    int *scale;
};
FM_EVENT(FM_JpegScaleProposed, FM_EVENT_TASK, "still encoding", 0, 0);

#endif
