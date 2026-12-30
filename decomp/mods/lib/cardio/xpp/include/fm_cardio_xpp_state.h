/* Private to cardio/xpp and its variants: the switches a target header may set
 * (../../../../targets/x100f-212.h documents each), and what the parts share. */
#ifndef FM_CARDIO_XPP_STATE_H
#define FM_CARDIO_XPP_STATE_H

#include "../../include/fm_cardio_provider.h"
#include "fm_cardio_xpp.h"
#include "x70mod.h"
#include "x70_lifetime.h"

#if defined(XPP_CARDIO_STOCK_GATE) && !defined(XPP_CARDIO_ASYNC_OPEN)
#error "lib/cardio must not call the blocking stock open stub from the timer thread (XPP_CARDIO_ASYNC_OPEN)"
#endif
/* FM_CardioXpp_open's own early errors (no drive letter, no drive) and the builder's (no SD card:
 * storage_media_ready != 0; status 9 on the media task) call the callback in this call, on the
 * caller's task, while the caller is still inside its issue.
 * Only the task-issue callbacks make that safe: they record, and the step runs at the next poll. */
#if defined(XPP_CARDIO_ASYNC_OPEN) && !defined(XPP_CARDIO_TASK_ISSUE)
#error "XPP_CARDIO_ASYNC_OPEN calls back synchronously on early errors; it needs XPP_CARDIO_TASK_ISSUE"
#endif
#if defined(XPP_CARDIO_SESSIONS) && (!defined(XPP_CARDIO_WORKER) || !defined(XPP_CARDIO_STOCK_GATE) || !defined(XPP_CARDIO_BATCH))
#error "XPP sequential sessions require the owned worker and observed admission"
#endif
#if defined(XPP_CARDIO_WORKER) && (!defined(XPP_CARDIO_TASK_ISSUE) || !defined(XPP_CARDIO_REQUEST_TIMEOUT_MS))
#error "Cardio worker requires deferred callbacks and per-request ownership"
#endif
#if defined(XPP_CARDIO_WORKER) && defined(XPP_CARDIO_DELETE) && !defined(XPP_CARDIO_EXEC_GATE)
#error "Worker-owned deletion requires an execution gate"
#endif
#if defined(XPP_CARDIO_READONLY) && !defined(XPP_CARDIO_WORKER)
#error "XPP_CARDIO_READONLY is issued by the worker task (XPP_CARDIO_WORKER)"
#endif
#if defined(XPP_CARDIO_REQUEST_TIMEOUT_MS) && !defined(XPP_CARDIO_STOCK_GATE)
#error "XPP_CARDIO_REQUEST_TIMEOUT_MS reads the stock media-busy words of XPP_CARDIO_STOCK_GATE"
#endif
#if defined(XPP_CARDIO_REQUEST_TIMEOUT_MS) && !defined(XPP_CARDIO_WATCHDOG)
#error "XPP_CARDIO_REQUEST_TIMEOUT_MS runs in the watchdog (XPP_CARDIO_WATCHDOG)"
#endif
#if defined(XPP_CARDIO_EXEC_GATE) && !defined(XPP_CARDIO_TASK_ISSUE)
#error "XPP_CARDIO_EXEC_GATE resubmits refused opens from the polling task (XPP_CARDIO_TASK_ISSUE)"
#endif
#if defined(XPP_CARDIO_STILL_OPEN) && !defined(XPP_CARDIO_REQUEST_TIMEOUT_MS)
#error "XPP_CARDIO_STILL_OPEN tells lib/cardio's own handles apart by their tokens (XPP_CARDIO_REQUEST_TIMEOUT_MS)"
#endif

#define Q FM_cardioQueue
#define READ(lvalue) FM_CARDIO_LOOK(lvalue)

int dispatch_elapsed_milliseconds(int start_ticks);
#define MS() ((unsigned int)dispatch_elapsed_milliseconds(0))
extern int *storage_context_slot;       /* the SD card's device context */
/* 0 when the SD card is ready: the X70's storage_check_media_ready. Named apart because the symbol
 * map's weak match of that name (0xcdfca8) is the drive-letter parser instead. */
#ifdef __arm__
#define FAR __attribute__((long_call))
#else
#define FAR
#endif
FAR int storage_media_ready(int drive);

/* Per bank, beside the shared queue's. */
struct FM_CardioXppBanks {
    /* The bank's outstanding request (enum FM_CardioRequestStage), the clock of its last sign of life
     * and the token its open's builder allocated (the open export returns it: it is the handle). */
    volatile int stage[FM_CARDIO_BANKS], token[FM_CARDIO_BANKS], retry[FM_CARDIO_BANKS];
    volatile unsigned int quiet[FM_CARDIO_BANKS];
    /* 1 once a transfer was taken as lost: the job is neither restarted into its buffer nor released. */
    volatile int quarantine[FM_CARDIO_BANKS];
    /* 1 while the bank's open export call has not returned: its token is not stored yet, so a callback
     * recorded meanwhile is run only after the issue has returned. */
    volatile int issuing[FM_CARDIO_BANKS];
    /* A checked write's open, and why the execution gate refused the bank's open. */
    volatile int checked[FM_CARDIO_BANKS], exec_cancel[FM_CARDIO_BANKS];
    /* An answer waiting for the task that may take the job's next step. */
    FM_CardioDeferredBody volatile deferred[FM_CARDIO_BANKS];
    volatile int deferred_a[FM_CARDIO_BANKS], deferred_b[FM_CARDIO_BANKS];
    /* A listing owns the output buffer and the volume's cursor until its last callback. */
    unsigned char listing[FM_CARDIO_BANKS];
    unsigned int queued_at[FM_CARDIO_BANKS], request_at[FM_CARDIO_BANKS];
    unsigned int session_generation[FM_CARDIO_BANKS];
    volatile unsigned int session_cancel[FM_CARDIO_BANKS], session_pending[FM_CARDIO_BANKS];
};
extern struct FM_CardioXppBanks FM_cardioXppBanks;
#define XB FM_cardioXppBanks
extern volatile struct FM_CardioStats FM_cardioStats;

#ifdef XPP_CARDIO_REQUEST_TIMEOUT_MS
#define ISSUING(k) XB.issuing[k]
#else
#define ISSUING(k) 0
#endif
#define ISSUE x70_callback_issued(),

/* requests.c: note the bank's next request, and time its issue. */
unsigned int FM_CardioXpp_issuing(int bank, int stage);
void FM_CardioXpp_issued(unsigned int start);
void FM_CardioXpp_stage(int bank, int stage);

/* deferral.c: stock's callback, on the media task; the step runs where the body lets it. */
void FM_CardioXpp_deliver(int bank, FM_CardioDeferredBody step, int a, int b);
void FM_CardioXpp_runRecorded(void);
/* A step of the bank waits on purpose: its chain is paused, not stalled in stock. */
int FM_CardioXpp_paused(int bank);
int FM_CardioXpp_recordedWaiting(void);
#define FM_CARDIO_DELIVER(bank, step, a, b) FM_CardioXpp_deliver(bank, step, a, b)

/* lost.c: requests without an answer, and tokens presumed held by stock until power-off. */
void FM_CardioXpp_leak(int token);
void FM_CardioXpp_unleak(int token);
int FM_CardioXpp_isLeaked(int token);
/* What counts against XPP_CARDIO_MAX_LEAKS; at the limit no job starts. */
unsigned int FM_CardioXpp_lostTokens(void);
void FM_CardioXpp_requestLost(int bank, unsigned int now);

/* stock_gate.c */
int FM_CardioXpp_stockGate(int skip_quiet, int strict_quiet, int settled);
/* 1 for an operation that may start after the settled quiet time now. */
int FM_CardioXpp_settledOperation(int op);
unsigned int FM_CardioXpp_foreignRevision(void);
int FM_CardioXpp_continuing(unsigned int revision, int settled);
/* An operation whose requests the dequeue observer can tell from stock's. */
int FM_CardioXpp_batchOperation(int op);
extern volatile unsigned int FM_cardioStockWaits;
void FM_CardioXpp_continuationStarted(struct FM_CardioJob *job, const struct FM_CardioAdmission *);
void FM_CardioXpp_mediaFinished(const struct FM_CardioJob *job, int bank, int status);
void FM_CardioXpp_noteMediaMessage(unsigned int queue, const unsigned int *packet);

/* shot.c */
void FM_CardioXpp_sampleShot(void);
int FM_CardioXpp_shotOrScan(void);
int FM_CardioXpp_shotHoldsIssue(void);
/* Memory reads only, on the media task: no shot is on. */
int FM_CardioXpp_quietNow(void);

/* listing.c */
extern const FM_CardioStatusCallback FM_cardioXppListed[FM_CARDIO_BANKS], FM_cardioXppDeleted[FM_CARDIO_BANKS];
int FM_CardioXpp_sendFind(unsigned int code, const void *payload, unsigned int size);

/* execution.c: on the media task when stock dequeues an open whose caller callback is `callback`: 1 to
 * let it run, 0 to have it rejected. Stock's opens answer 1 at once. */
int FM_CardioXpp_openExecuting(const void *callback);
/* The same for a worker-owned delete. */
int FM_CardioXpp_deleteExecuting(const void *callback);
enum { EXEC_CANCEL_RETRY = 1, EXEC_CANCEL_FINAL = 2 };

/* issue.c */
int FM_CardioXpp_deleteCallback(int bank, unsigned int callback);
/* A request waits for the worker. */
int FM_CardioXpp_queued(void);
/* Queue a find for the worker; 0 when queued. */
int FM_CardioXpp_queueFind(unsigned int code, const void *payload, unsigned int size);

/* sessions.c: one sequential session keeps its bank between chunks. */
unsigned int FM_CardioXpp_sessions(void);
int FM_CardioXpp_sessionBank(const struct FM_CardioJob *job);
int FM_CardioXpp_sessionOwnsToken(int token);
void FM_CardioXpp_sessionDrain(void);

/* The two halves of presence, a variant each: stock selected an SD card, and mounted its drive. */
int FM_CardioXpp_selected(void);
int FM_CardioXpp_driveMounted(void);

/* close-hold: 1 while stock's unmount of the SD card is being sent at a power-off. No open for writing goes out. */
int FM_CardioXpp_closing(void);

#ifdef XPP_CARDIO_WORKER
/* worker/worker.c: the task that owns every native request. Producers enter before they publish. */
int FM_CardioWorker_ready(void);
/* Admission is closed, but the owner still drains accepted native work. */
int FM_CardioWorker_closing(void);
/* A successful enter holds admission until leave publishes the producer's work. */
int FM_CardioWorker_enter(void);
void FM_CardioWorker_leave(void);
int FM_CardioWorker_owner(void);
void FM_CardioWorker_wake(void);
/* issue.c, called by the owner */
void FM_CardioWorker_drain(void);
int FM_CardioWorker_idle(void);
/* Owner-only deadline query: zero when no timed revisit is needed. */
unsigned int FM_CardioWorker_next_wake_ms(void);
#endif

#endif
