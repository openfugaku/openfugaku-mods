/* The release store of a running camera; see x70_ota_running_store.h. */
#include "x70_ota_running_store.h"

#include <string.h>

void x70_ota_running_store_init(struct x70_ota_store *store,
                                const struct x70_ota_file_ops *files,
                                const struct x70_ota_sha256 *sha256,
                                const char *base, const char *firmware)
{
    memset(store, 0, sizeof *store);
    store->files = files;
    store->sha256 = sha256;
    store->base = base;
    store->firmware = firmware;
    store->reuse_confirmed_boot = 1;
}
