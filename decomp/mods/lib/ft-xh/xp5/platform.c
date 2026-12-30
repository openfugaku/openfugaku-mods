#include <string.h>

#include "../include/fm_ft_xh_platform.h"
#include "stock.h"

#define PCIE_PERST_PIN 0xd0001u
#define PCIE_DMA_POOL_BYTES 0x480000u
#define PCIE_DMA_POOL_MMU_ATTR 0xbu
#define HW_CTRL_PCIE_ON 0x004d0001u
#define HW_CTRL_PCIE_OFF 0x004d0000u
#define HW_CTRL_XFER_CH 0x27u
#define HW_CTRL_XFER_BEGIN 0x00710007u
#define HW_CTRL_XFER_END 0x00710010u
#define STOCK_ISGC0_MUTEX 0xd7u
#define WAIT_FOREVER 0xffffffffu
#define DEFAULT_BOOT_TIMEOUT_MS 30000u
#define DEFAULT_OFF_TIMEOUT_MS 15000u
#define POST_READY_SETTLE_MS 2000u
#define OPEN_RETRIES 20u
#define OPEN_RETRY_MS 250u
#define POLL_STEP_MS 500u
#define UNALIGNED_DMA_CHUNK 0x80000u
#define MIN_CHANNEL 1u
#define MAX_CHANNEL 15u
#define WORKER_PRIORITY 10u
#define FIRST_CORE 1u

static struct {
    int owned_power;
    int owned_pcie;
    int ch0_handle;
    int ch0_desynced;
    int attached_stock;
    int runner_ready;
    int initialized;
} state;

/* Dedicated aligned DMA scratch buffers for /dev/isgc0 exchanges. */
static uint8_t dma_tx[512] __attribute__((aligned(64)));
static uint8_t dma_rx[512] __attribute__((aligned(64)));
static uint8_t dma_marker[64] __attribute__((aligned(64)));
static FM_FtXhWaitHook wait_hook;
static int in_wait_hook;

static void ensure_init(void)
{
    if (!state.initialized) {
        state.ch0_handle = -1;
        state.initialized = 1;
    }
}

static int stock_owns_pcie(void)
{
    return linux_service_flags[0] == 1u && linux_transport == 1u && linux_service_handles[0] >= 0;
}

static int stock_busy_or_active(void)
{
    return linux_service_flags[0] != 0u || linux_transport != 0u || network_pcie_state != 0u;
}

static void enable_body_pcie_hardware(void)
{
    gpio_pin_set_mode(PCIE_PERST_PIN, 1u);
    pcie_gpio_output_set(PCIE_PERST_PIN, 3u);
    (void)gpio_pin_write_expander(0u, 1);
    (void)gpio_pin_write_expander(1u, 1);
    (void)hw_channel_control(0u, HW_CTRL_PCIE_ON);
}

static void disable_body_pcie_hardware(void)
{
    (void)gpio_pin_write_expander(0u, 0);
    (void)gpio_pin_write_expander(1u, 0);
    (void)hw_channel_control(0u, HW_CTRL_PCIE_OFF);
}

static int channel_pollin_now(uint32_t handle)
{
    const uint64_t drv = pcie_isgc_driver_state;
    if (drv == 0u)
        return FM_FTXH_ERR_NOT_UP;
    const uint64_t bar0 = *(const volatile uint64_t *)(uintptr_t)drv;
    if (bar0 == 0u)
        return FM_FTXH_ERR_NOT_UP;
    /* Matches stock 0x02ee8948(ch, 4) bit 9 without entering pcie_isgc_poll()'s busy loop. */
    const uint32_t st = *(const volatile uint32_t *)(uintptr_t)(bar0 + (uint64_t)handle * 0x38u + 12u);
    return ((st >> 9) & 1u) != 0u ? 1 : 0;
}

static int wait_channel_pollin(uint32_t handle, uint32_t timeout_ms, int allow_hook)
{
    int r = channel_pollin_now(handle);
    if (r != 0 || timeout_ms == 0u)
        return r;
    const uint32_t start = FM_FtXhPlatform_ticks();
    const uint32_t limit_ticks = (timeout_ms + 9u) / 10u;
    for (;;) {
        if (allow_hook && handle == 0u && wait_hook != NULL && !in_wait_hook) {
            in_wait_hook = 1;
            wait_hook();
            in_wait_hook = 0;
            r = channel_pollin_now(handle);
            if (r != 0)
                return r;
        }
        if ((uint32_t)(FM_FtXhPlatform_ticks() - start) >= limit_ticks)
            return 0;
        (void)task_sleep(5u);
        r = channel_pollin_now(handle);
        if (r != 0)
            return r;
    }
}

static int direct_transfer(int is_read, uint32_t handle, void *buf, uint32_t len, uint32_t timeout_ms)
{
    uint32_t max_chunk = (((uint64_t)(uintptr_t)buf & 0xfffu) != 0u && len > UNALIGNED_DMA_CHUNK)
                             ? UNALIGNED_DMA_CHUNK
                             : len;
    uint32_t total = 0;
    int rc = 0;

    if (!is_read) {
        if (len > 0u)
            (void)cache_clean(buf, len);
        (void)hw_channel_control(HW_CTRL_XFER_CH, HW_CTRL_XFER_BEGIN);
        do {
            uint32_t piece = len - total;
            if (max_chunk > 0u && piece > max_chunk)
                piece = max_chunk;
            uint8_t *ptr = (uint8_t *)buf + total;

            (void)pcie_isgc_set_timeout(handle, timeout_ms);
            int64_t n = pcie_isgc_write(handle, ptr, piece);
            if (n < 0) {
                rc = (int)n;
                break;
            }
            total += (uint32_t)n;
            if ((uint32_t)n < piece)
                break;
        } while (total < len);
        (void)hw_channel_control(HW_CTRL_XFER_CH, HW_CTRL_XFER_END);
        return rc < 0 ? rc : (int)total;
    }

    do {
        uint32_t piece = len - total;
        if (max_chunk > 0u && piece > max_chunk)
            piece = max_chunk;
        uint8_t *ptr = (uint8_t *)buf + total;

        /* Wait cooperatively on BAR0 POLLIN before acquiring HW_CTRL_XFER_BEGIN.
         * Stock pcie_isgc_poll() busy-spins Core 0 at priority 10 and starves USB FF80
         * on long waits; cooperative sleep also lets wait_hook serve /dev/isgc1..15 RPCs. */
        int pr = wait_channel_pollin(handle, timeout_ms, handle == 0u && total == 0u);
        if (pr <= 0) {
            rc = pr < 0 ? pr : -0x48;
            break;
        }
        if (piece > 0u)
            (void)cache_clean(ptr, piece);
        (void)hw_channel_control(HW_CTRL_XFER_CH, HW_CTRL_XFER_BEGIN);
        (void)pcie_isgc_set_timeout(handle, timeout_ms);
        int64_t n = pcie_isgc_read(handle, ptr, piece);
        (void)hw_channel_control(HW_CTRL_XFER_CH, HW_CTRL_XFER_END);
        if (n < 0) {
            rc = (int)n;
            break;
        }
        if (n > 0)
            (void)cache_clean(ptr, (uint32_t)n);
        total += (uint32_t)n;
        if ((uint32_t)n < piece)
            break;
    } while (total < len);

    return rc < 0 ? rc : (int)total;
}

void FM_FtXhPlatform_status(FM_FtXhStatus *out)
{
    ensure_init();
    memset(out, 0, sizeof(*out));

    uint32_t attached = micon_grip_attached() != 0u ? 1u : 0u;
    out->grip_attached = attached;
    if (attached) {
        uint8_t is_vg = 1u;
        uint8_t ready = 0u;
        micon_grip_type_read(&is_vg);
        micon_commgrip_ready_read(&ready);
        out->is_ft_xh = is_vg == 0u ? 1u : 0u;
        out->power_ready = ready != 0u ? 1u : 0u;
    }

    out->stock_transport = linux_transport;
    out->stock_pcie_service = linux_service_flags[0];
    out->stock_local_service = linux_service_flags[1];
    out->stock_pcie_state = network_pcie_state;
    out->stock_net_process = network_ui_status[0];
    out->stock_net_function = network_ui_status[1];
    out->pcie_error = linux_pcie_error;
    out->owned_power = state.owned_power ? 1u : 0u;
    out->owned_pcie = state.owned_pcie ? 1u : 0u;
    out->ch0_open = (state.ch0_handle >= 0 && !state.ch0_desynced) ? 1u : 0u;
    out->attached_stock = (state.attached_stock && !state.ch0_desynced) ? 1u : 0u;
    out->runner_ready = state.runner_ready ? 1u : 0u;
}

int FM_FtXhPlatform_up(uint32_t boot_timeout_ms)
{
    ensure_init();
    if (boot_timeout_ms == 0u)
        boot_timeout_ms = DEFAULT_BOOT_TIMEOUT_MS;

    if (state.ch0_handle >= 0) {
        if (!state.ch0_desynced && !stock_busy_or_active() && pcie_isgc_driver_state != 0u)
            return FM_FTXH_OK;
        /* Stock changed or ch0 desynced after a timeout: require clean down/up. */
        if (state.ch0_desynced)
            return FM_FTXH_ERR_NOT_UP;
        state.ch0_handle = -1;
        state.owned_pcie = 0;
        state.runner_ready = 0;
    }
    if (state.attached_stock) {
        if (!state.ch0_desynced && stock_owns_pcie())
            return FM_FTXH_OK;
        if (state.ch0_desynced)
            return FM_FTXH_ERR_NOT_UP;
        state.attached_stock = 0;
        state.runner_ready = 0;
    }

    if (micon_grip_attached_live() == 0u && micon_grip_attached() == 0u)
        return FM_FTXH_ERR_NO_GRIP;

    uint8_t is_vg = 1u;
    micon_grip_type_read(&is_vg);
    if (is_vg != 0u)
        return FM_FTXH_ERR_NOT_FTXH;

    /* If stock already owns FT-XH PCIe, reuse its /dev/isgc0 under mutex 0xd7. */
    if (stock_owns_pcie()) {
        state.attached_stock = 1;
        state.runner_ready = 0;
        return FM_FTXH_OK;
    }
    if (stock_busy_or_active() || pcie_isgc_driver_state != 0u)
        return FM_FTXH_ERR_STOCK_BUSY;

    uint8_t ready = 0u;
    micon_commgrip_ready_read(&ready);
    if (ready == 0u) {
        micon_commgrip_power_set(1u);
        state.owned_power = 1;
        (void)task_sleep(100u);
        enable_body_pcie_hardware();

        uint32_t waited = 0;
        while (ready == 0u && waited < boot_timeout_ms) {
            if (stock_busy_or_active()) {
                (void)FM_FtXhPlatform_down(DEFAULT_OFF_TIMEOUT_MS);
                return FM_FTXH_ERR_STOCK_BUSY;
            }
            (void)task_sleep(POLL_STEP_MS);
            waited += POLL_STEP_MS;
            micon_commgrip_ready_read(&ready);
        }
        if (ready == 0u) {
            (void)FM_FtXhPlatform_down(DEFAULT_OFF_TIMEOUT_MS);
            return FM_FTXH_ERR_POWER_TIMEOUT;
        }
        (void)task_sleep(POST_READY_SETTLE_MS);
    } else {
        enable_body_pcie_hardware();
    }

    if (stock_busy_or_active()) {
        (void)FM_FtXhPlatform_down(DEFAULT_OFF_TIMEOUT_MS);
        return FM_FTXH_ERR_STOCK_BUSY;
    }

    (void)mmu_map_region_and_clean(pcie_dma_pool_base, PCIE_DMA_POOL_BYTES, PCIE_DMA_POOL_MMU_ATTR);
    if (isgc_rtos_resources_init() != 0 || isgc_rtos_tasks_start() != 0 || pcie_isgc_init() < 0) {
        (void)FM_FtXhPlatform_down(DEFAULT_OFF_TIMEOUT_MS);
        return FM_FTXH_ERR_PCIE_INIT;
    }
    state.owned_pcie = 1;

    int32_t handle = -1;
    for (uint32_t attempt = 0; attempt < OPEN_RETRIES; ++attempt) {
        handle = pcie_isgc_open("/dev/isgc0", 1u);
        if (handle >= 0)
            break;
        (void)task_sleep(OPEN_RETRY_MS);
    }
    if (handle < 0) {
        (void)FM_FtXhPlatform_down(DEFAULT_OFF_TIMEOUT_MS);
        return FM_FTXH_ERR_OPEN_CH0;
    }

    state.ch0_handle = handle;
    state.ch0_desynced = 0;
    state.runner_ready = 0;
    (void)pcie_isgc_set_timeout((uint32_t)handle, 10000u);
    return FM_FTXH_OK;
}

int FM_FtXhPlatform_down(uint32_t off_timeout_ms)
{
    ensure_init();
    if (off_timeout_ms == 0u)
        off_timeout_ms = DEFAULT_OFF_TIMEOUT_MS;

    state.runner_ready = 0;
    state.ch0_desynced = 0;
    if (state.attached_stock) {
        state.attached_stock = 0;
        return FM_FTXH_OK;
    }

    int err = FM_FTXH_OK;
    /* Do not call pcie_isgc_close(0) on /dev/isgc0: pcie0_open.exe keeps ch0 open
     * for the lifetime of FT-XH Linux and never acknowledges BAR0 CLOSE (camera run
     * 2026-12-26 timed out with -0x65 / linux_pcie_error = 0x65). Stock teardown
     * (0x02eedd2c) calls pcie_isgc_deinit() directly, which releases all 32 channel
     * semaphores, MSI vectors, poll timer and driver pool cleanly. */
    state.ch0_handle = -1;

    if (state.owned_pcie) {
        if (pcie_isgc_deinit() < 0)
            err = FM_FTXH_ERR_TEARDOWN;
        pcie_isgc_driver_state = 0u;
        state.owned_pcie = 0;
    }

    if (state.owned_power) {
        disable_body_pcie_hardware();
        micon_commgrip_power_set(0u);
        uint8_t ready = 1u;
        uint32_t waited = 0;
        while (waited < off_timeout_ms) {
            micon_commgrip_ready_read(&ready);
            if (ready == 0u)
                break;
            (void)task_sleep(POLL_STEP_MS);
            waited += POLL_STEP_MS;
        }
        state.owned_power = 0;
        if (ready != 0u && err == FM_FTXH_OK)
            err = FM_FTXH_ERR_POWER_TIMEOUT;
    }

    return err;
}

int FM_FtXhPlatform_ch0Exchange(const char *cmd, uint32_t cmd_len, char *out, uint32_t out_cap,
                                uint32_t *out_len, uint32_t timeout_ms)
{
    ensure_init();
    if (!cmd || cmd_len == 0u || cmd_len > sizeof(dma_tx) - 1u)
        return FM_FTXH_ERR_INVALID;
    if (out_len)
        *out_len = 0;

    if (state.ch0_desynced)
        return FM_FTXH_ERR_NOT_UP;

    if (state.attached_stock) {
        if (!stock_owns_pcie()) {
            state.attached_stock = 0;
            state.runner_ready = 0;
            return FM_FTXH_ERR_NOT_UP;
        }
        memcpy(dma_tx, cmd, cmd_len);
        dma_tx[cmd_len] = '\0';
        memset(dma_rx, 0, sizeof(dma_rx));

        uint32_t rcap = out_cap < sizeof(dma_rx) ? out_cap : (uint32_t)sizeof(dma_rx);
        if (rcap == 0u)
            rcap = 64u;

        if (mutex_take(STOCK_ISGC0_MUTEX, WAIT_FOREVER) != 0)
            return FM_FTXH_ERR_IO;
        int32_t wn = isgc_service_write_framed(0u, dma_tx, cmd_len);
        int32_t rn = -1;
        if (wn == (int32_t)cmd_len)
            rn = isgc_service_read_framed(0u, dma_rx, rcap);
        (void)mutex_release(STOCK_ISGC0_MUTEX);

        if (wn != (int32_t)cmd_len || rn < 0) {
            state.ch0_desynced = 1;
            return FM_FTXH_ERR_IO;
        }
        uint32_t got = (uint32_t)rn;
        if (out && out_cap > 0u) {
            uint32_t copy = got < out_cap ? got : out_cap;
            memcpy(out, dma_rx, copy);
        }
        if (out_len)
            *out_len = got;
        return FM_FTXH_OK;
    }

    if (state.ch0_handle < 0 || !state.owned_pcie || pcie_isgc_driver_state == 0u)
        return FM_FTXH_ERR_NOT_UP;
    if (stock_busy_or_active())
        return FM_FTXH_ERR_STOCK_BUSY;

    memcpy(dma_tx, cmd, cmd_len);
    dma_tx[cmd_len] = '\0';
    dma_marker[0] = 0u;

    /* Framed write: payload then 0-byte end-marker (matches 0x02eed280 + pcie0_open.exe). */
    int wn = direct_transfer(0, (uint32_t)state.ch0_handle, dma_tx, cmd_len, timeout_ms);
    if (wn != (int)cmd_len) {
        state.ch0_desynced = 1;
        return FM_FTXH_ERR_IO;
    }
    if (direct_transfer(0, (uint32_t)state.ch0_handle, dma_marker, 0u, timeout_ms) < 0) {
        state.ch0_desynced = 1;
        return FM_FTXH_ERR_IO;
    }

    /* Framed read: payload then (only if non-empty) 0-byte end-marker (matches 0x02eed0a0). */
    uint32_t rcap = out_cap > 0u && out_cap < sizeof(dma_rx) ? out_cap : (uint32_t)sizeof(dma_rx);
    memset(dma_rx, 0, rcap);
    int rn = direct_transfer(1, (uint32_t)state.ch0_handle, dma_rx, rcap, timeout_ms);
    if (rn < 0) {
        state.ch0_desynced = 1;
        return FM_FTXH_ERR_IO;
    }
    if (rn > 0) {
        if (direct_transfer(1, (uint32_t)state.ch0_handle, dma_marker, 0u, timeout_ms) < 0) {
            state.ch0_desynced = 1;
            return FM_FTXH_ERR_IO;
        }
    }

    uint32_t got = (uint32_t)rn;
    if (out && out_cap > 0u) {
        uint32_t copy = got < out_cap ? got : out_cap;
        memcpy(out, dma_rx, copy);
    }
    if (out_len)
        *out_len = got;
    return FM_FTXH_OK;
}

int FM_FtXhPlatform_formatClockCommand(char *out, uint32_t cap)
{
    static const char PREFIX[] = "ftsys-datetime.sh set ";
    uint8_t cal[6] = {0};
    char formatted[32];
    memset(formatted, 0, sizeof(formatted));
    if (cap < 44u || calendar_read(cal) != 0)
        return -1;
    calendar_format_fields(formatted, cal, 0);
    uint32_t plen = (uint32_t)(sizeof(PREFIX) - 1u);
    uint32_t flen = (uint32_t)strlen(formatted);
    if (plen + flen + 1u > cap)
        return -1;
    memcpy(out, PREFIX, plen);
    memcpy(out + plen, formatted, flen + 1u);
    return (int)(plen + flen);
}

void FM_FtXhPlatform_noteRunnerReady(int ready)
{
    ensure_init();
    state.runner_ready = ready ? 1 : 0;
}

int FM_FtXhPlatform_isRunnerReady(void)
{
    ensure_init();
    return state.runner_ready;
}

int FM_FtXhPlatform_isAttachedStock(void)
{
    ensure_init();
    return state.attached_stock;
}

int FM_FtXhPlatform_channelOpen(uint32_t channel, uint32_t flags)
{
    ensure_init();
    if (!state.owned_pcie || pcie_isgc_driver_state == 0u || stock_busy_or_active())
        return FM_FTXH_ERR_NOT_UP;
    if (channel < MIN_CHANNEL || channel > MAX_CHANNEL)
        return FM_FTXH_ERR_INVALID;

    char dev[16] = "/dev/isgc";
    uint32_t pos = 9u;
    if (channel >= 10u)
        dev[pos++] = (char)('0' + (channel / 10u));
    dev[pos++] = (char)('0' + (channel % 10u));
    dev[pos] = '\0';

    /* Bound the BAR0 OPEN handshake so a missing FT-XH peer cannot hang the worker. */
    (void)pcie_isgc_set_timeout(channel, 5000u);
    int32_t h = pcie_isgc_open(dev, flags ? flags : 1u);
    return h < 0 ? FM_FTXH_ERR_IO : (int)h;
}

int64_t FM_FtXhPlatform_channelRead(int handle, void *buf, uint32_t len, uint32_t timeout_ms)
{
    ensure_init();
    if (!state.owned_pcie || pcie_isgc_driver_state == 0u || stock_busy_or_active())
        return FM_FTXH_ERR_NOT_UP;
    if (handle < (int)MIN_CHANNEL || handle > (int)MAX_CHANNEL || (!buf && len > 0u))
        return FM_FTXH_ERR_INVALID;
    int rc = direct_transfer(1, (uint32_t)handle, buf, len, timeout_ms ? timeout_ms : 10000u);
    return rc < 0 ? FM_FTXH_ERR_IO : (int64_t)rc;
}

int64_t FM_FtXhPlatform_channelWrite(int handle, const void *buf, uint32_t len, uint32_t timeout_ms)
{
    ensure_init();
    if (!state.owned_pcie || pcie_isgc_driver_state == 0u || stock_busy_or_active())
        return FM_FTXH_ERR_NOT_UP;
    if (handle < (int)MIN_CHANNEL || handle > (int)MAX_CHANNEL || (!buf && len > 0u))
        return FM_FTXH_ERR_INVALID;
    int rc = direct_transfer(0, (uint32_t)handle, (void *)buf, len, timeout_ms ? timeout_ms : 10000u);
    return rc < 0 ? FM_FTXH_ERR_IO : (int64_t)rc;
}

int FM_FtXhPlatform_channelClose(int handle)
{
    ensure_init();
    if (!state.owned_pcie || pcie_isgc_driver_state == 0u)
        return FM_FTXH_ERR_NOT_UP;
    if (handle < (int)MIN_CHANNEL || handle > (int)MAX_CHANNEL)
        return FM_FTXH_ERR_INVALID;
    (void)pcie_isgc_set_timeout((uint32_t)handle, 1000u);
    return pcie_isgc_close((uint32_t)handle) < 0 ? FM_FTXH_ERR_IO : FM_FTXH_OK;
}

int FM_FtXhPlatform_channelPoll(int handle, uint32_t timeout_ms)
{
    ensure_init();
    if (!state.owned_pcie || pcie_isgc_driver_state == 0u || stock_busy_or_active())
        return FM_FTXH_ERR_NOT_UP;
    if (handle < (int)MIN_CHANNEL || handle > (int)MAX_CHANNEL)
        return FM_FTXH_ERR_INVALID;
    return wait_channel_pollin((uint32_t)handle, timeout_ms, 0);
}

void FM_FtXhPlatform_setWaitHook(FM_FtXhWaitHook hook)
{
    wait_hook = hook;
}

static uint64_t translate_el1_read(uint64_t address)
{
    uint64_t masked, saved, result;
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #3\n\tmrs %1, par_el1"
                     : "=&r"(masked), "=&r"(saved));
    __asm__ volatile("at s1e1r, %0\n\tisb" : : "r"(address) : "memory");
    __asm__ volatile("mrs %0, par_el1\n\tmsr par_el1, %1\n\tisb\n\tmsr daif, %2"
                     : "=&r"(result)
                     : "r"(saved), "r"(masked)
                     : "memory");
    return result;
}

int FM_FtXhPlatform_memoryReadable(uint64_t address, uint64_t length)
{
    if (length == 0u || address + length < address)
        return 0;
    uint64_t page = address & ~0xffful;
    const uint64_t end = address + length;
    while (page < end) {
        uint64_t par = translate_el1_read(page);
        /* Bit 0 == 1 means translation fault; upper attribute byte 0x00 is device memory. */
        if ((par & 1ul) != 0ul || ((par >> 56) & 0xf0ul) == 0ul)
            return 0;
        if (page > ~0xffful - 0x1000ul)
            break;
        page += 0x1000ul;
    }
    return 1;
}

#define STOCK_FILE_NOT_FOUND 0xbu
#define STOCK_FILE_DCF_REJECTED 0xfu
#define DCIM_TABLE_BYTES (4u + 900u * 9u)

void FM_FtXhPlatform_cardVolumes(uint32_t *slot_a_state, uint32_t *slot_b_state)
{
    if (slot_a_state)
        *slot_a_state = (uint32_t)volume_state(0);
    if (slot_b_state)
        *slot_b_state = (uint32_t)volume_state(1);
}

int FM_FtXhPlatform_cardStat(const char *path, uint64_t *size, uint8_t *attrs)
{
    if (!path || path[0] == '\0')
        return FM_FTXH_ERR_INVALID;
    uint8_t info[0x40] __attribute__((aligned(8)));
    memset(info, 0, sizeof(info));
    uint32_t st = (uint32_t)file_get_information(path, NULL, info);
    if (st != 0u)
        return st == STOCK_FILE_NOT_FOUND ? FM_FTXH_ERR_NOT_FOUND : FM_FTXH_ERR_IO;
    if (size) {
        uint64_t sz = 0;
        memcpy(&sz, info, sizeof(sz));
        *size = sz;
    }
    if (attrs)
        *attrs = info[0x38];
    return FM_FTXH_OK;
}

int FM_FtXhPlatform_cardDcimFolders(uint32_t drive_index, void *scratch, uint32_t scratch_bytes,
                                    char *out, uint32_t out_cap, uint32_t *out_len)
{
    if (out_len)
        *out_len = 0;
    if (drive_index > 1u || !scratch || scratch_bytes < DCIM_TABLE_BYTES || (!out && out_cap > 0u))
        return FM_FTXH_ERR_INVALID;
    memset(scratch, 0, DCIM_TABLE_BYTES);
    uint32_t st = volume_dcim_directory_list_get((int32_t)drive_index, scratch);
    if (st != 0u)
        return FM_FTXH_ERR_IO;

    const uint8_t *tbl = (const uint8_t *)scratch;
    uint32_t pos = 0;
    for (uint32_t i = 0; i < 900u; ++i) {
        const uint8_t *entry = tbl + 4u + i * 9u;
        int8_t flag = (int8_t)entry[0];
        if (flag != 1 && flag != -1)
            continue;
        if (pos + 9u > out_cap)
            break;
        memcpy(out + pos, entry + 1u, 8u);
        pos += 8u;
        out[pos++] = '\n';
    }
    if (out_len)
        *out_len = pos;
    return FM_FTXH_OK;
}

int FM_FtXhPlatform_cardReadOpen(const char *path, FM_FtXhCardFile *file)
{
    if (!path || path[0] == '\0' || !file)
        return FM_FTXH_ERR_INVALID;
    memset(file, 0, sizeof(*file));

    uint32_t h = 0;
    uint32_t st = file_open(path, 0, NULL, &h);
    if (st == 0u) {
        file->handle = h;
        file->is_dcf = 0u;
        file->open = 1u;
        return FM_FTXH_OK;
    }
    if (st == STOCK_FILE_DCF_REJECTED) {
        st = dcf_file_open(path, 0, 0u, 0, NULL, &h);
        if (st == 0u) {
            file->handle = h;
            file->is_dcf = 1u;
            file->open = 1u;
            return FM_FTXH_OK;
        }
    }
    return st == STOCK_FILE_NOT_FOUND ? FM_FTXH_ERR_NOT_FOUND : FM_FTXH_ERR_IO;
}

int FM_FtXhPlatform_cardReadSeek(FM_FtXhCardFile *file, uint64_t offset)
{
    if (!file || !file->open)
        return FM_FTXH_ERR_INVALID;
    uint32_t st = file->is_dcf ? dcf_file_seek(file->handle, offset, 0u, NULL)
                               : file_seek(file->handle, offset, 0u, NULL);
    return st == 0u ? FM_FTXH_OK : FM_FTXH_ERR_IO;
}

int FM_FtXhPlatform_cardRead(FM_FtXhCardFile *file, void *buf, uint32_t len, uint32_t *got)
{
    if (got)
        *got = 0;
    if (!file || !file->open || (!buf && len > 0u))
        return FM_FTXH_ERR_INVALID;
    if (len == 0u)
        return FM_FTXH_OK;

    uint32_t count = 0;
    (void)cache_clean(buf, len);
    uint32_t st = file->is_dcf ? dcf_file_read(buf, len, file->handle, NULL, &count)
                               : file_read(buf, len, file->handle, NULL, &count);
    (void)cache_clean(buf, len);
    if (st != 0u)
        return FM_FTXH_ERR_IO;
    if (got)
        *got = count;
    return FM_FTXH_OK;
}

int FM_FtXhPlatform_cardReadClose(FM_FtXhCardFile *file)
{
    if (!file || !file->open)
        return FM_FTXH_OK;
    uint32_t st = file->is_dcf ? dcf_file_close(file->handle, NULL) : file_close(file->handle, NULL);
    file->open = 0u;
    return st == 0u ? FM_FTXH_OK : FM_FTXH_ERR_IO;
}

int FM_FtXhPlatform_startWorker(void (*entry)(void), void *stack, uint32_t bytes)
{
    const StockTask task = {entry, WORKER_PRIORITY, 0, bytes, stack, 2, "fm_ftxh"};
    const int32_t id = task_create(0, 0, &task);
    if (id <= 0)
        return -1;
    return task_affinity(id, FIRST_CORE) != 0 || task_start((uint32_t)id) != 0 ? -1 : 0;
}

void FM_FtXhPlatform_sleep(uint32_t milliseconds)
{
    (void)task_sleep(milliseconds);
}

uint32_t FM_FtXhPlatform_ticks(void)
{
    uint32_t tick = 0;
    kernel_get_tick(&tick);
    return tick;
}

void FM_FtXhPlatform_keepAwake(void)
{
    if (auto_power_off_timer)
        auto_power_off_restart();
}
