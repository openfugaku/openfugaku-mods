/* The release's trust bundle, read through the update store's file operations. */
#include "fm_tls_roots.h"
#include "x70_lifetime.h"

/* One slot holds no release: never written, or a torn commit left it
 * unparsable. The manifest reader clears the slot's parsed flag, so the
 * selection ignores it and the other slot still names the running release. */
static int read_slot(struct x70_ota_store *store, int slot,
                     struct x70_ota_manifest *manifest)
{
    int result = x70_ota_manifest_read(store, slot, manifest);
    if (result == X70_OTA_ERROR_MISSING || result == X70_OTA_ERROR_FORMAT)
        return 0;
    return result < 0 ? result : 0;
}

/* The hash the running release's manifest gives `release_path`. Both slots'
 * manifests are about 21 KiB together, more than a task's stack can lend, so
 * they are one allocation that lives only for the selection: it is freed
 * before this returns, on every path, and before the caller allocates the
 * bundle. */
static int release_hash(struct x70_ota_store *store, const char *release_path,
                        char hash[X70_OTA_HASH_SIZE])
{
    struct x70_ota_manifest *slots = x70_malloc(2u * sizeof *slots);
    const struct x70_ota_manifest *selected;
    int result;

    if (!slots) return X70_OTA_ERROR_SPACE;
    result = read_slot(store, 0, &slots[0]);
    if (!result) result = read_slot(store, 1, &slots[1]);
    if (!result) {
        if (x70_ota_manifest_select(&slots[0], &slots[1], &selected) < 0)
            result = X70_OTA_ERROR_IO;
        else if (!selected)
            result = X70_OTA_ERROR_STATE;
        else {
            result = x70_ota_manifest_hash(selected, release_path, hash);
            if (!result) result = X70_OTA_ERROR_MISSING;
            else if (result > 0) result = 0;
        }
    }
    x70_free(slots);
    return result;
}

int FM_TlsRoots__read(struct x70_ota_store *store, const char *release_path,
                      char **pem, unsigned int *size)
{
    const struct x70_ota_file_ops *ops;
    char hash[X70_OTA_HASH_SIZE];
    char path[X70_OTA_PATH_SIZE];
    uint32_t bytes = 0;
    char *data;
    int length = 0;
    int result;

    if (!pem || !size || !release_path || !store)
        return X70_OTA_ERROR_IO;
    ops = store->files;
    if (!ops || !ops->size)
        return X70_OTA_ERROR_IO;
    result = release_hash(store, release_path, hash);
    if (result) return result;
    result = x70_ota_store_path(store, hash, path, sizeof path);
    if (result) return result;
    result = ops->size(ops->context, path, &bytes);
    if (result == X70_OTA_ERROR_MISSING) return X70_OTA_ERROR_INCOMPLETE;
    if (result) return result < 0 ? result : X70_OTA_ERROR_IO;
    /* The file read takes its capacity as an int and keeps one byte free for
     * the terminator. */
    if (bytes > 0x7ffffffeu) return X70_OTA_ERROR_SIZE;
    data = x70_malloc(bytes + 1u);
    if (!data) return X70_OTA_ERROR_SPACE;
    result = x70_ota_file_read(store, path, data, (int) (bytes + 1u), &length);
    if (result < 0) {
        x70_free(data);
        return result;
    }
    if ((uint32_t) length != bytes) {
        x70_free(data);
        return X70_OTA_ERROR_SIZE;
    }
    data[length] = 0;
    *pem = data;
    *size = bytes;
    return 0;
}

void FM_TlsRoots__free(char *pem)
{
    x70_free(pem);
}
