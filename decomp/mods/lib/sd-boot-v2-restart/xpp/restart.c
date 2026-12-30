#include "fm_xpp_restart.h"

#include <stdint.h>
#include <string.h>

#include "fm_xpp_loader_stamp.h"
#include "handoff.h"
#include "redirect.h"
#include "reload.h"
#include "fm_cardio.h"
#include "x70_checksum.h"
#include "x70_ota_store.h"
#include "xpp_cache_va.h"

extern const unsigned char xpp_restart_release_record[];
extern volatile unsigned char ui_mode, ui_mode_pending;
extern int cfgstore_get8_wrapper(unsigned int index);
extern int dispatch_delay_request(int milliseconds);
extern int sys_submit_power_off_request(const unsigned int words[3]);

enum { RESTART_IDLE_WAIT_MS = 5000, RESTART_IDLE_POLL_MS = 10 };

volatile uint32_t fm_xpp_restart_gate __attribute__((aligned(64)));
struct fm_xpp_sd_handoff fm_xpp_restart_sync;
uint32_t fm_xpp_restart_peer_bytes;

struct restart_image {
    unsigned char core0[FM_XPP_SD_RELOAD_STATE - FM_XPP_SD_RELOAD_MASTER];
    struct fm_xpp_sd_reload state;
    unsigned char gap[FM_XPP_SD_HANDOFF_MASTER_BYTES -
        (FM_XPP_SD_RELOAD_STATE - FM_XPP_SD_RELOAD_MASTER) - sizeof(struct fm_xpp_sd_reload)];
    unsigned char core1[FM_XPP_SD_RELOAD_MASTER - FM_XPP_SD_RELOAD_PEER];
};
struct restart_image fm_xpp_restart_staging __attribute__((aligned(64)));
_Static_assert(offsetof(struct restart_image, core1) == FM_XPP_SD_HANDOFF_MASTER_BYTES,
               "staged core 1 offset must match the handoff");

static int suspend_allowed(unsigned int epoch)
{
    unsigned int mode = ui_mode;
    if (mode < 3 || mode > 6 || ui_mode_pending || FM_Cardio_mediaEpoch() != epoch)
        return 0;
    /* Interval and scheduled wake must be idle so the native request leaves
     * storage and the controller in the verified shutdown sequence. */
    for (unsigned int index = 0x3b2; index <= 0x3b6; ++index)
        if (cfgstore_get8_wrapper(index) != 0)
            return 0;
    return 1;
}

static int card_idle(void)
{
    return !FM_Cardio_busy() && FM_Cardio_ready() && !FM_Cardio_stockBusy();
}

static int wait_card_idle(unsigned int epoch)
{
    /* Closing our loader read restarts the stock media quiet timer. Wait
     * for the same checks used before shutdown, without bypassing them. */
    for (unsigned int elapsed = 0; ; elapsed += RESTART_IDLE_POLL_MS) {
        if (fm_xpp_restart_gate || !suspend_allowed(epoch))
            return 0;
        if (card_idle())
            return 1;
        if (elapsed >= RESTART_IDLE_WAIT_MS || dispatch_delay_request(RESTART_IDLE_POLL_MS))
            return 0;
    }
}

static int check_loader(const struct x70_ota_file_ops *files,
                        const struct fm_xpp_loader_stamp *stamp,
                        void *buffer, unsigned int capacity)
{
    uint32_t bytes, offset = 0, crc = 0;
    int status = 0;
    void *handle;
    if (files->size(files->context, "FFBOOT.BIN", &bytes) || bytes != stamp->bytes ||
        files->open(files->context, "FFBOOT.BIN", X70_OTA_OPEN_READ, &handle))
        return FM_XPP_RESTART_LOADER_CHANGED;
    while (offset < bytes) {
        unsigned int count = bytes - offset;
        if (count > capacity)
            count = capacity;
        int got = files->read(files->context, handle, buffer, count);
        if (got <= 0 || (unsigned int)got > count) {
            status = FM_XPP_RESTART_LOADER_CHANGED;
            break;
        }
        crc = x70_crc32_update(crc, buffer, (unsigned int)got);
        offset += (unsigned int)got;
    }
    if (files->close(files->context, handle) || crc != stamp->crc32)
        status = FM_XPP_RESTART_LOADER_CHANGED;
    return status;
}

int FM_XppRestart_request(const struct x70_ota_store *store, void *buffer,
                          unsigned int capacity)
{
    const unsigned int request[3] = {0x86, 0, 0};
    struct fm_stage2_boot_record record;
    struct fm_xpp_loader_stamp stamp;
    unsigned int epoch, core0, core1;
    int status;

    if (!store || !store->files || !store->firmware || !buffer || !capacity)
        return FM_XPP_RESTART_UNAVAILABLE;
    memcpy(&record, xpp_restart_release_record, sizeof record);
    memcpy(&stamp, xpp_restart_release_record + FM_XPP_LOADER_STAMP_OFFSET, sizeof stamp);
    if (!fm_stage2_record_valid(&record, store->firmware) ||
        stamp.magic != FM_XPP_LOADER_STAMP_MAGIC || !fm_xpp_loader_size_valid(stamp.bytes) ||
        stamp.release_check != record.check ||
        stamp.check != fm_xpp_loader_stamp_check(stamp.bytes, stamp.crc32, stamp.release_check))
        return FM_XPP_RESTART_UNAVAILABLE;
    epoch = FM_Cardio_mediaEpoch();
    if (!wait_card_idle(epoch))
        return FM_XPP_RESTART_BUSY;
    status = check_loader(store->files, &stamp, buffer, capacity);
    if (status)
        return status;
    if (!wait_card_idle(epoch))
        return FM_XPP_RESTART_BUSY;

    core0 = (uintptr_t)fm_xpp_sd_reload_end - (uintptr_t)fm_xpp_sd_reload_start;
    core1 = (uintptr_t)fm_xpp_sd_reload_peer_end - (uintptr_t)fm_xpp_sd_reload_peer_start;
    if (!core0 || core0 > sizeof fm_xpp_restart_staging.core0 || (core0 & 3u) ||
        !core1 || core1 > sizeof fm_xpp_restart_staging.core1 || (core1 & 3u))
        return FM_XPP_RESTART_UNAVAILABLE;
    if (!__sync_bool_compare_and_swap(&fm_xpp_restart_gate, 0, FM_XPP_SD_RESTART_PREPARING))
        return FM_XPP_RESTART_BUSY;

    memset(&fm_xpp_restart_staging, 0, sizeof fm_xpp_restart_staging);
    memset(&fm_xpp_restart_sync, 0, sizeof fm_xpp_restart_sync);
    memcpy(fm_xpp_restart_staging.core0, fm_xpp_sd_reload_start, core0);
    memcpy(fm_xpp_restart_staging.core1, fm_xpp_sd_reload_peer_start, core1);
    fm_xpp_restart_staging.state.size = stamp.bytes;
    fm_xpp_restart_staging.state.crc32 = stamp.crc32;
    fm_xpp_restart_peer_bytes = core1;
    xpp_cache_clean_va(&fm_xpp_restart_staging, sizeof fm_xpp_restart_staging);
    xpp_cache_clean_va(&fm_xpp_restart_sync, sizeof fm_xpp_restart_sync);
    xpp_cache_clean_va(&fm_xpp_restart_peer_bytes, sizeof fm_xpp_restart_peer_bytes);
    if (!suspend_allowed(epoch) || !card_idle()) {
        fm_xpp_restart_gate = 0;
        return FM_XPP_RESTART_BUSY;
    }
    fm_xpp_restart_gate = FM_XPP_SD_RESTART_ARMED;
    xpp_cache_clean_va((const void *)&fm_xpp_restart_gate, sizeof fm_xpp_restart_gate);
    if (sys_submit_power_off_request(request) == 0)
        return 0;
    if (__sync_bool_compare_and_swap(&fm_xpp_restart_gate, FM_XPP_SD_RESTART_ARMED, 0))
        xpp_cache_clean_va((const void *)&fm_xpp_restart_gate, sizeof fm_xpp_restart_gate);
    return FM_XPP_RESTART_REJECTED;
}
