#ifndef FM_DSP_JOBS_HOST_H
#define FM_DSP_JOBS_HOST_H

/* A modeled DSP for contract tests. A program is a C reference that runs
 * over the DSP's local memory and over modeled physical memory, which it
 * reaches at its regions' DSP addresses. The model has what a provider must
 * handle: a stock lock, a stock program slot borrowed and put back from its
 * backup, a completion callback that sets the calling task's completion
 * signal, and the faults it must survive. */

#include <stdbool.h>
#include <stdint.h>

#include "../../include/fm_dsp_jobs.h"

#define FM_DSP_JOBS_HOST_FORMAT 0x54534f48u     /* "HOST": an FM_DspJobsHostImage */
#define FM_DSP_JOBS_HOST_MOST_BLOCKS 4          /* inputs, and outputs, of one program */
#define FM_DSP_JOBS_HOST_LOCAL_BYTES 4096u      /* the DSP's local memory */

enum FM_DspJobsHostEnd {
    FM_DspJobsHostEnd_COMPLETE,     /* the completion arrives and the end step succeeds */
    FM_DspJobsHostEnd_ERROR,        /* the completion arrives and the end step reports an error */
    FM_DspJobsHostEnd_NEVER,        /* the program never ends */
};

/* What a program sees while it runs. */
struct FM_DspJobsHostCore {
    const uint32_t *parameters;
    int parameter_count;
    const uint8_t *inputs[FM_DSP_JOBS_HOST_MOST_BLOCKS];    /* in local memory */
    uint8_t *outputs[FM_DSP_JOBS_HOST_MOST_BLOCKS];         /* in local memory */
    const uint64_t *regions;                                /* each region's DSP address */
    int region_count;
    uint32_t elapsed_ms;            /* how long it runs: past the deadline it has not completed */
    bool late_completion;           /* NEVER: a completion still arrives as the provider stops waiting */
};

typedef enum FM_DspJobsHostEnd (*FM_DspJobsHostKernel)(struct FM_DspJobsHostCore *core);

/* The image of a program in FM_DSP_JOBS_HOST_FORMAT. */
struct FM_DspJobsHostImage {
    FM_DspJobsHostKernel kernel;
};

/* The body the provider runs on. */
struct FM_DspJobsHostBody {
    bool available;
    bool dsp_writes_memory;
    bool cleans_caches_at_start;
    bool may_block;
    bool identity_only;             /* the DSP reaches a region only at its own address */
    uint32_t longest_deadline_ms;
    uint32_t region_alignment;
    uint8_t *physical;              /* the physical memory the DSP's transfers reach */
    uint64_t physical_base;
    uint32_t physical_bytes;
};

/* What goes wrong on the next jobs. */
struct FM_DspJobsHostFaults {
    bool stock_changed;             /* the slot differs from stock's backup */
    bool lock_held;                 /* a stock DSP user holds the lock */
    bool start_fails;               /* the load fails before the DSP starts */
    bool restore_fails;             /* neither copy puts the slot back */
    bool keeps_lock_after_hang;     /* the hang path keeps the stock lock instead of giving it back */
};

/* What the provider did since power-on, and the modeled hardware now. */
struct FM_DspJobsHostTrace {
    unsigned int ram_reads;         /* comparisons of the slot with its backup */
    unsigned int lock_polls;
    unsigned int touches;           /* lock takes, slot writes, core starts and stops */
    unsigned int jobs;              /* programs started */
    bool lock_taken;                /* the provider holds the stock lock */
    bool slot_is_stock;             /* the slot equals stock's backup */
    bool core_idle;                 /* the driver is idle and the core stopped */
    bool completion_armed;          /* the completion callback is registered */
    bool completion_signal;         /* the calling task's completion signal is set */
    bool lost;                      /* the provider's own latch */
};

/* Powers the model on: stock's program in the slot, no latch, an empty trace. */
void FM_DspJobsHost_powerOn(const struct FM_DspJobsHostBody *body);
void FM_DspJobsHost_setFaults(const struct FM_DspJobsHostFaults *faults);
struct FM_DspJobsHostTrace FM_DspJobsHost_trace(void);
/* For programs: bytes of physical memory at a DSP address, or 0 outside it. */
uint8_t *FM_DspJobsHost_memory(uint64_t address, uint32_t bytes);

#endif
