#ifndef FM_DSP_JOBS_H
#define FM_DSP_JOBS_H

/* Run one bounded job of a build-declared program on the image processor's
 * DSP, naming up front the memory the job may use, and learn how it ended.
 *
 * Regions fix the DSP's addresses and the cache and ownership handoff. They
 * do not bound what a running program writes: that bound is the trusted,
 * build-checked program's. Every refusal is decided before the provider
 * touches a register, the DSP's program memory or the stock DSP lock. */

#include <stdbool.h>
#include <stdint.h>

#include "fm_event.h"
#include "fm_memory.h"

/* No provider offers a longer deadline until a camera test has shown what
 * stock's DSP users do after a hang. */
#define FM_DSP_JOBS_LONGEST_DEADLINE_MS 2000u
/* The most memory regions one job names. */
#define FM_DSP_JOBS_MOST_REGIONS 8

enum FM_DspJobsAccess {
    FM_DspJobsAccess_DSP_READS = 1,
    FM_DspJobsAccess_DSP_WRITES = 2,
    FM_DspJobsAccess_DSP_READS_WRITES = 3,
};

/* A program as the build declared it for the firmware being built. The
 * component that links dsp-jobs declares the program; the build writes this
 * descriptor, and FM_DSP_PROGRAM(name) names it. */
struct FM_DspProgram {
    uint32_t format;                            /* 0: the build has no image of it for this firmware */
    int parameter_count;                        /* 32-bit parameters, never addresses */
    int input_count;
    const uint32_t *input_bytes;                /* the most bytes each input holds */
    int output_count;
    const uint32_t *output_bytes;               /* the most bytes each output holds */
    int region_count;
    const enum FM_DspJobsAccess *region_access; /* how the DSP uses each region */
    const void *image;                          /* read only by the provider that runs format */
};

#define FM_DSP_PROGRAM(name) (&FM_DspProgram_##name)

/* Copied into the DSP before the job starts. */
struct FM_DspJobsInput {
    const void *data;
    uint32_t bytes;
};

/* Copied out of the DSP after the job ends. */
struct FM_DspJobsOutput {
    void *data;
    uint32_t bytes;
};

/* Memory the DSP reaches while the job runs, at the caller's addresses. A
 * region the DSP writes lies in block: a session block memory lent for
 * device sharing and still holds. A region the DSP only reads may be stock
 * memory and leaves block empty; it is valid only while its owner lends it. */
struct FM_DspJobsRegion {
    void *storage;
    uint32_t bytes;
    enum FM_DspJobsAccess access;
    struct FM_MemoryBlock block;
};

/* Each list follows the program's declaration, in its order. */
struct FM_DspJob {
    const struct FM_DspProgram *program;
    const uint32_t *parameters;
    int parameter_count;
    const struct FM_DspJobsInput *inputs;
    int input_count;
    const struct FM_DspJobsOutput *outputs;
    int output_count;
    const struct FM_DspJobsRegion *regions;
    int region_count;
    uint32_t deadline_ms;                       /* 1 to FM_DspJobsState.longest_deadline_ms */
};

enum FM_DspJobsStatus {
    FM_DspJobsStatus_OK,                /* completed; outputs read */
    FM_DspJobsStatus_REFUSED,           /* detail: an FM_DspJobsRule; nothing touched */
    FM_DspJobsStatus_UNAVAILABLE,       /* detail: an FM_DspJobsReason; nothing touched but RAM reads */
    FM_DspJobsStatus_CONTEXT,           /* the caller may not block here; nothing touched */
    FM_DspJobsStatus_BUSY,              /* a stock DSP user holds the DSP: one poll of its lock */
    FM_DspJobsStatus_START_FAILED,      /* detail: the provider's stage and code; the DSP never ran */
    FM_DspJobsStatus_ENDED_WITH_ERROR,  /* completed and the end step reported an error; outputs read */
    FM_DspJobsStatus_TIMEOUT,           /* no completion by the deadline: outputs not read, every
                                           region the DSP writes withheld, the DSP lost */
    FM_DspJobsStatus_LOST,              /* completed and outputs read, but what the provider borrowed
                                           from stock could not be put back: the DSP lost */
};

enum FM_DspJobsRule {
    FM_DspJobsRule_JOB = 1,             /* no job, or no program */
    FM_DspJobsRule_PARAMETERS,          /* the count differs from the declaration, or none given */
    FM_DspJobsRule_INPUT,               /* index: missing, empty or over the declared bytes; -1 the count */
    FM_DspJobsRule_OUTPUT,              /* as INPUT */
    FM_DspJobsRule_REGION,              /* index: missing, empty, wrapping or with another access than
                                           declared; -1 the count, or more than FM_DSP_JOBS_MOST_REGIONS */
    FM_DspJobsRule_DEADLINE,            /* zero or over the longest */
    FM_DspJobsRule_ALIGNMENT,           /* start or size not a multiple of the region alignment */
    FM_DspJobsRule_OVERLAP,             /* index overlaps an earlier region */
    FM_DspJobsRule_WRITES,              /* the DSP may not write memory on this body */
    FM_DspJobsRule_MAPPING_UNKNOWN,     /* memory-map cannot read the mapping */
    FM_DspJobsRule_UNMAPPED,
    FM_DspJobsRule_DEVICE_MEMORY,       /* Device or Strongly-ordered, not Normal */
    FM_DspJobsRule_NOT_CONTIGUOUS,      /* not one physically contiguous run with one set of attributes */
    FM_DspJobsRule_NOT_READABLE,        /* a privileged read is not permitted */
    FM_DspJobsRule_NOT_WRITABLE,        /* the DSP writes it and a privileged write is not permitted */
    FM_DspJobsRule_ADDRESS,             /* the provider cannot give the DSP this mapping's address */
    FM_DspJobsRule_NOT_HELD,            /* the DSP writes it and it is not in a held device block */
};

enum FM_DspJobsReason {
    FM_DspJobsReason_NO_DSP = 1,        /* no provider runs DSP jobs on this body */
    FM_DspJobsReason_NO_IMAGE,          /* the build has no image of this program for this firmware */
    FM_DspJobsReason_STOCK_CHANGED,     /* what the provider borrows differs from stock's backup */
    FM_DspJobsReason_LOST,              /* an earlier job lost the DSP until power-off */
};

struct FM_DspJobsReport {
    enum FM_DspJobsStatus status;
    uint32_t detail;
    int index;                          /* REFUSED: the input, output or region the rule names; else -1 */
    uint32_t elapsed_ms;                /* from the start to the end, or to the deadline */
    int outputs_read;
    int regions_withheld;
};

struct FM_DspJobsState {
    uint32_t revision;
    bool available;                     /* a job of a program built for this firmware can run */
    bool lost;                          /* a job lost the DSP until power-off */
    bool dsp_writes_memory;             /* a region may be one the DSP writes */
    uint32_t longest_deadline_ms;
    uint32_t region_alignment;          /* a region's start and size are multiples of it */
};

/* Runs one job to its end and blocks the calling task until then, or until
 * the deadline. Tasks only: from an interrupt handler or a timer callback it
 * answers CONTEXT. A task that uses its completion signal for anything else
 * must not call it (the provider's header says which signal). report may be
 * 0; the status is also returned. */
enum FM_DspJobsStatus FM_DspJobs_run(const struct FM_DspJob *job, struct FM_DspJobsReport *report);

/* Any context. */
struct FM_DspJobsState FM_DspJobs_state(void);

/* DSP jobs were lost for the session. Emitted on the task whose job lost
 * them, after the provider settled the stock lock and cleared its job; a
 * subscriber's run answers UNAVAILABLE. */
FM_STATE_EVENT(FM_DspJobsChanged, FM_EVENT_TASK, "none; the DSP lock is settled", FM_EVENT_MAY_SCHEDULE, 0,
               FM_DspJobs_state);

#endif
