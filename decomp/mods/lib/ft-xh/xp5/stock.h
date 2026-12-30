#ifndef FM_FT_XH_XP5_STOCK_H
#define FM_FT_XH_XP5_STOCK_H

#include <stdint.h>

/* RTOS & cache/MMU */
typedef struct StockTask {
    void (*entry)(void);
    uint32_t priority, pad;
    uint64_t stack_bytes;
    void *stack;
    uint64_t information;
    const char *name;
} StockTask;

extern int32_t task_create(int32_t id, int32_t start, const StockTask *task);
extern int32_t task_affinity(int32_t id, uint32_t cores);
extern int32_t task_start(uint32_t id);
extern uint32_t task_sleep(uint32_t milliseconds);
extern void kernel_get_tick(uint32_t *tick);
extern void auto_power_off_restart(void);
extern volatile uint32_t auto_power_off_timer;
extern int32_t mutex_take(uint32_t id, uint32_t timeout);
extern int32_t mutex_release(uint32_t id);
extern int32_t cache_clean(const void *addr, uint64_t bytes);
extern int32_t mmu_map_region_and_clean(uint64_t addr, uint64_t bytes, uint32_t attrs);

/* Calendar */
extern int32_t calendar_read(uint8_t out[6]);
extern void calendar_format_fields(char *out, const uint8_t calendar[6], int32_t mode);

/* System Micon (grip detection & FT-XH SoC power) */
extern uint8_t micon_grip_attached(void);
extern uint16_t micon_grip_attached_live(void);
extern void micon_grip_type_read(uint8_t *is_vg_xh);
extern void micon_commgrip_power_set(uint8_t on);
extern void micon_commgrip_ready_read(uint8_t *ready);

/* Body PCIe pinmux, PMIC rails, and SoC channel/PHY control */
extern void gpio_pin_set_mode(uint32_t pin, uint32_t mode);
extern void pcie_gpio_output_set(uint32_t pin, uint32_t value);
extern int32_t gpio_pin_write_expander(uint32_t pin, int32_t value);
extern int32_t hw_channel_control(uint32_t channel, uint32_t command);

/* Direct PCIe ISGC driver (does NOT touch linux_transport or local RPMSG) */
extern int32_t isgc_rtos_resources_init(void);
extern int32_t isgc_rtos_tasks_start(void);
extern int32_t pcie_isgc_init(void);
extern int32_t pcie_isgc_deinit(void);
extern int32_t pcie_isgc_open(const char *path, uint32_t flags);
extern int64_t pcie_isgc_read(uint32_t channel, void *buf, uint64_t len);
extern int64_t pcie_isgc_write(uint32_t channel, const void *buf, uint64_t len);
extern int32_t pcie_isgc_close(uint32_t channel);
extern int32_t pcie_isgc_set_timeout(uint32_t channel, uint32_t timeout_ms);

/* Stock /dev/isgc0 framed helpers (used only when stock already owns PCIe) */
extern int32_t isgc_service_write_framed(uint32_t slot, const void *buf, uint32_t len);
extern int32_t isgc_service_read_framed(uint32_t slot, void *buf, uint32_t len);

/* Camera CFexpress (A:, volume 0) & SD card (B:, volume 1) synchronous file APIs */
extern int32_t volume_state(int32_t volume);
extern uint32_t volume_dcim_directory_list_get(int32_t volume, void *table);
extern int32_t file_get_information(const char *path, void *record, void *information);
extern uint32_t file_open(const char *path, int32_t mode, void *callback, uint32_t *handle);
extern uint32_t file_read(void *buffer, uint32_t size, uint32_t handle, void *callback, uint32_t *count);
extern uint32_t file_seek(uint32_t handle, uint64_t offset, uint32_t whence, void *callback);
extern uint32_t file_close(uint32_t handle, void *callback);
extern uint32_t dcf_file_open(const char *path, int32_t mode, uint32_t p3, int32_t p4,
                              void *callback, uint32_t *handle);
extern uint32_t dcf_file_read(void *buffer, uint32_t size, uint32_t handle, void *callback, uint32_t *count);
extern uint32_t dcf_file_seek(uint32_t handle, uint64_t offset, uint32_t whence, void *callback);
extern uint32_t dcf_file_close(uint32_t handle, void *callback);

/* Stock data & BSS state */
extern const uint64_t pcie_dma_pool_base;
extern volatile uint32_t linux_transport;
extern volatile uint32_t linux_pcie_error;
extern volatile uint64_t pcie_isgc_driver_state;
extern volatile uint32_t linux_service_flags[2];
extern volatile int32_t linux_service_handles[16];
extern volatile uint32_t network_pcie_state;
extern volatile uint32_t network_ui_status[6];

#endif
