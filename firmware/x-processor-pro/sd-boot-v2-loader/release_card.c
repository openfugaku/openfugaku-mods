#include "release_card.h"
#include <string.h>

#include "rom_bindings.generated.h"
#include "x70_fatfs_store.h"
#include "fm_sd_fatfs.h"

static struct FM_SDHost sd;
static struct x70_fatfs fatfs __attribute__((aligned(512)));
static struct x70_fatfs_block_device device;
static struct x70_fatfs_store files;
static struct x70_ota_store release_store;
static int mounted;
static struct x70_ota_manifest a, b;
static struct x70_ota_state_workspace workspace;

static void delay(void *context, uint32_t units)
{
    (void)context;
    while (units--)
        __asm__ volatile("nop" ::: "memory");
}

static void restore_default_speed(void)
{
    if (FM_SDHost_default_speed(&sd) != FM_SD_OK) {
        /* Stock must not inherit an unverified clock or card function. */
        for (;;)
            __asm__ volatile("wfi");
    }
}

struct patch_reader {
    uintptr_t staging;
    uint32_t size;
    struct fm_boot_patch_crc *crc;
};

static void check_received(void *context, const void *data, uint32_t bytes)
{
    const struct patch_reader *reader = context;
    uint32_t offset = reader->crc->length;
    /* FAT metadata and the bounced final partial sector land elsewhere.
     * Only accept coherent data that extends the verified file prefix. */
    if ((uintptr_t)data == reader->staging + offset && bytes <= reader->size - offset)
        fm_boot_patch_crc_feed(reader->crc, data, bytes);
}

static int read_patch(struct x70_ota_store *store, const struct x70_ota_manifest *manifest,
                      void *staging, uint32_t capacity, uint32_t *length,
                      struct fm_boot_patch_crc *crc, uint32_t variant)
{
    char hash[X70_OTA_HASH_SIZE], path[X70_OTA_PATH_SIZE];
    uint32_t received;
    FIL file;
    if (variant > 2u)
        return X70_OTA_ERROR_FORMAT;
    const char *key = (variant == 1u) ? "/firmware-d1.patch"
                    : (variant == 2u) ? "/firmware-d2.patch"
                    : "/firmware.patch";
    if (x70_ota_manifest_hash(manifest, key, hash) != 1)
        return X70_OTA_ERROR_FORMAT;
    int result = x70_ota_store_path(store, hash, path, sizeof path);
    if (result != 0)
        return result;
    FRESULT status = f_open(&file, path, FA_READ);
    if (status == FR_NO_FILE || status == FR_NO_PATH)
        return X70_OTA_ERROR_MISSING;
    if (status != FR_OK)
        return X70_OTA_ERROR_IO;
    FSIZE_t size = f_size(&file);
    if (!size || size > capacity) {
        (void)f_close(&file);
        return X70_OTA_ERROR_SIZE;
    }
    /* Keep the ROM's clock parent. Its default divider is /10, so /6
     * stays below the SD high-speed limit. Restrict the switch to patch
     * reads: release selection and state writes use the default clock. */
    int fast = FM_SDHost_high_speed(&sd, 0x0300u, 0, 0) == FM_SD_OK;
    if (!fast)
        restore_default_speed();
    struct patch_reader reader = {(uintptr_t)staging, size, crc};
    fm_boot_patch_crc_start(crc);
    sd.received_context = &reader;
    sd.received = check_received;
    status = x70_fatfs_read(&file, staging, size, &received);
    sd.received = 0;
    sd.received_context = 0;
    if (fast)
        restore_default_speed();
    FRESULT closed = f_close(&file);
    if (status != FR_OK || closed != FR_OK)
        return X70_OTA_ERROR_IO;
    if (received != size)
        return X70_OTA_ERROR_INCOMPLETE;
    *length = received;
    return 0;
}

int xpp_release_card_read_patch(const char *firmware, void *staging,
                                uint32_t capacity, uint32_t *length,
                                struct x70_ota_boot_plan *plan, struct fm_boot_patch_crc *crc,
                                uint32_t variant)
{
    const struct x70_ota_last_boot boot = { .stage1 = X70_OTA_STAGE1_SD_CARD };
    *length = 0;

    /* The shared adoption path addresses sectors, so require the ROM to
     * have identified a block-addressed card. */
    if (!(*(const volatile uint8_t *)(uintptr_t)XPP_ROM_SD_CARD_FLAGS & 1u))
        return X70_OTA_ERROR_IO;

    /* Agate leaves SD0 routed and its card clock at 0x0507. Keep the
     * ROM's parent and default-speed divider. Only adopt a powered card. */
    if (FM_SDHost_configure(&sd, XPP_ROM_SD_HOST, 0x0500u, 0x0500u, 100000u, delay, 0)
            != FM_SD_OK ||
        FM_SDHost_adopt(&sd) != FM_SD_OK ||
        FM_SDHost_adopted_device(&sd, &device) != FM_SD_OK ||
        x70_fatfs_mount(&fatfs, &device) != 0)
        return X70_OTA_ERROR_IO;

    x70_fatfs_store_init(&files, &fatfs);
    mounted = 1;
    release_store = (struct x70_ota_store){
        .files = x70_fatfs_store_ops(&files), .base = "", .firmware = firmware,
        .reuse_confirmed_boot = 1,
    };
    int result = x70_ota_boot_plan(&release_store, &a, &b, &workspace, 0, 0, 0, &boot, plan);
    if (result == 0 && plan->gen >= 0)
        result = read_patch(&release_store, plan->slot ? &b : &a, staging, capacity, length, crc, variant);
    return result;
}

void xpp_release_card_close(const struct x70_ota_boot_plan *plan, const char *error)
{
    if (!mounted)
        return;
    if (error && plan->gen >= 0 && plan->slot >= 0) {
        struct x70_ota_state state;
        if (x70_ota_state_read(&release_store, &state, &workspace) == 1 &&
            state.last_boot.present &&
            (state.last_boot.result == X70_OTA_BOOT_RUNNING ||
             state.last_boot.result == X70_OTA_BOOT_CONFIRMED) &&
            state.last_boot.slot == plan->slot && state.last_boot.gen == plan->gen &&
            state.last_boot.attempt == plan->release_attempts) {
            size_t length = strlen(error);
            if (length >= sizeof state.last_boot.error)
                length = sizeof state.last_boot.error - 1;
            memcpy(state.last_boot.error, error, length);
            state.last_boot.error[length] = 0;
            state.last_boot.result = X70_OTA_BOOT_PATCH_REFUSED;
            (void)x70_ota_state_write(&release_store, &state);
        }
    }
    x70_fatfs_unmount(&fatfs);
    mounted = 0;
}
