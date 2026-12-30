#ifndef FM_DSP_JOBS_XP4_H
#define FM_DSP_JOBS_XP4_H

/* X-Processor 4 (CEVA-XM4) program descriptor (format 1) and local layout.
 *
 * No stock firmware bytes live in a descriptor: each image names copy runs
 * from the body's verified donor row (program row 1) plus owned code runs,
 * protected by CRC32/IEEE of the donor row and of the composed slot image.
 *
 * Callers must be a uITRON task that does not use event flag bit 0x10 for
 * anything else while a job runs. The provider disarms its completion
 * callback and unregisters the IRQ before clearing bit 0x10 on every exit
 * path after starting a job.
 *
 * Post-hang lock policy (contract v2 §8, pending camera test H1):
 *   FM_DSP_JOBS_XP4_KEEP_LOCK_AFTER_HANG == 0 (Option A, provisional):
 *   gives the stock semaphore back after holding the core in reset and
 *   restoring the borrowed slot. */

#include <stdint.h>

#include "../../include/fm_dsp_jobs.h"

#define FM_DSP_JOBS_XP4_FORMAT 1u

/* XM4 local memory and borrowed program area layout (generation constants). */
#define FM_DSP_JOBS_XP4_MAILBOX_OFFSET 0x0040u
#define FM_DSP_JOBS_XP4_MAILBOX_BYTES  0x005Cu
#define FM_DSP_JOBS_XP4_MAILBOX_WORDS  (FM_DSP_JOBS_XP4_MAILBOX_BYTES / 4u)
#define FM_DSP_JOBS_XP4_INPUT_LOW      0x2700u
#define FM_DSP_JOBS_XP4_OUTPUT_LOW     0x0080u
#define FM_DSP_JOBS_XP4_LOCAL_END      0x8000u
#define FM_DSP_JOBS_XP4_MOST_BLOCKS    4
#define FM_DSP_JOBS_XP4_MOST_RUNS      16u

#define FM_DSP_JOBS_XP4_PREFIX_BYTES   0x0100u
#define FM_DSP_JOBS_XP4_DONOR_ROW      1u
#define FM_DSP_JOBS_XP4_DONOR_BYTES    0x1A80u
#define FM_DSP_JOBS_XP4_SLOT_BYTES     0x7C80u

/* Calling task event flag bit signaled by the completion interrupt. */
#define FM_DSP_JOBS_XP4_DONE_FLAG      0x10u

/* Provisional post-hang lock policy: Option A (give back) until H1 runs. */
#ifndef FM_DSP_JOBS_XP4_KEEP_LOCK_AFTER_HANG
#define FM_DSP_JOBS_XP4_KEEP_LOCK_AFTER_HANG 0
#endif

/* Start-failure stage codes in FM_DspJobsReport.detail >> 16. */
enum FM_DspJobsXp4StartStage {
    FM_DspJobsXp4StartStage_LOAD = 1,
    FM_DspJobsXp4StartStage_CACHE = 2,
    FM_DspJobsXp4StartStage_SUBMIT = 3,
    FM_DspJobsXp4StartStage_READY = 4,
};

struct FM_DspJobsXp4CopyRun {
    uint32_t slot_offset;   /* byte offset in the borrowed slot (4-aligned) */
    uint32_t donor_offset;  /* byte offset in donor row 1 (4-aligned) */
    uint32_t bytes;         /* length in bytes (4-aligned, > 0) */
};

struct FM_DspJobsXp4CodeRun {
    uint32_t slot_offset;   /* byte offset in the borrowed slot (4-aligned) */
    const uint8_t *bytes;   /* owned code segment bytes (no firmware bytes) */
    uint32_t length;        /* length in bytes (4-aligned, > 0) */
};

/* Build-declared XM4 program image (FM_DspProgram.format == FM_DSP_JOBS_XP4_FORMAT). */
struct FM_DspJobsXp4Image {
    uint32_t image_bytes;           /* DONOR_BYTES..SLOT_BYTES, multiple of 16 */
    uint32_t donor_crc32;           /* CRC32/IEEE of donor row 1 (DONOR_BYTES) */
    uint32_t composed_crc32;        /* CRC32/IEEE of composed [0, image_bytes) */
    uint8_t uses_dma;               /* nonzero if the kernel accesses regions */
    uint32_t mailbox_words[FM_DSP_JOBS_XP4_MAILBOX_WORDS]; /* template at local 0x40 */
    const uint8_t *parameter_slots; /* mailbox word index per declared parameter */
    const uint8_t *region_slots;    /* mailbox word index per declared region */
    const uint32_t *input_addrs;    /* DSP-local input offset (>= 0x2700) */
    const uint32_t *output_addrs;   /* DSP-local output offset (>= 0x80) */
    const struct FM_DspJobsXp4CopyRun *copy_runs;
    uint32_t copy_run_count;
    const struct FM_DspJobsXp4CodeRun *code_runs;
    uint32_t code_run_count;
};

#endif
