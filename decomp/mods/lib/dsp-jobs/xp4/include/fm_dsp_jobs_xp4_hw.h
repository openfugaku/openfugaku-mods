#ifndef FM_DSP_JOBS_XP4_HW_H
#define FM_DSP_JOBS_XP4_HW_H

/* Internal hardware/OS seam for dsp-jobs/xp4. On ARM firmware, provider.c
 * binds directly to the target's stock symbols and MMIO registers; host unit
 * tests define FM_DSP_JOBS_XP4_HOST_TEST and link a fake register window. */

#include <stdint.h>

/* XP4 generation MMIO registers (identical on X-T3 5.11 and X-T4 2.12). */
#define FM_DSP_JOBS_XP4_CTRL      0xFA000000u
#define FM_DSP_JOBS_XP4_JOBPTR    0xFA00001Cu
#define FM_DSP_JOBS_XP4_IDM_BASE  0xFA000000u
#define FM_DSP_JOBS_XP4_CCOCR     0xFA400518u
#define FM_DSP_JOBS_XP4_AA10      0xFFF4AA10u

/* Driver state offsets from stock symbol dsp_driver_state (shared across XP4). */
#define FM_DSP_JOBS_XP4_STATE_BYTE_OFF    0x00u
#define FM_DSP_JOBS_XP4_STATE_HANDLE_OFF  0x04u
#define FM_DSP_JOBS_XP4_STATE_LOCKRES_OFF 0x08u
#define FM_DSP_JOBS_XP4_STATE_CB_OFF      0x14u

/* Program row layout (stride 0x18: three u64 fields). */
#define FM_DSP_JOBS_XP4_ROW_PREFIX_IDX 0
#define FM_DSP_JOBS_XP4_ROW_CODE_IDX   1
#define FM_DSP_JOBS_XP4_ROW_THIRD_IDX  2

/* Stock load configuration (all 9 X-T3 and all 17 X-T4 wrappers). */
#define FM_DSP_JOBS_XP4_CFG_A 0x0Cu
#define FM_DSP_JOBS_XP4_CFG_B 0x03u
#define FM_DSP_JOBS_XP4_CFG_C 0x0Cu

/* Power-domain request codes (stock load and END2). */
#define FM_DSP_JOBS_XP4_PD_LOAD_0 0x00340001u
#define FM_DSP_JOBS_XP4_PD_LOAD_1 0x000E0001u
#define FM_DSP_JOBS_XP4_PD_END_0  0x0034000Fu
#define FM_DSP_JOBS_XP4_PD_END_1  0x000E0000u

/* Driver states written to dsp_driver_state + 0. */
#define FM_DSP_JOBS_XP4_DRV_IDLE      0u
#define FM_DSP_JOBS_XP4_DRV_SUBMITTED 1u
#define FM_DSP_JOBS_XP4_DRV_DONE      2u
#define FM_DSP_JOBS_XP4_DRV_LOADED    3u

/* Target-supplied values on host tests; generated header on firmware builds. */
#ifdef FM_DSP_JOBS_XP4_HOST_TEST
extern uint32_t xp4_test_borrowed_program_row;
extern uint32_t xp4_test_stock_semaphore;
extern uint32_t xp4_test_completion_irq;
extern uint32_t xp4_test_program_backup_offset;
extern uint32_t xp4_test_flag_wait_timeout_unit_us;

#define XP4_BORROWED_PROGRAM_ROW    xp4_test_borrowed_program_row
#define XP4_STOCK_SEMAPHORE         xp4_test_stock_semaphore
#define XP4_COMPLETION_IRQ          xp4_test_completion_irq
#define XP4_PROGRAM_BACKUP_OFFSET   xp4_test_program_backup_offset
#define XP4_FLAG_WAIT_TIMEOUT_UNIT_US xp4_test_flag_wait_timeout_unit_us

/* Host-test seam implemented by tests/fake_hw.c. */
uint32_t xp4_hw_read32(uint32_t address);
void xp4_hw_write32(uint32_t address, uint32_t value);
uint8_t xp4_hw_state_read8(uint32_t offset);
void xp4_hw_state_write8(uint32_t offset, uint8_t value);
uint32_t xp4_hw_state_read32(uint32_t offset);
void xp4_hw_state_write32(uint32_t offset, uint32_t value);
void *xp4_hw_ram_ptr(uint32_t address, uint32_t bytes);
void xp4_hw_dsb(void);
uint32_t xp4_hw_millis(void);

uint32_t xp4_hw_task_id(void);
int32_t xp4_hw_sem_take(uint32_t sem, uint32_t timeout);
int32_t xp4_hw_sem_give(uint32_t sem);
int32_t xp4_hw_flag_clear(uint32_t keep_mask);
int32_t xp4_hw_flag_set(uint32_t task_id, uint32_t bits);
int32_t xp4_hw_flag_wait(uint32_t mask, uint32_t *out, uint32_t timeout);

const void *xp4_hw_irq_descriptor(uint32_t index);
int32_t xp4_hw_irq_register(const void *desc, void (*handler)(void), uint32_t *handle_out);
int32_t xp4_hw_irq_unregister(uint32_t handle);
int32_t xp4_hw_power_domain_request(uint32_t index, uint32_t request);

void xp4_hw_ctrl_aa20_set_upper(void);
void xp4_hw_core_bit0_write(uint32_t v);
void xp4_hw_core_hold_write(uint32_t v);
void xp4_hw_core_reset_assert(void);
void xp4_hw_gate_bit5_write(uint32_t v);
void xp4_hw_gate_bit4_write(uint32_t v);
void xp4_hw_gate_bit3_write(uint32_t v);
void xp4_hw_gate_bit6_write(uint32_t v);
void xp4_hw_gate_bits01_write(uint32_t v);
void xp4_hw_reset_pulse_bit5_write(uint32_t v);
const uint64_t *xp4_hw_program_row(uint32_t row);
int32_t xp4_hw_program_row_load(const uint64_t *row);
int32_t xp4_hw_config_write(uint32_t a, uint32_t b, uint32_t c);
int32_t xp4_hw_bank_select(uint32_t a, uint32_t b);
uint32_t xp4_hw_mailbox_write(const void *src, uint32_t len);
void xp4_hw_cb_store(void (*cb)(void));
void (*xp4_hw_cb_load(void))(void);
void xp4_hw_caches_clean_invalidate_slot(void *slot, uint32_t bytes);
void xp4_hw_caches_clean_invalidate_both(void);
#endif

#endif
