#include <string.h>

#ifndef FM_SETUP_INTERNAL_H
#define FM_SETUP_INTERNAL_H

/* Inside lib/fujimod-setup: the jobs (boot/ and updates/) change the one
 * state through these, on the UI task. */

#include "fm_setup.h"

/* The state, for a job to change. */
/* Clear the release, notes and file lists a completed check filled. */
#define FM_SetupUpdates_clearRelease(state_) do { \
    memset(&(state_)->release, 0, sizeof((state_)->release)); \
    memset((state_)->notes, 0, sizeof((state_)->notes)); \
    (state_)->note_count = 0; \
    memset((state_)->files, 0, sizeof((state_)->files)); \
    (state_)->file_count = 0; \
} while (0)

struct FM_SetupState *FM_Setup__edit(void);
/* After a change: advance the revision, read the clock and emit
 * FM_SetupChanged. */
void FM_Setup__changed(void);
/* Copy `text` into `out`, cut to fit and terminated. */
void FM_Setup__copy_text(char *out, unsigned int capacity, const char *text);
/* Sets *error to the failed step, its code and the sentence that says what
 * went wrong; a nonzero code is appended as " Error N.". `subject`, when
 * given, replaces the first "%s" in `text` (a network's name). */
void FM_Setup__fail(struct FM_SetupError *error, enum FM_SetupFailure failure, int code,
                    const char *text, const char *subject);
/* backup/: starts a backup that runs `then` after its last write (see
 * FM_NandBackup_start) and calls `done` with its result on the UI task. */
int FM_Setup__start_backup(int (*then)(void), void (*done)(int result));
/* backup/: 1 while a backup started here runs. */
int FM_Setup__backing_up(void);
/* The setup's one writer of the internal flash at a time: a backup (with its
 * install) or a MANUAL. Claim answers 1 when the caller now owns it. */
int FM_Setup__claim(void);
void FM_Setup__unclaim(void);
/* boot/: FM_Setup_state() takes BOOT from its one published word. */
void FM_Setup__boot_sync(struct FM_SetupState *state) __attribute__((weak));
/* The clock fields (now, build_days, last_checked), from lib
 * fujimod-setup/updates when a build links it. */
void FM_Setup__refresh_clock(struct FM_SetupState *state) __attribute__((weak));

#endif
