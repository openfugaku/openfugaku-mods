/* A folder listed with stock's directory functions, on the worker. */
#include "x70mod.h"
#include "api.h"
#include "../include/fm_cardio_xp5_storage.h"

int FM_CardioXp5_openFolder(const char *path, unsigned int *folder)
{
    int directory = -1, status = fs_dir_open(path, &directory);
    *folder = (unsigned int)directory;
    return status;
}

int FM_CardioXp5_readFolder(unsigned int folder, void *entry)
{
    return fs_dir_read(FM_CardioXp5_drive(), (int)folder, entry);
}

int FM_CardioXp5_closeFolder(unsigned int folder)
{
    return fs_dir_close((int)folder);
}
