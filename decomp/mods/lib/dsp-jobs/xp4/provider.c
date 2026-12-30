/* dsp-jobs/xp4: runs one bounded CEVA-XM4 program in a borrowed stock program
 * row under the stock DSP semaphore, following the stock driver's register
 * sequence (load, submit with stock's both-core clean+invalidate, completion IRQ, END1,
 * END2) with bounded register polls through timer-clock.
 *
 * Every refusal, UNAVAILABLE (latch / stock mismatch / donor CRC) and CONTEXT
 * check happens before any DSP register access, slot write or lock poll.
 * After the job takes the lock, every exit path disarms the completion
 * callback and unregisters the IRQ before clearing calling-task flag bit 0x10.
 *
 * No firmware addresses appear in this file: stock routines bind by symbol
 * name, per-body values come from target_fields, and the four host-interface
 * MMIO addresses are SoC-level XP4 constants in fm_dsp_jobs_xp4_hw.h. */
#include <limits.h>
#include <stdint.h>
#include <string.h>

#include "fm_caches.h"
#include "fm_event.h"
#include "fm_memory.h"
#include "x70_checksum.h"
#include "fm_dsp_jobs_xp4.h"
#include "fm_dsp_jobs_xp4_hw.h"
#include "../include/target/fm_dsp_jobs_provider.h"

#ifndef FM_DSP_JOBS_XP4_HOST_TEST
#include "dsp_jobs_xp4_target.generated.h"
#include "x70_timer_clock.h"

#define XP4_BORROWED_PROGRAM_ROW      DSP_JOBS_XP4_DSP_BORROWED_PROGRAM_ROW
#define XP4_STOCK_SEMAPHORE           DSP_JOBS_XP4_DSP_STOCK_SEMAPHORE
#define XP4_COMPLETION_IRQ            DSP_JOBS_XP4_DSP_COMPLETION_IRQ
#define XP4_PROGRAM_BACKUP_OFFSET     DSP_JOBS_XP4_DSP_PROGRAM_BACKUP_OFFSET
#define XP4_FLAG_WAIT_TIMEOUT_UNIT_US DSP_JOBS_XP4_FLAG_WAIT_TIMEOUT_UNIT_US

/* Stock firmware symbols bound through the target's stock package. */
extern uint8_t dsp_driver_state[];
extern uint32_t dispatch_current_task(void);
extern int32_t graphics_semaphore_take(uint32_t id, uint32_t timeout);
extern int32_t graphics_semaphore_give(uint32_t id);
extern int32_t rtos_flag_clear(uint32_t keep_mask);
extern int32_t rtos_flag_set(uint32_t task_id, uint32_t bits);
extern int32_t rtos_flag_wait(uint32_t mask, uint32_t *out, uint32_t timeout);

extern const void *irq_descriptor(uint32_t index);
extern int32_t irq_handler_register(const void *desc, void (*handler)(void), uint32_t *handle_out);
extern int32_t irq_handler_unregister(uint32_t handle);
extern int32_t power_domain_request(uint32_t index, uint32_t request);

extern void dsp_ctrl_aa20_set_upper(void);
extern void dsp_core_bit0_write(uint32_t v);
extern void dsp_core_hold_write(uint32_t v);
extern void dsp_core_reset_assert(void);
extern void dsp_gate_bit5_write(uint32_t v);
extern void dsp_gate_bit4_write(uint32_t v);
extern void dsp_gate_bit3_write(uint32_t v);
extern void dsp_gate_bit6_write(uint32_t v);
extern void dsp_gate_bits01_write(uint32_t v);
extern void dsp_reset_pulse_bit5_write(uint32_t v);
extern const uint64_t *dsp_program_row(uint32_t row);
extern void xpp_dcache_clean_invalidate_both(void);
extern int32_t dsp_program_row_load(const uint64_t *row);
extern int32_t dsp_config_write(uint32_t a, uint32_t b, uint32_t c);
extern int32_t dsp_bank_select(uint32_t a, uint32_t b);
extern uint32_t dsp_mailbox_write(const void *src, uint32_t len);

static inline uint32_t xp4_hw_read32(uint32_t address)
{
    return *(const volatile uint32_t *)(uintptr_t)address;
}

static inline void xp4_hw_write32(uint32_t address, uint32_t value)
{
    *(volatile uint32_t *)(uintptr_t)address = value;
}

static inline uint8_t xp4_hw_state_read8(uint32_t offset)
{
    return *(const volatile uint8_t *)(dsp_driver_state + offset);
}

static inline void xp4_hw_state_write8(uint32_t offset, uint8_t value)
{
    *(volatile uint8_t *)(dsp_driver_state + offset) = value;
}

static inline uint32_t xp4_hw_state_read32(uint32_t offset)
{
    return *(const volatile uint32_t *)(dsp_driver_state + offset);
}

static inline void xp4_hw_state_write32(uint32_t offset, uint32_t value)
{
    *(volatile uint32_t *)(dsp_driver_state + offset) = value;
}

static inline void *xp4_hw_ram_ptr(uint32_t address, uint32_t bytes)
{
    (void)bytes;
    return (void *)(uintptr_t)address;
}

static inline void xp4_hw_dsb(void)
{
    __asm__ volatile("dsb" ::: "memory");
}

static inline uint32_t xp4_hw_millis(void)
{
    return FM_TimerClock_milliseconds();
}

static inline uint32_t xp4_hw_task_id(void) { return dispatch_current_task(); }
static inline int32_t xp4_hw_sem_take(uint32_t sem, uint32_t timeout) { return graphics_semaphore_take(sem, timeout); }
static inline int32_t xp4_hw_sem_give(uint32_t sem) { return graphics_semaphore_give(sem); }
static inline int32_t xp4_hw_flag_clear(uint32_t keep_mask) { return rtos_flag_clear(keep_mask); }
static inline int32_t xp4_hw_flag_set(uint32_t task_id, uint32_t bits) { return rtos_flag_set(task_id, bits); }
static inline int32_t xp4_hw_flag_wait(uint32_t mask, uint32_t *out, uint32_t timeout)
{
    return rtos_flag_wait(mask, out, timeout);
}

static inline const void *xp4_hw_irq_descriptor(uint32_t index) { return irq_descriptor(index); }
static inline int32_t xp4_hw_irq_register(const void *desc, void (*handler)(void), uint32_t *handle_out)
{
    return irq_handler_register(desc, handler, handle_out);
}
static inline int32_t xp4_hw_irq_unregister(uint32_t handle) { return irq_handler_unregister(handle); }
static inline int32_t xp4_hw_power_domain_request(uint32_t index, uint32_t request)
{
    return power_domain_request(index, request);
}

static inline void xp4_hw_ctrl_aa20_set_upper(void) { dsp_ctrl_aa20_set_upper(); }
static inline void xp4_hw_core_bit0_write(uint32_t v) { dsp_core_bit0_write(v); }
static inline void xp4_hw_core_hold_write(uint32_t v) { dsp_core_hold_write(v); }
static inline void xp4_hw_core_reset_assert(void) { dsp_core_reset_assert(); }
static inline void xp4_hw_gate_bit5_write(uint32_t v) { dsp_gate_bit5_write(v); }
static inline void xp4_hw_gate_bit4_write(uint32_t v) { dsp_gate_bit4_write(v); }
static inline void xp4_hw_gate_bit3_write(uint32_t v) { dsp_gate_bit3_write(v); }
static inline void xp4_hw_gate_bit6_write(uint32_t v) { dsp_gate_bit6_write(v); }
static inline void xp4_hw_gate_bits01_write(uint32_t v) { dsp_gate_bits01_write(v); }
static inline void xp4_hw_reset_pulse_bit5_write(uint32_t v) { dsp_reset_pulse_bit5_write(v); }
static inline const uint64_t *xp4_hw_program_row(uint32_t row) { return dsp_program_row(row); }
static inline int32_t xp4_hw_program_row_load(const uint64_t *row) { return dsp_program_row_load(row); }
static inline int32_t xp4_hw_config_write(uint32_t a, uint32_t b, uint32_t c) { return dsp_config_write(a, b, c); }
static inline int32_t xp4_hw_bank_select(uint32_t a, uint32_t b) { return dsp_bank_select(a, b); }
static inline uint32_t xp4_hw_mailbox_write(const void *src, uint32_t len) { return dsp_mailbox_write(src, len); }

static inline void xp4_hw_cb_store(void (*cb)(void))
{
    xp4_hw_state_write32(FM_DSP_JOBS_XP4_STATE_CB_OFF, (uint32_t)(uintptr_t)cb);
}

static inline void (*xp4_hw_cb_load(void))(void)
{
    return (void (*)(void))(uintptr_t)xp4_hw_state_read32(FM_DSP_JOBS_XP4_STATE_CB_OFF);
}

static inline void xp4_hw_caches_clean_invalidate_slot(void *slot, uint32_t bytes)
{
    FM_Caches_transfer(slot, bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
}

/* Stock submit's own both-core clean+invalidate (whole-cache-allowlist.json). */
static inline void xp4_hw_caches_clean_invalidate_both(void)
{
    xpp_dcache_clean_invalidate_both();
}
#endif

/* Bounded register poll limits (stock loops forever). */
#define POLL_CAP_READY 10000000u
#define POLL_CAP_STOP  10000000u
#define POLL_CAP_CACHE 10000000u
#define POLL_MS_READY  100u
#define POLL_MS_STOP   50u
#define POLL_MS_CACHE  100u

/* Cortex-A7 data-cache line size. */
#define XP4_REGION_ALIGNMENT 64u

/* Internal driver outcomes. */
enum {
    D_OK = 0,
    D_STATE = 1,
    D_POWER = 2,
    D_PROG = 3,
    D_IRQ = 4,
    D_READY = 5,
    D_CACHE = 6,
};

/* Session latch and active-job state (zero allocations). */
static volatile uint32_t g_dead;
static volatile uint32_t g_task;
static uint32_t g_held;
static uint32_t g_irq_armed;
static uint32_t g_detail;

static int ready_clear_go(void)
{
    return (xp4_hw_read32(FM_DSP_JOBS_XP4_CTRL) & 1u) == 0u;
}

static int cache_idle(void)
{
    return (xp4_hw_read32(FM_DSP_JOBS_XP4_CCOCR) & 2u) == 0u;
}

static int poll_until(int (*pred)(void), uint32_t max_ms, uint32_t cap)
{
    uint32_t start = xp4_hw_millis();
    uint32_t n = 0;
    for (;;) {
        if (pred()) return 1;
        if (++n >= cap || (uint32_t)(xp4_hw_millis() - start) >= max_ms) return 0;
    }
}

/* Stock stop helper with bounded poll: AA10 bit 3 set, wait go bit 0 clear, bit 3 clear. */
static int stop_poll(uint32_t *cleared)
{
    uint32_t v = xp4_hw_read32(FM_DSP_JOBS_XP4_AA10);
    int ok;
    xp4_hw_write32(FM_DSP_JOBS_XP4_AA10, v | 8u);
    ok = poll_until(ready_clear_go, POLL_MS_STOP, POLL_CAP_STOP);
    xp4_hw_write32(FM_DSP_JOBS_XP4_AA10, v & ~8u);
    if (cleared) *cleared = (uint32_t)ok;
    return ok;
}

/* Completion callback run from the DSP completion interrupt handler. */
static void job_callback(void)
{
    uint32_t t = g_task;
    if (t) (void)xp4_hw_flag_set(t, FM_DSP_JOBS_XP4_DONE_FLAG);
}

/* Completion interrupt handler matching stock's register order. */
static void job_irq(void)
{
    void (*cb)(void);
    (void)stop_poll(0);
    xp4_hw_gate_bit3_write(1u);
    xp4_hw_gate_bit3_write(0u);
    cb = xp4_hw_cb_load();
    xp4_hw_cb_store(0);
    xp4_hw_state_write8(FM_DSP_JOBS_XP4_STATE_BYTE_OFF, FM_DSP_JOBS_XP4_DRV_DONE);
    if (cb) cb();
}

/* Stock END1 / cancel: clear callback, stop, pulse gate bit 3, unregister IRQ, state 3. */
static int32_t drv_cancel(uint32_t *cleared)
{
    uint8_t st = xp4_hw_state_read8(FM_DSP_JOBS_XP4_STATE_BYTE_OFF);
    int32_t r;
    if ((uint8_t)(st - 1u) >= 3u) return D_STATE;
    xp4_hw_cb_store(0);
    (void)stop_poll(cleared);
    xp4_hw_gate_bit3_write(1u);
    xp4_hw_gate_bit3_write(0u);
    r = xp4_hw_irq_unregister(xp4_hw_state_read32(FM_DSP_JOBS_XP4_STATE_HANDLE_OFF));
    g_irq_armed = 0;
    xp4_hw_state_write8(FM_DSP_JOBS_XP4_STATE_BYTE_OFF, FM_DSP_JOBS_XP4_DRV_LOADED);
    return r;
}

/* Disarm callback and IRQ first, then clear calling-task flag bit 0x10.
 * In the opposite order an in-flight completion between clear and disarm
 * would survive and release a stock wait that accepts bit 0x10. */
static void disarm_and_clear(uint32_t *go_cleared)
{
    g_task = 0;
    xp4_hw_dsb();
    xp4_hw_cb_store(0);
    if (g_irq_armed) {
        (void)drv_cancel(go_cleared);
    }
    xp4_hw_dsb();
    (void)xp4_hw_flag_clear(~FM_DSP_JOBS_XP4_DONE_FLAG);
}

static void release_lock(void)
{
    if (g_held) {
        (void)xp4_hw_sem_give(XP4_STOCK_SEMAPHORE);
        g_held = 0;
    }
}

/* Stock END2: restore gates, power domains down, state 0, release lock. */
static int32_t drv_end2(void)
{
    int32_t p1, p2, r = D_OK;
    if (xp4_hw_state_read8(FM_DSP_JOBS_XP4_STATE_BYTE_OFF) != FM_DSP_JOBS_XP4_DRV_LOADED) {
        r = D_STATE;
    } else {
        xp4_hw_gate_bit5_write(1u);
        xp4_hw_gate_bit4_write(1u);
        xp4_hw_gate_bit3_write(1u);
        xp4_hw_gate_bit6_write(1u);
        xp4_hw_gate_bits01_write(1u);
        p1 = xp4_hw_power_domain_request(0u, FM_DSP_JOBS_XP4_PD_END_0);
        p2 = xp4_hw_power_domain_request(0u, FM_DSP_JOBS_XP4_PD_END_1);
        if (p1 | p2) {
            g_detail = (uint32_t)(p1 | p2);
            r = D_POWER;
        }
    }
    xp4_hw_state_write8(FM_DSP_JOBS_XP4_STATE_BYTE_OFF, FM_DSP_JOBS_XP4_DRV_IDLE);
    release_lock();
    return r;
}

/* Stock load sequence for the borrowed program row. On D_POWER / D_PROG the
 * driver state is 0 and the caller releases the lock; on D_CACHE state is 3
 * with the core held in reset and the caller runs drv_end2(). */
static int32_t drv_load(const uint64_t *row)
{
    int32_t p1, p2, r;
    uint32_t v;
    int ok;

    xp4_hw_state_write32(FM_DSP_JOBS_XP4_STATE_LOCKRES_OFF, 0u);
    xp4_hw_state_write8(FM_DSP_JOBS_XP4_STATE_BYTE_OFF, FM_DSP_JOBS_XP4_DRV_IDLE);
    xp4_hw_ctrl_aa20_set_upper();
    xp4_hw_core_bit0_write(1u);
    xp4_hw_core_hold_write(1u);
    xp4_hw_core_reset_assert();
    xp4_hw_gate_bit5_write(1u);
    xp4_hw_gate_bit4_write(1u);
    xp4_hw_gate_bit3_write(1u);
    xp4_hw_gate_bit6_write(1u);
    xp4_hw_gate_bits01_write(1u);
    xp4_hw_reset_pulse_bit5_write(1u);
    xp4_hw_reset_pulse_bit5_write(0u);
    p1 = xp4_hw_power_domain_request(0u, FM_DSP_JOBS_XP4_PD_LOAD_0);
    p2 = xp4_hw_power_domain_request(0u, FM_DSP_JOBS_XP4_PD_LOAD_1);
    xp4_hw_gate_bit5_write(0u);
    xp4_hw_gate_bit4_write(0u);
    xp4_hw_gate_bit6_write(0u);
    xp4_hw_gate_bits01_write(0u);
    if (p1 | p2) {
        g_detail = (uint32_t)(p1 | p2);
        return D_POWER;
    }
    r = xp4_hw_program_row_load(row);
    if (r) {
        g_detail = (uint32_t)r;
        return D_PROG;
    }
    (void)xp4_hw_config_write(FM_DSP_JOBS_XP4_CFG_A, FM_DSP_JOBS_XP4_CFG_B, FM_DSP_JOBS_XP4_CFG_C);
    xp4_hw_core_hold_write(0u);
    v = xp4_hw_read32(FM_DSP_JOBS_XP4_AA10);
    ok = poll_until(cache_idle, POLL_MS_CACHE, POLL_CAP_CACHE);
    if (ok) xp4_hw_write32(FM_DSP_JOBS_XP4_AA10, v & ~2u);
    xp4_hw_gate_bit3_write(0u);
    xp4_hw_core_bit0_write(0u);
    xp4_hw_state_write8(FM_DSP_JOBS_XP4_STATE_BYTE_OFF, FM_DSP_JOBS_XP4_DRV_LOADED);
    return ok ? D_OK : D_CACHE;
}

/* Stock submit + go sequence, with stock submit's both-core clean+invalidate
 * before go. */
static int32_t drv_submit(const uint32_t *mb, uint32_t mlen)
{
    uint32_t v = 0, handle = 0, start, n = 0;
    int32_t r;
    int ok = 0;

    (void)xp4_hw_bank_select(0u, 0u);
    xp4_hw_caches_clean_invalidate_both();
    if (xp4_hw_state_read8(FM_DSP_JOBS_XP4_STATE_BYTE_OFF) != FM_DSP_JOBS_XP4_DRV_LOADED) {
        return D_STATE;
    }
    xp4_hw_cb_store(job_callback);
    r = xp4_hw_irq_register(xp4_hw_irq_descriptor(XP4_COMPLETION_IRQ), job_irq, &handle);
    xp4_hw_state_write32(FM_DSP_JOBS_XP4_STATE_HANDLE_OFF, handle);
    if (r) {
        xp4_hw_cb_store(0);
        g_detail = (uint32_t)r;
        return D_IRQ;
    }
    g_irq_armed = 1;
    xp4_hw_state_write8(FM_DSP_JOBS_XP4_STATE_BYTE_OFF, FM_DSP_JOBS_XP4_DRV_SUBMITTED);
    (void)xp4_hw_mailbox_write(mb, mlen);
    xp4_hw_write32(FM_DSP_JOBS_XP4_JOBPTR, FM_DSP_JOBS_XP4_MAILBOX_OFFSET);

    start = xp4_hw_millis();
    for (;;) {
        v = xp4_hw_read32(FM_DSP_JOBS_XP4_CTRL);
        if (v & 0x10000u) {
            ok = 1;
            break;
        }
        if (++n >= POLL_CAP_READY || (uint32_t)(xp4_hw_millis() - start) >= POLL_MS_READY) break;
    }
    if (!ok) return D_READY;
    xp4_hw_write32(FM_DSP_JOBS_XP4_CTRL, v | 1u);
    return D_OK;
}

static int range_valid(uint32_t offset, uint32_t bytes, uint32_t low, uint32_t high)
{
    if (!bytes || (offset & 3u) || (bytes & 3u)) return 0;
    if (offset < low || bytes > high || offset > high - bytes) return 0;
    return 1;
}

static int image_valid(const struct FM_DspProgram *program)
{
    const struct FM_DspJobsXp4Image *img;
    uint32_t i, j;

    if (!program || program->format != FM_DSP_JOBS_XP4_FORMAT || !program->image) return 0;
    img = program->image;
    if (img->image_bytes < FM_DSP_JOBS_XP4_DONOR_BYTES || img->image_bytes > FM_DSP_JOBS_XP4_SLOT_BYTES ||
        (img->image_bytes & 15u)) {
        return 0;
    }
    if (img->copy_run_count > FM_DSP_JOBS_XP4_MOST_RUNS || (img->copy_run_count && !img->copy_runs)) return 0;
    for (i = 0; i < img->copy_run_count; ++i) {
        const struct FM_DspJobsXp4CopyRun *run = &img->copy_runs[i];
        if (!range_valid(run->donor_offset, run->bytes, 0u, FM_DSP_JOBS_XP4_DONOR_BYTES)) return 0;
        if (!range_valid(run->slot_offset, run->bytes, 0u, img->image_bytes)) return 0;
    }
    if (img->code_run_count > FM_DSP_JOBS_XP4_MOST_RUNS || (img->code_run_count && !img->code_runs)) return 0;
    for (i = 0; i < img->code_run_count; ++i) {
        const struct FM_DspJobsXp4CodeRun *run = &img->code_runs[i];
        if (!run->bytes) return 0;
        if (!range_valid(run->slot_offset, run->length, 0u, img->image_bytes)) return 0;
    }
    if (program->parameter_count < 0 || (program->parameter_count && !img->parameter_slots)) return 0;
    for (i = 0; i < (uint32_t)program->parameter_count; ++i) {
        if (img->parameter_slots[i] >= FM_DSP_JOBS_XP4_MAILBOX_WORDS) return 0;
    }
    if (program->region_count < 0 || program->region_count > FM_DSP_JOBS_MOST_REGIONS) return 0;
    if (program->region_count && (!img->uses_dma || !img->region_slots)) return 0;
    for (i = 0; i < (uint32_t)program->region_count; ++i) {
        if (img->region_slots[i] >= FM_DSP_JOBS_XP4_MAILBOX_WORDS) return 0;
    }
    if (program->input_count < 0 || program->input_count > FM_DSP_JOBS_XP4_MOST_BLOCKS) return 0;
    if (program->input_count && (!img->input_addrs || !program->input_bytes)) return 0;
    for (i = 0; i < (uint32_t)program->input_count; ++i) {
        if (!range_valid(img->input_addrs[i], program->input_bytes[i], FM_DSP_JOBS_XP4_INPUT_LOW,
                         FM_DSP_JOBS_XP4_LOCAL_END)) {
            return 0;
        }
        for (j = 0; j < i; ++j) {
            uint32_t a0 = img->input_addrs[i], a1 = a0 + program->input_bytes[i];
            uint32_t b0 = img->input_addrs[j], b1 = b0 + program->input_bytes[j];
            if (!(a1 <= b0 || b1 <= a0)) return 0;
        }
    }
    if (program->output_count < 0 || program->output_count > FM_DSP_JOBS_XP4_MOST_BLOCKS) return 0;
    if (program->output_count && (!img->output_addrs || !program->output_bytes)) return 0;
    for (i = 0; i < (uint32_t)program->output_count; ++i) {
        if (!range_valid(img->output_addrs[i], program->output_bytes[i], FM_DSP_JOBS_XP4_OUTPUT_LOW,
                         FM_DSP_JOBS_XP4_LOCAL_END)) {
            return 0;
        }
    }
    return 1;
}

static int region_equal(uint32_t live_addr, uint32_t backup_addr, uint32_t bytes)
{
    const volatile uint32_t *a = xp4_hw_ram_ptr(live_addr, bytes);
    const volatile uint32_t *b = xp4_hw_ram_ptr(backup_addr, bytes);
    uint32_t i;
    if (!a || !b) return 0;
    for (i = 0; i < bytes / 4u; ++i) {
        if (a[i] != b[i]) return 0;
    }
    return 1;
}

static int stock_area_ok(uint32_t prefix_addr, uint32_t slot_addr, uint32_t donor_addr, uint32_t backup_offset,
                         uint32_t expected_donor_crc)
{
    const void *donor;
    if (prefix_addr > UINT32_MAX - backup_offset || slot_addr > UINT32_MAX - backup_offset ||
        donor_addr > UINT32_MAX - backup_offset) {
        return 0;
    }
    if (!region_equal(prefix_addr, prefix_addr + backup_offset, FM_DSP_JOBS_XP4_PREFIX_BYTES)) return 0;
    if (!region_equal(slot_addr, slot_addr + backup_offset, FM_DSP_JOBS_XP4_SLOT_BYTES)) return 0;
    if (!region_equal(donor_addr, donor_addr + backup_offset, FM_DSP_JOBS_XP4_DONOR_BYTES)) return 0;
    donor = xp4_hw_ram_ptr(donor_addr, FM_DSP_JOBS_XP4_DONOR_BYTES);
    if (!donor) return 0;
    return x70_crc32(donor, FM_DSP_JOBS_XP4_DONOR_BYTES) == expected_donor_crc;
}

/* Restore the borrowed slot from its backup copy, clean+invalidate, verify.
 * Attempts a second copy if the first verify fails. Returns 1 on success. */
static int slot_restore(uint32_t slot_addr, uint32_t backup_offset)
{
    volatile uint32_t *dst = xp4_hw_ram_ptr(slot_addr, FM_DSP_JOBS_XP4_SLOT_BYTES);
    const volatile uint32_t *src = xp4_hw_ram_ptr(slot_addr + backup_offset, FM_DSP_JOBS_XP4_SLOT_BYTES);
    uint32_t attempt, i;
    if (!dst || !src) return 0;
    for (attempt = 0; attempt < 2u; ++attempt) {
        for (i = 0; i < FM_DSP_JOBS_XP4_SLOT_BYTES / 4u; ++i) dst[i] = src[i];
        xp4_hw_caches_clean_invalidate_slot((void *)dst, FM_DSP_JOBS_XP4_SLOT_BYTES);
        if (region_equal(slot_addr, slot_addr + backup_offset, FM_DSP_JOBS_XP4_SLOT_BYTES)) return 1;
    }
    return 0;
}

/* Compose the program into the borrowed slot from the verified donor row and
 * owned code runs, clean+invalidate, and verify the composed CRC32. */
static int slot_compose(uint32_t slot_addr, uint32_t donor_addr, const struct FM_DspJobsXp4Image *img)
{
    uint8_t *slot = xp4_hw_ram_ptr(slot_addr, FM_DSP_JOBS_XP4_SLOT_BYTES);
    const uint8_t *donor = xp4_hw_ram_ptr(donor_addr, FM_DSP_JOBS_XP4_DONOR_BYTES);
    uint32_t i;
    if (!slot || !donor) return 0;
    memset(slot, 0, FM_DSP_JOBS_XP4_SLOT_BYTES);
    for (i = 0; i < img->copy_run_count; ++i) {
        const struct FM_DspJobsXp4CopyRun *run = &img->copy_runs[i];
        memcpy(slot + run->slot_offset, donor + run->donor_offset, run->bytes);
    }
    for (i = 0; i < img->code_run_count; ++i) {
        const struct FM_DspJobsXp4CodeRun *run = &img->code_runs[i];
        memcpy(slot + run->slot_offset, run->bytes, run->length);
    }
    xp4_hw_caches_clean_invalidate_slot(slot, FM_DSP_JOBS_XP4_SLOT_BYTES);
    return x70_crc32(slot, img->image_bytes) == img->composed_crc32;
}

static uint32_t deadline_to_flag_timeout(uint32_t deadline_ms)
{
    uint32_t unit_us = XP4_FLAG_WAIT_TIMEOUT_UNIT_US;
    uint64_t scaled;
    if (!unit_us) unit_us = 1000u;
    scaled = ((uint64_t)deadline_ms * 1000u + (uint64_t)unit_us - 1u) / (uint64_t)unit_us;
    if (scaled == 0u) return 1u;
    if (scaled > (uint64_t)INT_MAX) return (uint32_t)INT_MAX;
    return (uint32_t)scaled;
}

static void write_idm_block(uint32_t offset, const void *src, uint32_t bytes)
{
    const uint8_t *in = src;
    uint32_t at = 0;
    while (at + 4u <= bytes) {
        uint32_t word;
        memcpy(&word, in + at, 4u);
        xp4_hw_write32(FM_DSP_JOBS_XP4_IDM_BASE + offset + at, word);
        at += 4u;
    }
    if (at < bytes) {
        uint32_t word = 0;
        memcpy(&word, in + at, bytes - at);
        xp4_hw_write32(FM_DSP_JOBS_XP4_IDM_BASE + offset + at, word);
    }
}

static void read_idm_block(uint32_t offset, void *dst, uint32_t bytes)
{
    uint8_t *out = dst;
    uint32_t at = 0;
    while (at + 4u <= bytes) {
        uint32_t word = xp4_hw_read32(FM_DSP_JOBS_XP4_IDM_BASE + offset + at);
        memcpy(out + at, &word, 4u);
        at += 4u;
    }
    if (at < bytes) {
        uint32_t word = xp4_hw_read32(FM_DSP_JOBS_XP4_IDM_BASE + offset + at);
        memcpy(out + at, &word, bytes - at);
    }
}

static uint32_t start_detail(enum FM_DspJobsXp4StartStage stage, uint32_t code)
{
    return ((uint32_t)stage << 16) | (code & 0xFFFFu);
}

struct FM_DspJobsProviderLimits FM_DspJobs_providerLimits(void)
{
    return (struct FM_DspJobsProviderLimits){
        .available = true,
        .dsp_writes_memory = true,
        .cleans_caches_at_start = true,
        .longest_deadline_ms = FM_DSP_JOBS_LONGEST_DEADLINE_MS,
        .region_alignment = XP4_REGION_ALIGNMENT,
    };
}

int FM_DspJobs_providerMayBlock(void)
{
    return xp4_hw_task_id() != 0u;
}

int FM_DspJobs_providerRuns(const struct FM_DspProgram *program)
{
    return image_valid(program);
}

int FM_DspJobs_providerAddress(const struct FM_DspJobsRegion *region, uint64_t physical, uint64_t *address)
{
    if (!region || !address) return 0;
    /* XP4 camera DMA requires identity mapping (VA == PA) in a 32-bit word. */
    if (physical != (uint64_t)(uintptr_t)region->storage || physical > 0xFFFFFFFFu) return 0;
    *address = physical;
    return 1;
}

enum FM_DspJobsStatus FM_DspJobs_providerRun(const struct FM_DspJobsProviderJob *checked,
                                             struct FM_DspJobsReport *report)
{
    const struct FM_DspJob *job;
    const struct FM_DspProgram *program;
    const struct FM_DspJobsXp4Image *img;
    const uint64_t *slot_row, *donor_row;
    uint32_t prefix_addr, slot_addr, donor_addr, backup_offset = XP4_PROGRAM_BACKUP_OFFSET;
    uint32_t mb[FM_DSP_JOBS_XP4_MAILBOX_WORDS];
    uint32_t task, t0, flags = 0, go_cleared = 0;
    int32_t rc, wait_rc, end_rc = 0;
    int i, restore_ok;

    if (g_dead) {
        report->detail = FM_DspJobsReason_LOST;
        return FM_DspJobsStatus_UNAVAILABLE;
    }
    task = xp4_hw_task_id();
    if (!task) return FM_DspJobsStatus_CONTEXT;
    if (!checked || !checked->job || !image_valid(checked->job->program)) {
        report->detail = FM_DspJobsReason_NO_IMAGE;
        return FM_DspJobsStatus_UNAVAILABLE;
    }
    job = checked->job;
    program = job->program;
    img = program->image;

    slot_row = xp4_hw_program_row(XP4_BORROWED_PROGRAM_ROW);
    donor_row = xp4_hw_program_row(FM_DSP_JOBS_XP4_DONOR_ROW);
    if (!slot_row || !donor_row) {
        report->detail = FM_DspJobsReason_STOCK_CHANGED;
        return FM_DspJobsStatus_UNAVAILABLE;
    }
    if (slot_row[FM_DSP_JOBS_XP4_ROW_PREFIX_IDX] > 0xFFFFFFFFu ||
        slot_row[FM_DSP_JOBS_XP4_ROW_CODE_IDX] > 0xFFFFFFFFu ||
        donor_row[FM_DSP_JOBS_XP4_ROW_PREFIX_IDX] > 0xFFFFFFFFu ||
        donor_row[FM_DSP_JOBS_XP4_ROW_CODE_IDX] > 0xFFFFFFFFu) {
        report->detail = FM_DspJobsReason_STOCK_CHANGED;
        return FM_DspJobsStatus_UNAVAILABLE;
    }
    prefix_addr = (uint32_t)slot_row[FM_DSP_JOBS_XP4_ROW_PREFIX_IDX];
    slot_addr = (uint32_t)slot_row[FM_DSP_JOBS_XP4_ROW_CODE_IDX];
    donor_addr = (uint32_t)donor_row[FM_DSP_JOBS_XP4_ROW_CODE_IDX];
    if (!prefix_addr || !slot_addr || !donor_addr ||
        prefix_addr != (uint32_t)donor_row[FM_DSP_JOBS_XP4_ROW_PREFIX_IDX]) {
        report->detail = FM_DspJobsReason_STOCK_CHANGED;
        return FM_DspJobsStatus_UNAVAILABLE;
    }
    if (!stock_area_ok(prefix_addr, slot_addr, donor_addr, backup_offset, img->donor_crc32)) {
        report->detail = FM_DspJobsReason_STOCK_CHANGED;
        return FM_DspJobsStatus_UNAVAILABLE;
    }

    /* One poll of the stock DSP semaphore with timeout 0 (no wait). */
    rc = xp4_hw_sem_take(XP4_STOCK_SEMAPHORE, 0u);
    if (rc != 0) return FM_DspJobsStatus_BUSY;
    g_held = 1;
    g_irq_armed = 0;
    g_detail = 0;
    t0 = xp4_hw_millis();

    memcpy(mb, img->mailbox_words, sizeof mb);
    for (i = 0; i < job->parameter_count; ++i) mb[img->parameter_slots[i]] = job->parameters[i];
    for (i = 0; i < job->region_count; ++i) mb[img->region_slots[i]] = (uint32_t)checked->addresses[i];

    if (!slot_compose(slot_addr, donor_addr, img)) {
        restore_ok = slot_restore(slot_addr, backup_offset);
        disarm_and_clear(&go_cleared);
        release_lock();
        report->elapsed_ms = (uint32_t)(xp4_hw_millis() - t0);
        if (!restore_ok) {
            g_dead = 1;
            return FM_DspJobsStatus_LOST;
        }
        report->detail = FM_DspJobsReason_STOCK_CHANGED;
        return FM_DspJobsStatus_UNAVAILABLE;
    }

    rc = drv_load(slot_row);
    if (rc != D_OK) {
        enum FM_DspJobsXp4StartStage stage = rc == D_CACHE ? FM_DspJobsXp4StartStage_CACHE
                                                           : FM_DspJobsXp4StartStage_LOAD;
        uint32_t detail = start_detail(stage, g_detail ? g_detail : (uint32_t)rc);
        disarm_and_clear(&go_cleared);
        restore_ok = slot_restore(slot_addr, backup_offset);
        if (rc == D_CACHE) {
            (void)drv_end2();
        } else {
            release_lock();
        }
        report->elapsed_ms = (uint32_t)(xp4_hw_millis() - t0);
        if (!restore_ok) {
            g_dead = 1;
            return FM_DspJobsStatus_LOST;
        }
        report->detail = detail;
        return FM_DspJobsStatus_START_FAILED;
    }

    g_task = task;
    (void)xp4_hw_flag_clear(~FM_DSP_JOBS_XP4_DONE_FLAG);
    for (i = 0; i < job->input_count; ++i) {
        write_idm_block(img->input_addrs[i], job->inputs[i].data, job->inputs[i].bytes);
    }
    xp4_hw_dsb();

    rc = drv_submit(mb, FM_DSP_JOBS_XP4_MAILBOX_BYTES);
    if (rc != D_OK) {
        enum FM_DspJobsXp4StartStage stage = rc == D_READY ? FM_DspJobsXp4StartStage_READY
                                                           : FM_DspJobsXp4StartStage_SUBMIT;
        uint32_t detail = start_detail(stage, g_detail ? g_detail : (uint32_t)rc);
        disarm_and_clear(&go_cleared);
        restore_ok = slot_restore(slot_addr, backup_offset);
        (void)drv_end2();
        report->elapsed_ms = (uint32_t)(xp4_hw_millis() - t0);
        if (!restore_ok) {
            g_dead = 1;
            return FM_DspJobsStatus_LOST;
        }
        report->detail = detail;
        return FM_DspJobsStatus_START_FAILED;
    }

    wait_rc = xp4_hw_flag_wait(FM_DSP_JOBS_XP4_DONE_FLAG, &flags, deadline_to_flag_timeout(job->deadline_ms));
    if (wait_rc != 0) {
        /* Hang path: do NOT read outputs; disarm callback and IRQ, hold core
         * in reset, driver state 0, clear bit 0x10, restore slot, settle lock
         * per H1 policy, latch dead. */
        report->outputs_read = 0;
        g_task = 0;
        xp4_hw_dsb();
        xp4_hw_cb_store(0);
        if (g_irq_armed) (void)drv_cancel(&go_cleared);
        xp4_hw_core_reset_assert();
        xp4_hw_state_write8(FM_DSP_JOBS_XP4_STATE_BYTE_OFF, FM_DSP_JOBS_XP4_DRV_IDLE);
        xp4_hw_dsb();
        (void)xp4_hw_flag_clear(~FM_DSP_JOBS_XP4_DONE_FLAG);
        (void)slot_restore(slot_addr, backup_offset);
#if !FM_DSP_JOBS_XP4_KEEP_LOCK_AFTER_HANG
        release_lock();
#endif
        g_dead = 1;
        report->detail = (uint32_t)wait_rc;
        report->elapsed_ms = (uint32_t)(xp4_hw_millis() - t0);
        return FM_DspJobsStatus_TIMEOUT;
    }

    for (i = 0; i < job->output_count; ++i) {
        read_idm_block(img->output_addrs[i], job->outputs[i].data, job->outputs[i].bytes);
        ++report->outputs_read;
    }
    disarm_and_clear(&go_cleared);
    restore_ok = slot_restore(slot_addr, backup_offset);
    end_rc = drv_end2();
    report->elapsed_ms = (uint32_t)(xp4_hw_millis() - t0);
    if (!restore_ok) {
        g_dead = 1;
        return FM_DspJobsStatus_LOST;
    }
    if (end_rc != D_OK) {
        report->detail = g_detail ? g_detail : (uint32_t)end_rc;
        return FM_DspJobsStatus_ENDED_WITH_ERROR;
    }
    return FM_DspJobsStatus_OK;
}
