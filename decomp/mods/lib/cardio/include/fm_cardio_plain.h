/* The answers of a camera whose requests need no care of their own: they are
 * issued where they are asked for, their callbacks run the next step in place,
 * and a session is parked in its job. A provider's target/fm_cardio_binding.h
 * includes this, or declares the same functions and defines them. */
#ifndef FM_CARDIO_PLAIN_H
#define FM_CARDIO_PLAIN_H

/* X-Processor 5 has a worker to create. */
#ifndef FM_CARDIO_PREPARES
static inline int FM_CardioProvider_prepare(void) { return 0; }
#endif

/* An EXR Processor II body compares the SD card after a sleep (exr2/medium). Elsewhere every closed
 * storage is a new medium. */
#ifndef FM_CARDIO_COMPARES_SD_CARDS
/* The provider's own job, which looks at an SD card that is not decided yet: it may begin. */
static inline int FM_CardioProvider_inspects(const struct FM_CardioJob *job) { (void)job; return 0; }
static inline void FM_CardioProvider_watchFolder(struct FM_CardioFolder *folder) { (void)folder; }
#endif

/* EXR Processor II: stock can report a write that the SD card refused as done (exr2/refused-writes). */
#ifndef FM_CARDIO_HIDES_REFUSED_WRITES
#define FM_CARDIO_HIDES_REFUSED_WRITES 0
/* SD card writes that failed although stock reports them as done. A request's own are counted before its
 * callback runs. */
static inline unsigned int FM_CardioProvider_refusedWrites(void) { return 0; }
#endif

#ifndef FM_CARDIO_HOLDS_CLOSE
#include "fm_cardio_unheld.h"
#endif

/* Someone waits: run what waits for a polling task. */
static inline void FM_CardioProvider_poll(void) {}
/* Whether this task may run the watchdog. */
static inline int FM_CardioProvider_watches(void) { return 1; }
/* The watchdog's look at one bank: 1 when the provider dealt with it. */
static inline int FM_CardioProvider_watch(int bank, int state, unsigned int now)
{ (void)bank; (void)state; (void)now; return 0; }
/* A bank whose request never came back may be used again. */
static inline int FM_CardioProvider_mayFree(int bank) { (void)bank; return 1; }
/* The queue must wait for the bank's transfer without a time limit. */
static inline int FM_CardioProvider_holdsTransfer(int bank) { (void)bank; return 0; }

/* Around a start: 0 refuses it. */
static inline int FM_CardioProvider_enter(void) { return 1; }
static inline void FM_CardioProvider_leave(void) {}
/* The queue has no job, but none may begin: X-Processor 5 asks its worker and stock's open files. The
 * provider that answers 1 calls FM_CardioQueue_released when that ends, and answers 1 until then. */
#ifndef FM_CARDIO_BLOCKS
static inline int FM_CardioProvider_blocked(void) { return 0; }
#endif
/* The queue is free: may this job begin now? */
static inline int FM_CardioProvider_admit(struct FM_CardioJob *job, int op, struct FM_CardioAdmission *seen)
{ (void)job; (void)op; (void)seen; return 1; }
#ifndef FM_CARDIO_HOLDS_CLOSE
/* The job holds the queue: is that answer still good? */
static inline int FM_CardioProvider_confirm(struct FM_CardioJob *job, int op, const struct FM_CardioAdmission *seen)
{ (void)job; (void)op; (void)seen; return 1; }
#endif
/* The job has its bank and generation; nothing was issued. */
static inline void FM_CardioProvider_began(int bank, struct FM_CardioJob *job, const struct FM_CardioAdmission *seen)
{ (void)bank; (void)job; (void)seen; }

#ifndef FM_CARDIO_HOLDS_CLOSE
/* A request of the bank returned; `claimed` for a live job's. */
static inline void FM_CardioProvider_returned(int bank, int claimed) { (void)bank; (void)claimed; }
#endif
static inline void FM_CardioProvider_released(int bank) { (void)bank; }
/* The job is about to end: 1 when its bank stays with its session. */
static inline int FM_CardioProvider_parks(int bank, struct FM_CardioJob *job, int status)
{ (void)bank; (void)job; (void)status; return 0; }
static inline void FM_CardioProvider_abandoning(int bank, struct FM_CardioJob *job) { (void)bank; (void)job; }
/* The bank's session was abandoned between two requests. */
static inline int FM_CardioProvider_canceled(int bank) { (void)bank; return 0; }

/* Sessions: the next chunk of an open one, or its close (length 0). */
static inline int FM_CardioProvider_resume(struct FM_CardioJob *job, char *buffer, int length, int final)
{ return FM_CardioStream_resume(job, buffer, length, final); }
static inline int FM_CardioProvider_streamOpen(const struct FM_CardioJob *job)
{ return FM_CardioStream_open(job); }
static inline int FM_CardioProvider_sessionRetained(const struct FM_CardioJob *job)
{ return FM_CardioStream_retained(job); }
static inline void FM_CardioProvider_batch(struct FM_CardioJob *job, int begins) { (void)job; (void)begins; }

/* Stock may be handed a request now. */
static inline int FM_CardioProvider_driveReady(void) { return 1; }
/* The handle a successful open reported is the one it was issued. */
static inline int FM_CardioProvider_openedHandle(int bank, int handle)
{ (void)bank; return FM_CardioQueue_handleOk(handle, handle); }
/* The open was rejected when stock ran it: 1 when the provider dealt with the job. */
static inline int FM_CardioProvider_openRejected(int bank, struct FM_CardioJob *job, int status, int writing)
{ (void)bank; (void)job; (void)status; (void)writing; return 0; }
/* A late open's handle, about to be closed; and one that cannot be. */
static inline void FM_CardioProvider_recovered(int handle) { (void)handle; }
static inline void FM_CardioProvider_lostHandle(int handle) { (void)handle; }
/* A checked write's question is asked again when stock runs its open. */
static inline void FM_CardioProvider_checkOpen(int bank, int checked) { (void)bank; (void)checked; }

/* A buffer stock can move; and its cache lines before and after a transfer. */
static inline int FM_CardioProvider_bufferOk(const void *buffer, unsigned int bytes, int reading)
{ (void)buffer; (void)bytes; (void)reading; return 1; }
static inline void FM_CardioProvider_syncBuffer(const void *buffer, int bytes) { (void)buffer; (void)bytes; }

#endif
