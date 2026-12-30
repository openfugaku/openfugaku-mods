#ifndef FM_LINUX_SHELL_H
#define FM_LINUX_SHELL_H

#include <stdint.h>

#define FM_LINUX_SHELL_MAX_OUT 0x800u

/* Signal the RTOS Linux loader task to boot the Linux coprocessor if not yet awake. */
void FM_LinuxShell_wake(void);

/* Return 1 when the cold overlay hosting the stock RPMsg shell wrapper is loaded, else 0. */
int FM_LinuxShell_ready(void);

/* Run a shell command via the stock locked RPMsg shell wrapper, writing a NUL-terminated
 * string into `out` (up to `out_size`, capped at FM_LINUX_SHELL_MAX_OUT). */
void FM_LinuxShell_exec(const char *command, char *out, unsigned int out_size);

/* Current RTOS tick count (10 ms per tick on XP5). */
unsigned int FM_LinuxShell_ticks(void);

/* Sleep for `ticks` RTOS ticks on the calling task. */
void FM_LinuxShell_sleepTicks(unsigned int ticks);

/* Start a registered stock worker task so stock storage and RPMsg calls accept it.
 * Returns positive task id on success, negative status on failure. */
int FM_LinuxShell_startWorker(void (*entry)(unsigned long long), unsigned long long argument,
                              void *stack, unsigned int stack_bytes, unsigned int priority);

/* Stop and unregister a finished worker task created by FM_LinuxShell_startWorker. */
void FM_LinuxShell_stopWorker(int id);

/* Safely read 4096 bytes from a 4 KiB-aligned EL1-mapped address.
 * Returns 1 on success, -1 if !out or address is not 4 KiB aligned (*par_out = 0),
 * or 0 without dereferencing if unmapped/not EL1 (stores PAR_EL1 in *par_out). */
int FM_LinuxShell_readMapped4K(uint64_t address, uint8_t *out, uint64_t *par_out);

/* Check that every 4 KiB page in [address, address + bytes) is EL1-writable (AT S1E1W),
 * identity-mapped, and Normal memory. Returns 1 on success, 0 on failure (stores PAR_EL1 in *par_out). */
int FM_LinuxShell_checkWritable(uint64_t address, uint64_t bytes, uint64_t *par_out);

/* Clean RTOS data cache lines (dc cvac) over [address, address + bytes) to PoC, followed by dsb sy. */
void FM_LinuxShell_cleanCache(uint64_t address, uint64_t bytes);

/* Clean and invalidate RTOS data cache lines (dc civac) over [address, address + bytes) to PoC. */
void FM_LinuxShell_invalidateCache(uint64_t address, uint64_t bytes);

/* Read the ARMv8 virtual counter (CNTVCT_EL0). */
uint64_t FM_LinuxShell_readCntvct(void);

struct fm_linux_window {
    uint64_t base;
    uint32_t size;
    uint64_t helper_page;
    uint64_t staging_address;
};

/* Populate *out with the target's checked RTOS-Linux shared window addresses. */
void FM_LinuxShell_windowLayout(struct fm_linux_window *out);

struct fm_wifi_sta_profile {
    uint32_t conn_type;
    uint32_t ssid_len;
    char ssid[32];
    uint32_t security;
    uint32_t key_len;
    char key[64];
    uint32_t use_dhcp;
    uint32_t flags;
};

/* Read the stock saved Wi-Fi profile into *out without modifying settings.
 * Returns 1 if a valid profile was read, 0 otherwise. */
int FM_LinuxShell_readWifiProfile(struct fm_wifi_sta_profile *out);

/* Join the saved Wi-Fi station network via stock wlan_sta_init/register/connect.
 * Returns 1 if all three calls returned 0, 0 otherwise. */
int FM_LinuxShell_joinWifiSta(const struct fm_wifi_sta_profile *profile,
                              int *init_rc, int *reg_rc, int *conn_rc);

/* Format the stock RTOS RTC as "YYYY/MM/DD HH:MM:SS" into out[out_size].
 * Stores the 8 raw RTC bytes into raw8_out if non-NULL.
 * Returns 1 on success, 0 on invalid buffer/format. */
int FM_LinuxShell_readRtcString(char *out, unsigned int out_size, uint8_t raw8_out[8]);

#endif
