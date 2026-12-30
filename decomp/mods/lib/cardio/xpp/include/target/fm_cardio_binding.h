#ifndef FM_CARDIO_BINDING_H
#define FM_CARDIO_BINDING_H

/* The stubs of these bodies never return from a handle at or above it. */
#define FM_CARDIO_HANDLE_LIMIT 0x10000000u
/* Measured in the emulator, 2026-11-05: a mode-1 open creates every missing folder of its path. */
#define FM_CARDIO_OPEN_MAKES_FOLDERS 1
#define FM_CARDIO_CALLS_BACK_INSIDE 0
#define FM_CARDIO_CLOSES_LATE_READS 1
#if defined(XPP_CARDIO_READ_STREAM) && !defined(XPP_CARDIO_SESSIONS)
#define FM_CARDIO_SESSIONS_IN_JOB 1
#else
#define FM_CARDIO_SESSIONS_IN_JOB 0
#endif

/* The questions fm_cardio_plain.h explains; which body needs which care is its target header's
 * XPP_CARDIO_* switches. */
static inline int FM_CardioProvider_prepare(void) { return 0; }
/* Every closed storage is a new medium. */
static inline int FM_CardioProvider_inspects(const struct FM_CardioJob *job) { (void)job; return 0; }
static inline void FM_CardioProvider_watchFolder(struct FM_CardioFolder *folder) { (void)folder; }
/* Stock reports a write that the SD card refused. */
#define FM_CARDIO_HIDES_REFUSED_WRITES 0
static inline unsigned int FM_CardioProvider_refusedWrites(void) { return 0; }
#include "../../../include/fm_cardio_unheld.h"
void FM_CardioProvider_poll(void);
int FM_CardioProvider_watches(void);
int FM_CardioProvider_watch(int bank, int state, unsigned int now);
int FM_CardioProvider_mayFree(int bank);
int FM_CardioProvider_holdsTransfer(int bank);
int FM_CardioProvider_enter(void);
void FM_CardioProvider_leave(void);
static inline int FM_CardioProvider_blocked(void) { return 0; }
int FM_CardioProvider_admit(struct FM_CardioJob *job, int op, struct FM_CardioAdmission *);
int FM_CardioProvider_confirm(struct FM_CardioJob *job, int op, const struct FM_CardioAdmission *);
void FM_CardioProvider_began(int bank, struct FM_CardioJob *job, const struct FM_CardioAdmission *);
void FM_CardioProvider_returned(int bank, int claimed);
void FM_CardioProvider_released(int bank);
int FM_CardioProvider_parks(int bank, struct FM_CardioJob *job, int status);
void FM_CardioProvider_abandoning(int bank, struct FM_CardioJob *job);
int FM_CardioProvider_canceled(int bank);
int FM_CardioProvider_resume(struct FM_CardioJob *job, char *buffer, int length, int final);
int FM_CardioProvider_streamOpen(const struct FM_CardioJob *job);
int FM_CardioProvider_sessionRetained(const struct FM_CardioJob *job);
void FM_CardioProvider_batch(struct FM_CardioJob *job, int begins);
int FM_CardioProvider_driveReady(void);
int FM_CardioProvider_openedHandle(int bank, int handle);
int FM_CardioProvider_openRejected(int bank, struct FM_CardioJob *job, int status, int writing);
void FM_CardioProvider_recovered(int handle);
void FM_CardioProvider_lostHandle(int handle);
void FM_CardioProvider_checkOpen(int bank, int checked);
int FM_CardioProvider_bufferOk(const void *buffer, unsigned int bytes, int reading);
void FM_CardioProvider_syncBuffer(const void *buffer, int bytes);

#endif
