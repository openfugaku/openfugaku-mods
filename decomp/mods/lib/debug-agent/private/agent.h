#ifndef FM_DEBUG_AGENT_PRIVATE_H
#define FM_DEBUG_AGENT_PRIVATE_H
/* What the UI task (agent.c) and the worker (worker.c, requests.c) share. */
#include <stdint.h>

#include "child.h"
#include "config.h"
#include "deploy.h"

#define FM_DEBUG_TICKS_PER_SECOND 100u
#define FM_DEBUG_FOLDER "B:\\FFDB\\"

/* Work the worker asks the UI task to do. While job_state is POSTED or CLAIMED the job,
 * its words and the staging memory belong to the UI task, however long that takes. */
typedef enum FM_DebugJobKind {
    FM_DebugJobKind_CALL,
    FM_DebugJobKind_PATCH,
    FM_DebugJobKind_CHECK_LIVE, /* only whether START_LIVE could load */
    FM_DebugJobKind_START_LIVE,
    FM_DebugJobKind_START_TRIAL,
    FM_DebugJobKind_STOP,
} FM_DebugJobKind;

typedef struct FM_DebugPatchWord {
    uint64_t address;
    uint32_t expected, value;
} FM_DebugPatchWord;
#define FM_DEBUG_PATCH_WORDS 256u

typedef struct FM_DebugJob {
    uint32_t kind;           /* an FM_DebugJobKind */
    uint32_t offs;           /* FM_DebugSwitch_offs of its session: after another off it does not run */
    uint64_t address, arguments[8];
    const FM_DebugPatchWord *words;
    uint32_t word_count;
    FM_DebugChildFile file;
    uint64_t result;         /* CALL: x0; PATCH: words written, or the first that differed; START: an FM_DebugLoad */
    int refused;             /* the UI task's state or a check did not allow it */
} FM_DebugJob;
enum { FM_DEBUG_JOB_FREE, FM_DEBUG_JOB_POSTED, FM_DEBUG_JOB_CLAIMED, FM_DEBUG_JOB_DONE };

/* Why no payload has started yet, or how that was settled. */
typedef enum FM_DebugBoot {
    FM_DebugBoot_SETTLED,
    FM_DebugBoot_HOLD,   /* a trial waits for the client's TRY */
    FM_DebugBoot_WINDOW, /* an unproven build waits for the Q button */
    FM_DebugBoot_LOADING,
} FM_DebugBoot;

/* The radio's power and driver on one side, putting off the automatic power-off on
 * the other: together they froze the camera. */
enum { FM_DEBUG_RADIO_FREE, FM_DEBUG_RADIO_KEEPING_AWAKE, FM_DEBUG_RADIO_CHANGING };

typedef struct FM_DebugShared {
    FM_DebugConfig config;       /* unchanged after the start */
    FM_Deploy deploy;            /* the worker's after the start */
    FM_DebugJob job;
    /* Shared words, all through FM_DebugShared_get and _set. */
    uint32_t job_state;          /* FM_DEBUG_JOB_* */
    /* The UI task's: */
    uint32_t boot;               /* an FM_DebugBoot */
    uint32_t boot_load;          /* FM_DebugLoad of the automatic start */
    uint32_t drop_trial;         /* the worker should drop the trial this start began with, */
    uint32_t start_generation;   /* which has this generation */
    uint32_t events, idles;      /* idles: rounds the UI task has finished */
    uint32_t steady_since;       /* the tick from which rounds have followed each other without a gap */
    uint32_t last_idle;          /* the tick the last round ended; written after steady_since */
    uint32_t started;
    /* The worker's: */
    uint32_t client;             /* an authenticated client is connected */
    uint32_t worker_seen;        /* the tick the worker last came round */
    uint32_t radio_changed, radio_settled; /* whether the network has changed at all, and the tick it last ended */
    /* Taken by either with FM_DebugShared_take: */
    uint32_t radio;              /* FM_DEBUG_RADIO_* */
} FM_DebugShared;
extern FM_DebugShared FM_DebugShared_state;

static inline uint32_t FM_DebugShared_get(const uint32_t *word)
{
    return __atomic_load_n(word, __ATOMIC_SEQ_CST);
}

static inline void FM_DebugShared_set(uint32_t *word, uint32_t value)
{
    __atomic_store_n(word, value, __ATOMIC_SEQ_CST);
}

static inline int FM_DebugShared_take(uint32_t *word, uint32_t from, uint32_t to)
{
    return __atomic_compare_exchange_n(word, &from, to, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

const char *FM_DebugAgent_slotPath(int slot);
/* Any task: the UI task has finished round after round for so long, up to just now. */
int FM_DebugAgent_steady(uint32_t ticks);

void FM_DebugWorker_run(void);

typedef struct FM_DebugRequest FM_DebugRequest;
/* The UI task still has a job, and with it the staging memory. */
int FM_DebugWorker_jobPending(void);
/* The empty job to fill in, or 0 while one is pending. */
FM_DebugJob *FM_DebugWorker_job(FM_DebugJobKind kind);
/* Have the UI task run it, and wait for it to begin at most this long. */
enum { FM_DEBUG_JOB_RAN, FM_DEBUG_JOB_CANCELED, FM_DEBUG_JOB_UNFINISHED };
int FM_DebugWorker_runJob(uint32_t milliseconds);
/* Set: take the network down until the switch is set again, or the next start. */
extern volatile uint32_t FM_DebugWorker_networkOff;
extern uint32_t FM_DebugWorker_ipv4;
#endif
