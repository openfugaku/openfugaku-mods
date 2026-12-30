/* x70_ota_file_ops over a mounted FatFs volume, with caller-owned handles. */
#ifndef X70_FATFS_STORE_H
#define X70_FATFS_STORE_H

#include "x70_fatfs.h"
#include "x70_ota_store.h"

#ifndef X70_FATFS_STORE_HANDLES
#define X70_FATFS_STORE_HANDLES 4
#endif

struct x70_fatfs_store_file {
    FIL file;
    unsigned int used;
};

struct x70_fatfs_store {
    struct x70_fatfs *volume;
    struct x70_ota_file_ops ops;
    struct x70_fatfs_store_file files[X70_FATFS_STORE_HANDLES];
};

void x70_fatfs_store_init(struct x70_fatfs_store *store,
                          struct x70_fatfs *volume);
const struct x70_ota_file_ops *x70_fatfs_store_ops(
    struct x70_fatfs_store *store);

#endif
