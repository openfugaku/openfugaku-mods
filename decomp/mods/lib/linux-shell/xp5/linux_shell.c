#include "../include/fm_linux_shell.h"
#include "api.h"
#include "linux_shell_xp5_target.generated.h"

_Static_assert((LINUX_SHELL_XP5_LINUX_WINDOW_BASE % 0x1000u) == 0,
               "linux_window_base must be 4 KiB aligned");
_Static_assert((LINUX_SHELL_XP5_LINUX_WINDOW_SIZE % 0x1000u) == 0,
               "linux_window_size must be 4 KiB aligned");
_Static_assert((LINUX_SHELL_XP5_LINUX_HELPER_PAGE % 0x1000u) == 0,
               "linux_helper_page must be 4 KiB aligned");
_Static_assert((LINUX_SHELL_XP5_LINUX_STAGING_ADDRESS % 0x1000u) == 0,
               "linux_staging_address must be 4 KiB aligned");
_Static_assert(LINUX_SHELL_XP5_LINUX_WINDOW_SIZE >= 0x1000u,
               "linux_window_size must be at least 4 KiB");

extern int x70_stock_task_start(void (*entry)(unsigned long long), unsigned long long argument,
                                void *stack, unsigned int stack_bytes, unsigned int priority);
extern void x70_stock_task_stop(int id);

void FM_LinuxShell_wake(void)
{
    linux_load_task_wake();
}

int FM_LinuxShell_ready(void)
{
    return overlay_unit_wait_loaded(0, 0) == 0 ? 1 : 0;
}

void FM_LinuxShell_exec(const char *command, char *out, unsigned int out_size)
{
    unsigned int cap = out_size > FM_LINUX_SHELL_MAX_OUT ? FM_LINUX_SHELL_MAX_OUT : out_size;
    if (!out || cap == 0)
        return;
    out[0] = '\0';
    if (!command || !FM_LinuxShell_ready())
        return;
    rpmsg_shell_exec(command, out, cap);
    out[cap - 1u] = '\0';
}

unsigned int FM_LinuxShell_ticks(void)
{
    return tx_time_get();
}

void FM_LinuxShell_sleepTicks(unsigned int ticks)
{
    (void)rtos_sleep_ticks(ticks);
}

int FM_LinuxShell_startWorker(void (*entry)(unsigned long long), unsigned long long argument,
                              void *stack, unsigned int stack_bytes, unsigned int priority)
{
    return x70_stock_task_start(entry, argument, stack, stack_bytes, priority);
}

void FM_LinuxShell_stopWorker(int id)
{
    if (id > 0)
        x70_stock_task_stop(id);
}

int FM_LinuxShell_readMapped4K(uint64_t address, uint8_t *out, uint64_t *par_out)
{
    uint64_t el = 0;
    uint64_t daif = 0;
    uint64_t saved_par = 0;
    uint64_t par = 1;

    if (!out || (address & 0xfffu) != 0) {
        if (par_out)
            *par_out = 0;
        return -1;
    }
    if (par_out)
        *par_out = 1;

    __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    if (el != 4u)
        return 0;

    __asm__ volatile(
        "mrs %0, DAIF\n\t"
        "msr DAIFSet, #3\n\t"
        "mrs %1, PAR_EL1\n\t"
        "at s1e1r, %3\n\t"
        "isb\n\t"
        "mrs %2, PAR_EL1\n\t"
        "msr PAR_EL1, %1\n\t"
        "isb\n\t"
        "msr DAIF, %0"
        : "=&r"(daif), "=&r"(saved_par), "=&r"(par)
        : "r"(address)
        : "memory");

    if (par_out)
        *par_out = par;
    if (par & 1u)
        return 0;

    const volatile uint32_t *src = (const volatile uint32_t *)(uintptr_t)address;
    for (unsigned int i = 0; i < 1024u; ++i) {
        uint32_t word = src[i];
        out[i * 4u + 0u] = (uint8_t)(word & 0xffu);
        out[i * 4u + 1u] = (uint8_t)((word >> 8) & 0xffu);
        out[i * 4u + 2u] = (uint8_t)((word >> 16) & 0xffu);
        out[i * 4u + 3u] = (uint8_t)((word >> 24) & 0xffu);
    }
    return 1;
}

int FM_LinuxShell_checkWritable(uint64_t address, uint64_t bytes, uint64_t *par_out)
{
    uint64_t el = 0;
    uint64_t first_par = 1;
    if (par_out)
        *par_out = 1;
    if (bytes == 0 || (address & 0xfffu) != 0 || (bytes & 0xfffu) != 0)
        return 0;

    __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    if (el != 4u)
        return 0;

    for (uint64_t off = 0; off < bytes; off += 4096u) {
        uint64_t page = address + off;
        uint64_t daif = 0;
        uint64_t saved_par = 0;
        uint64_t par = 1;
        __asm__ volatile(
            "mrs %0, DAIF\n\t"
            "msr DAIFSet, #3\n\t"
            "mrs %1, PAR_EL1\n\t"
            "at s1e1w, %3\n\t"
            "isb\n\t"
            "mrs %2, PAR_EL1\n\t"
            "msr PAR_EL1, %1\n\t"
            "isb\n\t"
            "msr DAIF, %0"
            : "=&r"(daif), "=&r"(saved_par), "=&r"(par)
            : "r"(page)
            : "memory");
        if (off == 0)
            first_par = par;
        uint64_t pa_page = (par >> 12) & 0xfffffffffull;
        uint64_t attr = (par >> 56) & 0xffu;
        /* Require valid translation, identity PA, and Normal memory (attr[7:4] != 0). */
        if ((par & 1u) != 0 || pa_page != (page >> 12) || (attr & 0xf0u) == 0u) {
            if (par_out)
                *par_out = par;
            return 0;
        }
    }
    if (par_out)
        *par_out = first_par;
    return 1;
}

void FM_LinuxShell_cleanCache(uint64_t address, uint64_t bytes)
{
    uint64_t ctr = 0;
    if (bytes == 0)
        return;
    __asm__ volatile("mrs %0, CTR_EL0" : "=r"(ctr));
    uint64_t line = 4ull << ((ctr >> 16) & 0xfu);
    uint64_t start = address & ~(line - 1ull);
    uint64_t end = address + bytes;
    for (uint64_t p = start; p < end; p += line)
        __asm__ volatile("dc cvac, %0" :: "r"(p) : "memory");
    __asm__ volatile("dsb sy\n\tisb" ::: "memory");
}

void FM_LinuxShell_invalidateCache(uint64_t address, uint64_t bytes)
{
    uint64_t ctr = 0;
    if (bytes == 0)
        return;
    __asm__ volatile("mrs %0, CTR_EL0" : "=r"(ctr));
    uint64_t line = 4ull << ((ctr >> 16) & 0xfu);
    uint64_t start = address & ~(line - 1ull);
    uint64_t end = address + bytes;
    for (uint64_t p = start; p < end; p += line)
        __asm__ volatile("dc civac, %0" :: "r"(p) : "memory");
    __asm__ volatile("dsb sy\n\tisb" ::: "memory");
}

uint64_t FM_LinuxShell_readCntvct(void)
{
    uint64_t v = 0;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v));
    return v;
}

static volatile unsigned int sta_cb_calls;

static void on_sta_cb(unsigned int a0, unsigned int a1)
{
    (void)a0;
    (void)a1;
    __atomic_add_fetch(&sta_cb_calls, 1u, __ATOMIC_RELAXED);
}

int FM_LinuxShell_readWifiProfile(struct fm_wifi_sta_profile *out)
{
    static uint8_t work_buf[0x480];
    static uint8_t detail_buf[0x88];
    static uint32_t req_buf[0x60 / sizeof(uint32_t)];
    if (!out)
        return 0;
    for (unsigned int i = 0; i < sizeof *out; ++i)
        ((uint8_t *)out)[i] = 0;
    for (unsigned int i = 0; i < sizeof work_buf; ++i)
        work_buf[i] = 0;
    for (unsigned int i = 0; i < sizeof detail_buf; ++i)
        detail_buf[i] = 0;
    for (unsigned int i = 0; i < sizeof req_buf / sizeof req_buf[0]; ++i)
        req_buf[i] = 0;

    *(uint64_t *)(void *)&req_buf[2] = (uint64_t)(uintptr_t)detail_buf;
    if (wifi_profile_read(work_buf, req_buf) == 0u)
        return 0;

    out->conn_type = req_buf[0];
    if (out->conn_type != 0u)
        return 1;

    const uint32_t *d = (const uint32_t *)(const void *)detail_buf;
    uint32_t slen = d[0] <= 32u ? d[0] : 32u;
    uint32_t klen = d[10] <= 64u ? d[10] : 64u;
    out->ssid_len = slen;
    for (unsigned int i = 0; i < slen; ++i)
        out->ssid[i] = (char)detail_buf[4u + i];
    out->security = d[9];
    out->key_len = klen;
    for (unsigned int i = 0; i < klen; ++i)
        out->key[i] = (char)detail_buf[0x2cu + i];
    out->use_dhcp = d[0x6cu / 4u];
    out->flags = d[0x80u / 4u];
    return 1;
}

int FM_LinuxShell_joinWifiSta(const struct fm_wifi_sta_profile *profile,
                              int *init_rc, int *reg_rc, int *conn_rc)
{
    if (!profile || profile->conn_type != 0u || profile->ssid_len == 0u ||
        profile->ssid_len > 32u || profile->key_len > 64u)
        return 0;
    if (!FM_LinuxShell_ready())
        return 0;

    int irc = wlan_sta_init(0u, 1u);
    if (init_rc)
        *init_rc = irc;
    if (irc != 0)
        return 0;

    uint8_t cfg[0x78];
    for (unsigned int i = 0; i < sizeof cfg; ++i)
        cfg[i] = 0;
    for (unsigned int i = 0; i < profile->ssid_len; ++i)
        cfg[i] = (uint8_t)profile->ssid[i];
    *(uint32_t *)(void *)&cfg[0x20] = profile->ssid_len;
    *(uint32_t *)(void *)&cfg[0x24] = 1u;
    *(uint32_t *)(void *)&cfg[0x28] = profile->security;
    for (unsigned int i = 0; i < profile->key_len; ++i)
        cfg[0x2cu + i] = (uint8_t)profile->key[i];
    *(uint32_t *)(void *)&cfg[0x6c] = profile->key_len;
    *(uint64_t *)(void *)&cfg[0x70] = (uint64_t)(uintptr_t)on_sta_cb;

    int rrc = wlan_sta_register(0u, cfg);
    if (reg_rc)
        *reg_rc = rrc;
    if (rrc != 0)
        return 0;

    unsigned int mode = ((profile->flags & 0xffu) << 8) | (profile->use_dhcp ? 4u : 5u);
    int crc = wlan_sta_connect(mode);
    if (conn_rc)
        *conn_rc = crc;
    return crc == 0 ? 1 : 0;
}

void FM_LinuxShell_windowLayout(struct fm_linux_window *out)
{
    if (!out)
        return;
    out->base = (uint64_t)LINUX_SHELL_XP5_LINUX_WINDOW_BASE;
    out->size = LINUX_SHELL_XP5_LINUX_WINDOW_SIZE;
    out->helper_page = (uint64_t)LINUX_SHELL_XP5_LINUX_HELPER_PAGE;
    out->staging_address = (uint64_t)LINUX_SHELL_XP5_LINUX_STAGING_ADDRESS;
}

int FM_LinuxShell_readRtcString(char *out, unsigned int out_size, uint8_t raw8_out[8])
{
    if (!out || out_size < 20u)
        return 0;
    uint8_t raw8[8] = {0};
    char buf[32] = {0};
    rtc_get_raw(raw8);
    if (raw8_out) {
        for (unsigned int i = 0; i < 8u; ++i)
            raw8_out[i] = raw8[i];
    }
    rtc_format_str(buf, raw8, 0);
    unsigned int n = 0;
    while (n < sizeof buf && buf[n] != '\0')
        ++n;
    if (n >= 17u && buf[2] == '/' && buf[5] == '/' && buf[8] == ' ') {
        out[0] = '2';
        out[1] = '0';
        unsigned int i = 0;
        while (i < 17u && i + 2u + 1u < out_size) {
            out[2u + i] = buf[i];
            ++i;
        }
        out[2u + i] = '\0';
        return 1;
    }
    if (n >= 19u && buf[4] == '/' && buf[7] == '/') {
        unsigned int i = 0;
        while (i + 1u < out_size && i < n) {
            out[i] = buf[i];
            ++i;
        }
        out[i] = '\0';
        return 1;
    }
    unsigned int i = 0;
    while (i + 1u < out_size && i < n) {
        out[i] = buf[i];
        ++i;
    }
    out[i] = '\0';
    return 0;
}
