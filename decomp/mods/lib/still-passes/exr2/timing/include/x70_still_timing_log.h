#ifndef X70_STILL_TIMING_LOG_H
#define X70_STILL_TIMING_LOG_H
/* lib/still-passes/exr2/timing: one line per shot in FUJIMOD/TIMING.TXT (README.md).
 *
 * A run is queued when it finishes, before stock begins the encode; the SD
 * card write happens later from a timer, once the shot's JPEG is saved. */

/* Diagnostics, for tests: lines queued, written, dropped (queue full or three
 * failed writes), failed card jobs and the last failure's status. */
struct x70_still_timing_log {
    unsigned int shots, written, dropped, failures;
    int last_error;
    unsigned int file_bytes;            /* TIMING.TXT's size after the last write */
};
extern struct x70_still_timing_log x70_still_timing_log;
#endif
