#ifndef FM_CARDIO_BINDING_H
#define FM_CARDIO_BINDING_H

#define FM_CARDIO_HANDLE_LIMIT 0xffffffffu
#define FM_CARDIO_OPEN_MAKES_FOLDERS 0
#define FM_CARDIO_CALLS_BACK_INSIDE 1
/* Stock owns the read handles of an SD card that went; the one that replaced
 * it may already have been given the same numbers. */
#define FM_CARDIO_CLOSES_LATE_READS 0
#define FM_CARDIO_SESSIONS_IN_JOB 1

/* cardio/exr2/medium compares; cardio/exr2/sampled-presence answers no. */
#define FM_CARDIO_COMPARES_SD_CARDS 1
int FM_CardioProvider_inspects(const struct FM_CardioJob *job);
void FM_CardioProvider_watchFolder(struct FM_CardioFolder *folder);

/* cardio/exr2/refused-writes counts them; cardio/exr2/reported-writes: stock returns the error. */
#define FM_CARDIO_HIDES_REFUSED_WRITES 1
unsigned int FM_CardioProvider_refusedWrites(void);

/* cardio/exr2/close-hold keeps stock's close back; cardio/exr2/unheld-close: that close is not located. */
#define FM_CARDIO_HOLDS_CLOSE 1
int FM_CardioProvider_openTicket(struct FM_SdCardTicket *ticket);
void FM_CardioProvider_closeTicket(struct FM_SdCardTicket *ticket);
int FM_CardioProvider_holdsClose(void);
int FM_CardioProvider_enterGate(void);
void FM_CardioProvider_leaveGate(void);
/* 1 when a new job may start. Asked after the job has taken the queue. */
int FM_CardioExr2_admits(void);
/* A stock request has called back. */
void FM_CardioExr2_progress(void);
static inline int FM_CardioProvider_confirm(struct FM_CardioJob *job, int op, const struct FM_CardioAdmission *seen)
{ (void)job; (void)op; (void)seen; return FM_CardioExr2_admits(); }
static inline void FM_CardioProvider_returned(int bank, int claimed)
{ (void)bank; (void)claimed; FM_CardioExr2_progress(); }

#include "../../../include/fm_cardio_plain.h"

#endif
