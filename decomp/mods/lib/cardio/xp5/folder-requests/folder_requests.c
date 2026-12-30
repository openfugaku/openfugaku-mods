#include "x70mod.h"
#include "api.h"
#include "../include/fm_cardio_xp5_storage.h"

/* Directory requests: stock's own queued wrappers, which post the open, read and close to the storage
 * task and wait for its answer on the caller's task wakeup. The handle is stock's public value, not a
 * raw descriptor. */
int FM_CardioXp5_openFolder(const char *path, unsigned int *folder)
{
    return stock_dir_open(path, folder);
}

int FM_CardioXp5_readFolder(unsigned int folder, void *entry)
{
    return stock_dir_read(folder, entry);
}

int FM_CardioXp5_closeFolder(unsigned int folder)
{
    return stock_dir_close(folder);
}
