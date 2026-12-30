/* XP5 stage 2. Keep the SD host and boot source in the caller. */
#include "stage2.h"
#include "x70_fatfs_store.h"
#include "mbedtls/sha256.h"
#include <string.h>

/* Single boot core, one FatFs volume. Storage is transient across startup. */
static struct x70_fatfs volume;
static struct x70_fatfs_store files;
static struct x70_ota_manifest slots[2];
static struct x70_ota_state_workspace state;

static int load_stage3(struct x70_ota_store *store, const struct x70_ota_manifest *manifest,
                       void *destination, unsigned int capacity, unsigned int *bytes)
{
    char hash[X70_OTA_HASH_SIZE], path[X70_OTA_PATH_SIZE];
    unsigned char expected[32], actual[32];
    const struct x70_ota_file_ops *ops = store->files;
    uint32_t size;
    void *file;
    if (x70_ota_manifest_hash(manifest, "/boot/fujimod.bin", hash) != 1)
        return X70_OTA_ERROR_MISSING;
    if (x70_ota_hash_digest(hash, expected) || x70_ota_store_path(store, hash, path, sizeof path))
        return X70_OTA_ERROR_HASH;
    int result = ops->size(ops->context, path, &size);
    if (result < 0) return result;
    if (!size || size > capacity) return X70_OTA_ERROR_SIZE;
    result = ops->open(ops->context, path, X70_OTA_OPEN_READ, &file);
    if (result < 0) return result;
    unsigned int offset = 0;
    while (offset < size) {
        int count = ops->read(ops->context, file, (char *)destination + offset, size - offset);
        if (count <= 0 || (unsigned int)count > size - offset) {
            ops->close(ops->context, file);
            return count < 0 ? count : X70_OTA_ERROR_INCOMPLETE;
        }
        offset += (unsigned int)count;
    }
    result = ops->close(ops->context, file);
    if (result < 0) return result;
    if (mbedtls_sha256(destination, size, actual, 0) || memcmp(actual, expected, sizeof actual))
        return X70_OTA_ERROR_HASH;
    *bytes = size;
    return 0;
}

int FM_XP5_select(const struct x70_fatfs_block_device *device, const char *firmware,
                  const struct x70_ota_last_boot *boot, int chained,
                  void *destination, unsigned int capacity, struct FM_XP5_Selection *out)
{
    struct x70_ota_boot_plan plan;
    char folder[FM_OTA_FOLDER_SIZE];
    if (!out) return X70_OTA_ERROR_IO;
    memset(out, 0, sizeof *out);
    out->plan.gen = out->plan.slot = -1;
    if (!device || !device->write || !boot || !destination || !capacity)
        return X70_OTA_ERROR_IO;
    if (FM_OTA_firmwareFolder(firmware, folder)) return X70_OTA_ERROR_NAME;
    if (x70_fatfs_mount(&volume, device)) return X70_OTA_ERROR_IO;
    x70_fatfs_store_init(&files, &volume);
    struct x70_ota_store store = {
        .files = x70_fatfs_store_ops(&files), .base = "", .firmware = firmware,
    };
    int result = x70_ota_boot_plan(&store, &slots[0], &slots[1], &state,
                                   "FM_XP5.BIN", 0, chained, boot, &plan);
    if (!result && plan.stage2_action != X70_OTA_STAGE2_CHAIN) {
        if (plan.gen < 0 || (unsigned int)plan.slot > 1)
            result = X70_OTA_ERROR_MISSING;
        else {
            result = load_stage3(&store, &slots[plan.slot], destination, capacity, &out->bytes);
            if (!result) out->manifest = &slots[plan.slot];
        }
    }
    x70_fatfs_unmount(&volume);
    if (!result) out->plan = plan;
    return result;
}
