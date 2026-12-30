/* What only the X-Processor Pro and 4 part offers beside fm_cardio.h. */
#ifndef FM_CARDIO_XPP_H
#define FM_CARDIO_XPP_H

#include "../../include/fm_cardio.h"
#include "../../include/fm_cardio_shot.h"

/* Set, no job starts any more; one already running ends as usual. */
extern volatile int FM_cardioHalted;

#ifdef XPP_CARDIO_ASYNC_OPEN
/* Stock's open without its wait. It never blocks the caller; the handle comes only from the callback,
 * on the media task, or in this call on an early error. A mod that opens a file itself uses this and
 * never the stock stub. */
int FM_CardioXpp_open(void (*callback)(int status, int handle), const char *path, int mode);
#endif

/* Diagnostics. A snapshot can span a native request; compare deltas over a completed operation. */
struct FM_CardioStats {
    unsigned int opens, reads, writes, seeks, closes;
    unsigned int read_bytes, written_bytes, session_resumes, checkpoints;
    unsigned int queue_wait_ms_max, request_ms_max, issue_ms_max;
};
void FM_CardioXpp_getStats(struct FM_CardioStats *out);

#endif
