#ifndef DSP_JOBS_XP4_FAKE_HW_H
#define DSP_JOBS_XP4_FAKE_HW_H

#include <stdbool.h>
#include <stdint.h>

#include "fm_dsp_jobs_xp4.h"

/* Synthetic 32-bit DSP program-area addresses (mapped into host buffers). */
#define FAKE_PREFIX_ADDR   0x014B1400u
#define FAKE_DONOR_ADDR    0x014B4A80u
#define FAKE_SLOT_ADDR     0x014BA700u
#define FAKE_BACKUP_OFFSET 0x00E2E1C0u

enum FakeOp {
    OP_AA20_HIGH = 1,
    OP_BIT0,
    OP_HOLD,
    OP_CORE_RESET,
    OP_GATE5,
    OP_GATE4,
    OP_GATE3,
    OP_GATE6,
    OP_GATE01,
    OP_PULSE5,
    OP_PD_REQ,
    OP_PROG_LOAD,
    OP_CONFIG,
    OP_BANK,
    OP_MAILBOX,
    OP_REG_WRITE,
    OP_CACHE_ALL,
    OP_CACHE_SLOT,
    OP_IRQ_REG,
    OP_IRQ_UNREG,
    OP_FLAG_CLR,
    OP_FLAG_WAIT,
    OP_SEM_TAKE,
    OP_SEM_GIVE,
    OP_IDM_WRITE,
    OP_IDM_READ,
    OP_STATE_SET,
    OP_CB_SET,
};

struct FakeTraceEntry {
    enum FakeOp op;
    uint32_t arg0;
    uint32_t arg1;
};

#define FAKE_TRACE_MAX 4096

struct FakeHw {
    /* Buffers backing prefix, donor, slot and their backups. */
    uint8_t prefix[FM_DSP_JOBS_XP4_PREFIX_BYTES];
    uint8_t prefix_backup[FM_DSP_JOBS_XP4_PREFIX_BYTES];
    uint8_t donor[FM_DSP_JOBS_XP4_DONOR_BYTES];
    uint8_t donor_backup[FM_DSP_JOBS_XP4_DONOR_BYTES];
    uint8_t slot[FM_DSP_JOBS_XP4_SLOT_BYTES];
    uint8_t slot_backup[FM_DSP_JOBS_XP4_SLOT_BYTES];

    /* Fake DSP local memory (IDM, 32 KiB) and registers. */
    uint8_t idm[FM_DSP_JOBS_XP4_LOCAL_END];
    uint32_t reg_ctrl;
    uint32_t reg_jobptr;
    uint32_t reg_ccocr;
    uint32_t reg_aa10;
    uint8_t drv_state[0x20];
    void (*cb_slot)(void);
    void (*irq_handler)(void);
    uint32_t irq_handle;

    /* OS state. */
    uint32_t task_id;
    uint32_t task_flags;
    bool sem_held;
    bool irq_registered;
    uint32_t now_ms;
    uint32_t last_wait_timeout;
    uint32_t last_mailbox[FM_DSP_JOBS_XP4_MAILBOX_WORDS];
    uint32_t last_mailbox_len;
    uint32_t last_cfg[3];

    /* Fault injection. */
    int32_t fail_load_pd;
    int32_t fail_end_pd;
    int32_t fail_irq_reg;
    bool ccocr_stuck;
    bool ready_stuck;
    bool stop_stuck;
    bool timeout_job;
    bool late_completion;
    bool corrupt_restore_once;
    bool corrupt_restore_always;
    bool restore_corrupted_once;
    uint32_t job_ms;
    void (*on_go)(struct FakeHw *hw);

    /* Counters & ordered trace. */
    uint32_t touches;
    uint32_t sem_polls;
    uint32_t cache_all_calls;
    uint32_t cache_slot_calls;
    uint32_t idm_reads;
    uint32_t core_resets;
    uint32_t flag_clears;
    uint32_t irq_regs;
    uint32_t irq_unregs;
    struct FakeTraceEntry trace[FAKE_TRACE_MAX];
    int trace_len;
};

extern struct FakeHw fake_hw;

void FakeHw_reset(void);
void FakeHw_clearTrace(void);
int FakeHw_findOp(enum FakeOp op, int start);
int FakeHw_findOpArg(enum FakeOp op, uint32_t arg0, uint32_t arg1, int start);
bool FakeHw_slotMatchesBackup(void);

#endif
