/* Between lib/cardio's shared code and the part that reaches stock. Callers
 * include fm_cardio.h only.
 *
 * Stock's requests are asynchronous and their callbacks carry no context, so
 * one job runs at a time and the callback itself says which: every request of
 * a job is issued with the callbacks of the job's bank, one of BANKS copies of
 * each. A callback whose bank holds no live job belongs to an old one; it is
 * dropped and never touches the current job. Its bank stays reserved until that
 * callback came, so no new job reuses it while stock still has a request.
 *
 * The shared code owns the queue, the banks and the steps of a job. A provider
 * places their storage (FM_CARDIO_QUEUE_DEFINE), issues requests, delivers each
 * callback to its step, and answers the questions below. fm_cardio_plain.h
 * answers the ones a camera has no use for. */
#ifndef FM_CARDIO_PROVIDER_H
#define FM_CARDIO_PROVIDER_H

#include "target/fm_cardio_compile.h" /* before any function: the caller's register rules */
#include "fm_cardio.h"
#include "fm_cardio_events.h"
#include "fm_cardio_folder.h"
#include "fm_sd_card_hold.h"
#include "fm_cardio_job_engine.h"

#define FM_CARDIO_BANKS 4
_Static_assert(FM_CARDIO_BANKS == FM_CARDIO_BANK_COUNT, "one callback set per bank");
#define FM_CARDIO_LOOK(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))

/* The kind of session a bank serves, kept after its job is gone. */
enum { FM_CARDIO_NO_STREAM, FM_CARDIO_READS, FM_CARDIO_WRITES };

/* Written on the storage task, the polling tasks and either core. */
struct FM_CardioQueue {
    volatile int state[FM_CARDIO_BANKS];                /* enum FM_CardioBankState */
    struct FM_CardioJob *volatile job[FM_CARDIO_BANKS];
    volatile int handle[FM_CARDIO_BANKS];               /* stock's handle, open for the bank's requests */
    /* A late callback can outlive both the job and its session: the storage session its request was
     * issued in, and the medium it belongs to. */
    volatile unsigned int mount[FM_CARDIO_BANKS];
    volatile FM_CardioMedium medium[FM_CARDIO_BANKS];
    volatile int stream[FM_CARDIO_BANKS];
    volatile int abandoned[FM_CARDIO_BANKS];
    volatile int release_notice[FM_CARDIO_BANKS];
    volatile unsigned int since[FM_CARDIO_BANKS];       /* clock of the last progress; 0 = not stamped */
    /* 1 while the bank's request moves its job's buffer. Only a callback of the bank ends it. */
    volatile int transfer[FM_CARDIO_BANKS];
    /* A late session write closes at this acknowledged prefix. -1: a session without one, whose bank
     * is kept until its late answer. 0: no session. */
    volatile int prefix[FM_CARDIO_BANKS];
    volatile int watching;
    volatile int present;                               /* last look at the slot; -1 before the first */
    volatile unsigned int media_epoch, revision;
    /* Advances whenever stock closes storage: its file handles end there, even when the same SD card
     * is mounted again. */
    volatile unsigned int mount_epoch;
    unsigned int written;                               /* bytes of the running job's write, for the log */
    unsigned int refused_writes;                        /* the provider's count, when the running job last looked */
    int write_pass;                                     /* what a write is putting in the file */
};
extern struct FM_CardioQueue FM_cardioQueue;

#define FM_CARDIO_QUEUE_DEFINE(PLACED) \
    PLACED struct FM_CardioQueue FM_cardioQueue = { .present = -1 }; \
    PLACED struct FM_CardioJob *volatile FM_cardioActive; \
    PLACED volatile int FM_cardioPublishing, FM_cardioHold; \
    PLACED volatile unsigned int FM_cardioJobs, FM_cardioGeneration, FM_cardioStale, FM_cardioTimeouts, \
        FM_cardioBadHandles

/* Handles refused before a stock call. */
extern volatile unsigned int FM_cardioBadHandles;

typedef void (*FM_CardioStatusCallback)(int status);
typedef void (*FM_CardioValueCallback)(int status, int value);

/* What a start saw when it was admitted, to compare once it holds the queue. */
struct FM_CardioAdmission {
    unsigned int revision, tick, epoch, generation;
    int continuing;
    int settled;            /* admitted after the shorter quiet time only (FM_Cardio_stockSettled) */
};

/* ---- what the shared code offers a provider ---- */

/* A request that was not sent. */
enum {
    FM_CARDIO_REFUSED_HANDLE = -1,
    FM_CARDIO_REFUSED_DRIVE = -2,
    FM_CARDIO_REFUSED_MEDIUM = -3,
    FM_CARDIO_REFUSED_CANCELED = -4,
    FM_CARDIO_REFUSED_CLOSING = -5,     /* stock is closing the SD card */
};

int FM_CardioQueue_change(int bank, enum FM_CardioBankEvent event);
/* The bank that runs this job, or -1. */
int FM_CardioQueue_bank(const struct FM_CardioJob *job);
/* A callback of `bank` begins: its live job, or 0 for a late callback of an old
 * job, which ends with FM_CardioQueue_drop once it issues nothing more. */
struct FM_CardioJob *FM_CardioQueue_claim(int bank);
/* It ends with the job's next request in flight. */
void FM_CardioQueue_unclaim(int bank);
void FM_CardioQueue_drop(int bank);
/* 1 when the late callback is part of a scan that must run to its end; then its next request went out. */
int FM_CardioQueue_isOrphan(int bank);
void FM_CardioQueue_scansOn(int bank);
void FM_CardioQueue_finish(struct FM_CardioJob *job, int status);
/* Fail the job of a watched bank; its late callback is dropped. */
void FM_CardioQueue_expire(int bank, int status);
void FM_CardioQueue_publish(struct FM_CardioJob *job, int status);
/* End the job whose request was refused (FM_CARDIO_REFUSED_*). */
void FM_CardioQueue_refuse(int bank, struct FM_CardioJob *job, int refused);
/* Close a handle a late callback of an old job left open. */
void FM_CardioQueue_closeLate(int bank, int handle, int writing);
/* The watchdog's turn, for a provider's own task; polling runs it too. */
void FM_CardioQueue_watch(void);
/* Tell whoever waits for the queue that it is free: a FM_CardJobCompleted without a job. */
void FM_CardioQueue_released(void);
/* A request returned without a claim. */
void FM_CardioQueue_returned(int bank);
/* Take the queue and a bank for a job, inside FM_CardioProvider_enter. `medium` is for a write or a
 * delete, 0 otherwise; `name` may be 0. The bank, or FM_CARDIO_REFUSED. */
int FM_CardioQueue_begin(struct FM_CardioJob *job, int op, FM_CardioMedium medium, const char *folder,
                         const char *name);
/* The same for the next chunk of the job's session, or its close: it goes on with its medium and
 * storage session, and can begin without an SD card, to end. */
int FM_CardioQueue_beginResumed(struct FM_CardioJob *job);
int FM_CardioQueue_free(void);
/* "C:\" + folder [+ "\" + name] on the SD card's drive, up to `levels` folders (0 = all). */
void FM_CardioQueue_path(const struct FM_CardioJob *job, char *out, int levels, int with_name);
/* Nonzero for a handle that may reach stock: valid, and the one the bank's open reported. */
int FM_CardioQueue_handleOk(int handle, int expect);
/* The bank's session still has its open file; 1 for a bank without a session. */
int FM_CardioQueue_sessionCurrent(int bank);
int FM_CardioQueue_changesMedium(int op);       /* the operation writes or deletes */
/* Why a write or a delete of the bank may not go on: another SD card, or its storage session ended.
 * 0 when it may. Reads memory only: also for stock's media task. */
int FM_CardioQueue_writeRefusal(int bank);
/* The same for the job that holds the queue, 0 when it does not write: for a request that is sent
 * some time after its step issued it. */
int FM_CardioQueue_activeWriteRefusal(void);
/* 1 when the begun write or delete may not go on: the job has ended. */
int FM_CardioQueue_refuseWrite(struct FM_CardioJob *job);

/* One look at the slot, with everything that follows from a change. */
int FM_CardioQueue_look(void);
/* Stock closed storage: the open handles ended with it. */
void FM_CardioQueue_storageClosed(void);
/* The SD card was taken out, or is another one: a new medium. Whoever says so emits FM_CardChanged. */
void FM_CardioQueue_removed(void);
FM_CardState FM_CardioQueue_sampledState(void);

/* Requests with their shared checks; 0, or FM_CARDIO_REFUSED_* with nothing sent. One made by a
 * step hands the bank back (unclaim), so the step is over. */
int FM_CardioQueue_read(int bank, FM_CardioValueCallback, int handle, int size, void *buffer);
int FM_CardioQueue_write(int bank, FM_CardioValueCallback, int handle, int size, const void *buffer);
enum { FM_CARDIO_CLOSE_FAILED = -1, FM_CARDIO_CLOSE_PLAIN = 0 };    /* or the written size */
int FM_CardioQueue_close(int bank, FM_CardioStatusCallback, int handle, int size);
void FM_CardioQueue_open(int bank, FM_CardioValueCallback, const char *path, int mode);

/* 0 for a dot, hidden, system or volume entry, which no listing reports. */
int FM_CardioQueue_lists(const char *name, unsigned int attributes);
/* Store one listed entry, unless no listing reports it. A timed listing has job->size nonzero. */
void FM_CardioQueue_listed(struct FM_CardioJob *job, const char *name, unsigned int attributes,
                           unsigned int bytes, unsigned int written);

/* Sessions parked in the job between chunks: what a provider without its own
 * sessions does for FM_CardioProvider_resume. */
int FM_CardioStream_resume(struct FM_CardioJob *job, char *buffer, int length, int final);
int FM_CardioStream_open(const struct FM_CardioJob *job);
int FM_CardioStream_retained(const struct FM_CardioJob *job);

/* The steps of a job, one per stock callback (fm_cardio_callbacks.h). */
void FM_CardioStep_openedRead(int bank, int status, int handle);
void FM_CardioStep_soughtRead(int bank, int status);
void FM_CardioStep_readWhole(int bank, int status, int bytes);
void FM_CardioStep_readRange(int bank, int status, int bytes);
void FM_CardioStep_closedRead(int bank, int status);
void FM_CardioStep_folderMade(int bank, int status);
void FM_CardioStep_openedWrite(int bank, int status, int handle);
void FM_CardioStep_probedWrite(int bank, int status);
void FM_CardioStep_reopensWrite(int bank, int status);
void FM_CardioStep_soughtWrite(int bank, int status);
void FM_CardioStep_wrote(int bank, int status, int bytes);
void FM_CardioStep_closedWrite(int bank, int status);
/* The only answer of a delete, or of a listing that is complete with it. */
void FM_CardioStep_answered(int bank, int status);
extern const FM_CardioValueCallback
    FM_cardioOpenedRead[FM_CARDIO_BANKS], FM_cardioReadWhole[FM_CARDIO_BANKS],
    FM_cardioReadRange[FM_CARDIO_BANKS], FM_cardioOpenedWrite[FM_CARDIO_BANKS],
    FM_cardioWrote[FM_CARDIO_BANKS];
extern const FM_CardioStatusCallback
    FM_cardioSoughtRead[FM_CARDIO_BANKS], FM_cardioClosedRead[FM_CARDIO_BANKS],
    FM_cardioProbedWrite[FM_CARDIO_BANKS],
    FM_cardioReopensWrite[FM_CARDIO_BANKS], FM_cardioSoughtWrite[FM_CARDIO_BANKS],
    FM_cardioClosedWrite[FM_CARDIO_BANKS];

/* ---- what every provider answers ---- */

unsigned int FM_CardioProvider_capabilities(void);
unsigned int FM_CardioProvider_milliseconds(void);
char FM_CardioProvider_drive(void);             /* the SD card's drive letter */
/* An SD card is in the slot, stock uses it, and it is decided whether it is the one before. */
int FM_CardioProvider_present(void);
/* The camera reports removals itself (FM_CardioQueue_removed); a look only follows. */
int FM_CardioProvider_reportsRemovals(void);

/* Requests. The callback runs once, possibly before the call returns. */
void FM_CardioProvider_open(int bank, FM_CardioValueCallback, const char *path, int mode);
void FM_CardioProvider_read(int bank, FM_CardioValueCallback, int handle, int size, void *buffer);
void FM_CardioProvider_write(int bank, FM_CardioValueCallback, int handle, int size, const void *buffer);
void FM_CardioProvider_seek(int bank, FM_CardioStatusCallback, int handle, unsigned int offset);
void FM_CardioProvider_close(int bank, FM_CardioStatusCallback, int handle, int size);
/* Create one folder; nonzero: not sent. A camera whose open creates them never gets here
 * (FM_CARDIO_OPEN_MAKES_FOLDERS). */
int FM_CardioProvider_makeFolder(int bank, const char *path);
/* The same at once, from the storage task, for a path the request cannot carry. */
int FM_CardioProvider_makeFolderNow(const char *path);
enum FM_CardioListing { FM_CARDIO_FILES, FM_CARDIO_FILES_AND_FOLDERS, FM_CARDIO_FOLDERS };
/* List into the job; ends it on an error. */
void FM_CardioProvider_list(int bank, struct FM_CardioJob *job, enum FM_CardioListing);
void FM_CardioProvider_delete(int bank, struct FM_CardioJob *job, const char *path);
void FM_CardioProvider_setReadOnly(int bank, struct FM_CardioJob *job, const char *path, int option);
/* The log: a job took the queue, a job ended, and an unusual turn of a bank. */
enum FM_CardioTurn { FM_CARDIO_TURN_LATE, FM_CARDIO_TURN_TIMED_OUT, FM_CARDIO_TURN_HOLD_ENDED, FM_CARDIO_TURN_BANK_FREED };
void FM_CardioProvider_logStarted(const struct FM_CardioJob *job);
void FM_CardioProvider_logEnded(const struct FM_CardioJob *job, int status, unsigned int bytes);
void FM_CardioProvider_logTurn(enum FM_CardioTurn turn, unsigned int value);

/* The selected provider's constants and its answers to the questions fm_cardio_plain.h lists:
 *   FM_CARDIO_HANDLE_LIMIT        the first number that is no handle
 *   FM_CARDIO_OPEN_MAKES_FOLDERS  an open for writing creates the folders of its path
 *   FM_CARDIO_CALLS_BACK_INSIDE   a request can run its callback before it returns, on this task
 *   FM_CARDIO_CLOSES_LATE_READS   a late read handle is closed whatever became of its SD card
 *   FM_CARDIO_SESSIONS_IN_JOB     a session is parked in its job, not in its bank
 */
#include "target/fm_cardio_binding.h"

#endif
