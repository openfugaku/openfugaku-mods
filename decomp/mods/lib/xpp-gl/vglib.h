#ifndef FM_XPP_VGLIB_H
#define FM_XPP_VGLIB_H

/* The renderer installs one coalesced job on stock VGLIB. Returning nonzero
 * keeps it armed until a native request has run. No EGL lock is held. */
typedef int FM_XppVglibJob(void);
int FM_XppVglib_post(FM_XppVglibJob *job);
/* UI task: a stock scene request completed without reaching VGLIB (a page
 * covering stock skipped it). It counts as the native request a busy job
 * waits for, so the job retries once. */
void FM_XppVglib_stockPassed(void);

#endif
