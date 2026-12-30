#include <assert.h>
#include <string.h>

#include "fake_hw.h"
#include "fm_caches.h"
#include "fm_dsp_jobs_xp4_hw.h"

uint32_t xp4_test_borrowed_program_row = 4u;
uint32_t xp4_test_stock_semaphore = 0x85u;
uint32_t xp4_test_completion_irq = 0x72u;
uint32_t xp4_test_program_backup_offset = FAKE_BACKUP_OFFSET;
uint32_t xp4_test_flag_wait_timeout_unit_us = 1000u;

struct FakeHw fake_hw;

static uint64_t fake_row_slot[3];
static uint64_t fake_row_donor[3];
static const uint32_t fake_irq_desc[4] = {0x91u, 0xC0u, 1u, 1u};

static void record(enum FakeOp op, uint32_t arg0, uint32_t arg1)
{
    if (fake_hw.trace_len < FAKE_TRACE_MAX) {
        fake_hw.trace[fake_hw.trace_len++] = (struct FakeTraceEntry){op, arg0, arg1};
    }
}

void FakeHw_clearTrace(void)
{
    fake_hw.trace_len = 0;
    fake_hw.touches = 0;
    fake_hw.sem_polls = 0;
    fake_hw.cache_all_calls = 0;
    fake_hw.cache_slot_calls = 0;
    fake_hw.idm_reads = 0;
    fake_hw.core_resets = 0;
    fake_hw.flag_clears = 0;
    fake_hw.irq_regs = 0;
    fake_hw.irq_unregs = 0;
}

void FakeHw_reset(void)
{
    uint32_t i;
    memset(&fake_hw, 0, sizeof fake_hw);
    for (i = 0; i < FM_DSP_JOBS_XP4_PREFIX_BYTES; ++i) {
        fake_hw.prefix[i] = fake_hw.prefix_backup[i] = (uint8_t)(0xA0u + i);
    }
    for (i = 0; i < FM_DSP_JOBS_XP4_DONOR_BYTES; ++i) {
        fake_hw.donor[i] = fake_hw.donor_backup[i] = (uint8_t)(0x31u * i + 7u);
    }
    for (i = 0; i < FM_DSP_JOBS_XP4_SLOT_BYTES; ++i) {
        fake_hw.slot[i] = fake_hw.slot_backup[i] = (uint8_t)(0x17u * i + 3u);
    }
    fake_hw.reg_ctrl = 0x10000u; /* ready bit set */
    fake_hw.task_id = 0x12u;
    fake_hw.job_ms = 3u;
    fake_row_slot[0] = FAKE_PREFIX_ADDR;
    fake_row_slot[1] = FAKE_SLOT_ADDR;
    fake_row_slot[2] = 0u;
    fake_row_donor[0] = FAKE_PREFIX_ADDR;
    fake_row_donor[1] = FAKE_DONOR_ADDR;
    fake_row_donor[2] = 0u;
}

int FakeHw_findOp(enum FakeOp op, int start)
{
    int i;
    for (i = start; i < fake_hw.trace_len; ++i) {
        if (fake_hw.trace[i].op == op) return i;
    }
    return -1;
}

int FakeHw_findOpArg(enum FakeOp op, uint32_t arg0, uint32_t arg1, int start)
{
    int i;
    for (i = start; i < fake_hw.trace_len; ++i) {
        if (fake_hw.trace[i].op == op && fake_hw.trace[i].arg0 == arg0 && fake_hw.trace[i].arg1 == arg1) return i;
    }
    return -1;
}

bool FakeHw_slotMatchesBackup(void)
{
    return memcmp(fake_hw.slot, fake_hw.slot_backup, FM_DSP_JOBS_XP4_SLOT_BYTES) == 0;
}

void xp4_hw_caches_clean_invalidate_both(void)
{
    ++fake_hw.cache_all_calls;
    ++fake_hw.touches;
    record(OP_CACHE_ALL, (uint32_t)FM_CACHES_CLEAN_INVALIDATE, 0u);
}

uint32_t xp4_hw_read32(uint32_t address)
{
    if (address == FM_DSP_JOBS_XP4_CTRL) return fake_hw.reg_ctrl;
    if (address == FM_DSP_JOBS_XP4_JOBPTR) return fake_hw.reg_jobptr;
    if (address == FM_DSP_JOBS_XP4_CCOCR) return fake_hw.ccocr_stuck ? 2u : fake_hw.reg_ccocr;
    if (address == FM_DSP_JOBS_XP4_AA10) return fake_hw.reg_aa10;
    if (address >= FM_DSP_JOBS_XP4_IDM_BASE &&
        address - FM_DSP_JOBS_XP4_IDM_BASE + 4u <= FM_DSP_JOBS_XP4_LOCAL_END) {
        uint32_t offset = address - FM_DSP_JOBS_XP4_IDM_BASE;
        uint32_t word;
        ++fake_hw.idm_reads;
        record(OP_IDM_READ, offset, 0u);
        memcpy(&word, fake_hw.idm + offset, 4u);
        return word;
    }
    assert(!"unexpected read32");
    return 0;
}

void xp4_hw_write32(uint32_t address, uint32_t value)
{
    ++fake_hw.touches;
    if (address == FM_DSP_JOBS_XP4_CTRL) {
        fake_hw.reg_ctrl = value;
        record(OP_REG_WRITE, address, value);
        if ((value & 1u) != 0u) {
            fake_hw.reg_ctrl |= 1u; /* running */
            if (fake_hw.on_go) fake_hw.on_go(&fake_hw);
        }
        return;
    }
    if (address == FM_DSP_JOBS_XP4_JOBPTR) {
        fake_hw.reg_jobptr = value;
        record(OP_REG_WRITE, address, value);
        return;
    }
    if (address == FM_DSP_JOBS_XP4_AA10) {
        fake_hw.reg_aa10 = value;
        record(OP_REG_WRITE, address, value);
        if ((value & 8u) != 0u && !fake_hw.stop_stuck) {
            fake_hw.reg_ctrl &= ~1u;
        }
        return;
    }
    if (address >= FM_DSP_JOBS_XP4_IDM_BASE &&
        address - FM_DSP_JOBS_XP4_IDM_BASE + 4u <= FM_DSP_JOBS_XP4_LOCAL_END) {
        uint32_t offset = address - FM_DSP_JOBS_XP4_IDM_BASE;
        record(OP_IDM_WRITE, offset, value);
        memcpy(fake_hw.idm + offset, &value, 4u);
        return;
    }
    assert(!"unexpected write32");
}

uint8_t xp4_hw_state_read8(uint32_t offset)
{
    assert(offset < sizeof fake_hw.drv_state);
    return fake_hw.drv_state[offset];
}

void xp4_hw_state_write8(uint32_t offset, uint8_t value)
{
    assert(offset < sizeof fake_hw.drv_state);
    ++fake_hw.touches;
    fake_hw.drv_state[offset] = value;
    record(OP_STATE_SET, offset, value);
}

uint32_t xp4_hw_state_read32(uint32_t offset)
{
    uint32_t v;
    assert(offset + 4u <= sizeof fake_hw.drv_state);
    memcpy(&v, fake_hw.drv_state + offset, 4u);
    return v;
}

void xp4_hw_state_write32(uint32_t offset, uint32_t value)
{
    assert(offset + 4u <= sizeof fake_hw.drv_state);
    ++fake_hw.touches;
    memcpy(fake_hw.drv_state + offset, &value, 4u);
    record(OP_STATE_SET, offset, value);
}

void *xp4_hw_ram_ptr(uint32_t address, uint32_t bytes)
{
    if (address == FAKE_PREFIX_ADDR && bytes <= FM_DSP_JOBS_XP4_PREFIX_BYTES) return fake_hw.prefix;
    if (address == FAKE_PREFIX_ADDR + FAKE_BACKUP_OFFSET && bytes <= FM_DSP_JOBS_XP4_PREFIX_BYTES)
        return fake_hw.prefix_backup;
    if (address == FAKE_DONOR_ADDR && bytes <= FM_DSP_JOBS_XP4_DONOR_BYTES) return fake_hw.donor;
    if (address == FAKE_DONOR_ADDR + FAKE_BACKUP_OFFSET && bytes <= FM_DSP_JOBS_XP4_DONOR_BYTES)
        return fake_hw.donor_backup;
    if (address == FAKE_SLOT_ADDR && bytes <= FM_DSP_JOBS_XP4_SLOT_BYTES) return fake_hw.slot;
    if (address == FAKE_SLOT_ADDR + FAKE_BACKUP_OFFSET && bytes <= FM_DSP_JOBS_XP4_SLOT_BYTES)
        return fake_hw.slot_backup;
    return 0;
}

void xp4_hw_dsb(void) {}

uint32_t xp4_hw_millis(void)
{
    return fake_hw.now_ms++;
}

uint32_t xp4_hw_task_id(void)
{
    return fake_hw.task_id;
}

int32_t xp4_hw_sem_take(uint32_t sem, uint32_t timeout)
{
    assert(sem == xp4_test_stock_semaphore && timeout == 0u);
    ++fake_hw.sem_polls;
    record(OP_SEM_TAKE, sem, timeout);
    if (fake_hw.sem_held) return -50;
    fake_hw.sem_held = true;
    return 0;
}

int32_t xp4_hw_sem_give(uint32_t sem)
{
    assert(sem == xp4_test_stock_semaphore);
    ++fake_hw.touches;
    fake_hw.sem_held = false;
    record(OP_SEM_GIVE, sem, 0u);
    return 0;
}

int32_t xp4_hw_flag_clear(uint32_t keep_mask)
{
    ++fake_hw.touches;
    ++fake_hw.flag_clears;
    fake_hw.task_flags &= keep_mask;
    record(OP_FLAG_CLR, keep_mask, fake_hw.task_flags);
    return 0;
}

int32_t xp4_hw_flag_set(uint32_t task_id, uint32_t bits)
{
    assert(task_id == fake_hw.task_id);
    fake_hw.task_flags |= bits;
    return 0;
}

int32_t xp4_hw_flag_wait(uint32_t mask, uint32_t *out, uint32_t timeout)
{
    assert(mask == FM_DSP_JOBS_XP4_DONE_FLAG);
    fake_hw.last_wait_timeout = timeout;
    record(OP_FLAG_WAIT, mask, timeout);
    if (fake_hw.timeout_job) {
        fake_hw.now_ms += timeout;
        if (fake_hw.late_completion && fake_hw.irq_registered && fake_hw.irq_handler) {
            fake_hw.irq_handler();
        }
        if (out) *out = 0;
        return -50;
    }
    fake_hw.now_ms += fake_hw.job_ms;
    if (fake_hw.irq_registered && fake_hw.irq_handler) {
        fake_hw.reg_ctrl &= ~1u;
        fake_hw.irq_handler();
    }
    if ((fake_hw.task_flags & mask) == 0u) return -50;
    if (out) *out = fake_hw.task_flags;
    /* Simulate TA_CLR intentionally NOT clearing, so disarm_and_clear is tested! */
    return 0;
}

const void *xp4_hw_irq_descriptor(uint32_t index)
{
    assert(index == xp4_test_completion_irq);
    return fake_irq_desc;
}

int32_t xp4_hw_irq_register(const void *desc, void (*handler)(void), uint32_t *handle_out)
{
    assert(desc == fake_irq_desc && handler && handle_out);
    ++fake_hw.touches;
    ++fake_hw.irq_regs;
    record(OP_IRQ_REG, 0u, 0u);
    if (fake_hw.fail_irq_reg) return fake_hw.fail_irq_reg;
    fake_hw.irq_registered = true;
    fake_hw.irq_handler = handler;
    fake_hw.irq_handle = 0x55u;
    *handle_out = fake_hw.irq_handle;
    return 0;
}

int32_t xp4_hw_irq_unregister(uint32_t handle)
{
    assert(handle == fake_hw.irq_handle);
    ++fake_hw.touches;
    ++fake_hw.irq_unregs;
    fake_hw.irq_registered = false;
    fake_hw.irq_handler = 0;
    record(OP_IRQ_UNREG, handle, 0u);
    return 0;
}

int32_t xp4_hw_power_domain_request(uint32_t index, uint32_t request)
{
    ++fake_hw.touches;
    record(OP_PD_REQ, index, request);
    if (request == FM_DSP_JOBS_XP4_PD_LOAD_0 && fake_hw.fail_load_pd) return fake_hw.fail_load_pd;
    if (request == FM_DSP_JOBS_XP4_PD_END_0 && fake_hw.fail_end_pd) return fake_hw.fail_end_pd;
    return 0;
}

void xp4_hw_ctrl_aa20_set_upper(void) { ++fake_hw.touches; record(OP_AA20_HIGH, 0u, 0u); }
void xp4_hw_core_bit0_write(uint32_t v) { ++fake_hw.touches; record(OP_BIT0, v, 0u); }
void xp4_hw_core_hold_write(uint32_t v) { ++fake_hw.touches; record(OP_HOLD, v, 0u); }
void xp4_hw_core_reset_assert(void)
{
    ++fake_hw.touches;
    ++fake_hw.core_resets;
    fake_hw.reg_aa10 |= 2u;
    record(OP_CORE_RESET, 0u, 0u);
}
void xp4_hw_gate_bit5_write(uint32_t v) { ++fake_hw.touches; record(OP_GATE5, v, 0u); }
void xp4_hw_gate_bit4_write(uint32_t v) { ++fake_hw.touches; record(OP_GATE4, v, 0u); }
void xp4_hw_gate_bit3_write(uint32_t v) { ++fake_hw.touches; record(OP_GATE3, v, 0u); }
void xp4_hw_gate_bit6_write(uint32_t v) { ++fake_hw.touches; record(OP_GATE6, v, 0u); }
void xp4_hw_gate_bits01_write(uint32_t v) { ++fake_hw.touches; record(OP_GATE01, v, 0u); }
void xp4_hw_reset_pulse_bit5_write(uint32_t v) { ++fake_hw.touches; record(OP_PULSE5, v, 0u); }

const uint64_t *xp4_hw_program_row(uint32_t row)
{
    if (row == xp4_test_borrowed_program_row) return fake_row_slot;
    if (row == FM_DSP_JOBS_XP4_DONOR_ROW) return fake_row_donor;
    return 0;
}

int32_t xp4_hw_program_row_load(const uint64_t *row)
{
    assert(row == fake_row_slot);
    ++fake_hw.touches;
    record(OP_PROG_LOAD, (uint32_t)row[1], 0u);
    return 0;
}

int32_t xp4_hw_config_write(uint32_t a, uint32_t b, uint32_t c)
{
    ++fake_hw.touches;
    fake_hw.last_cfg[0] = a;
    fake_hw.last_cfg[1] = b;
    fake_hw.last_cfg[2] = c;
    record(OP_CONFIG, a, (b << 8) | c);
    return 0;
}

int32_t xp4_hw_bank_select(uint32_t a, uint32_t b)
{
    ++fake_hw.touches;
    record(OP_BANK, a, b);
    return 0;
}

uint32_t xp4_hw_mailbox_write(const void *src, uint32_t len)
{
    assert(len == FM_DSP_JOBS_XP4_MAILBOX_BYTES);
    ++fake_hw.touches;
    fake_hw.last_mailbox_len = len;
    memcpy(fake_hw.last_mailbox, src, len);
    record(OP_MAILBOX, len, 0u);
    return FM_DSP_JOBS_XP4_MAILBOX_OFFSET;
}

void xp4_hw_cb_store(void (*cb)(void))
{
    ++fake_hw.touches;
    fake_hw.cb_slot = cb;
    record(OP_CB_SET, cb != 0, 0u);
}

void (*xp4_hw_cb_load(void))(void)
{
    return fake_hw.cb_slot;
}

void xp4_hw_caches_clean_invalidate_slot(void *slot, uint32_t bytes)
{
    assert(slot == fake_hw.slot && bytes == FM_DSP_JOBS_XP4_SLOT_BYTES);
    ++fake_hw.cache_slot_calls;
    record(OP_CACHE_SLOT, bytes, 0u);
    if (fake_hw.corrupt_restore_always && fake_hw.flag_clears > 0) {
        fake_hw.slot[0] ^= 0xFFu;
    } else if (fake_hw.corrupt_restore_once && !fake_hw.restore_corrupted_once && fake_hw.flag_clears > 0) {
        fake_hw.restore_corrupted_once = true;
        fake_hw.slot[0] ^= 0xFFu;
    }
}
