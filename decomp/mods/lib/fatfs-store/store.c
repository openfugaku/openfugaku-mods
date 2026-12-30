/* Atomic-store file operations over the one mounted FatFs volume. */
#include "x70_fatfs_store.h"

#include <string.h>

#define FAT_ATTRIBUTE_VOLUME 0x08

static int error_of(FRESULT result)
{
    if (result == FR_OK) return 0;
    if (result == FR_NO_FILE || result == FR_NO_PATH) return X70_OTA_ERROR_MISSING;
    if (result == FR_EXIST) return X70_OTA_ERROR_EXISTS;
    return X70_OTA_ERROR_IO;
}

static int make_parents(const char *path)
{
    char copy[X70_OTA_PATH_SIZE + 1];
    unsigned int length, index, start = 1;
    if (!path || !*path) return 0;
    length = (unsigned int)strlen(path);
    if (length > X70_OTA_PATH_SIZE) return X70_OTA_ERROR_SPACE;
    memcpy(copy, path, length + 1);
    if (length >= 2 && copy[1] == ':') start = 3;
    for (index = start; index < length; ++index) {
        FRESULT result;
        if (copy[index] != '/') continue;
        copy[index] = 0;
        result = f_mkdir(copy);
        copy[index] = '/';
        if (result != FR_OK && result != FR_EXIST)
            return error_of(result);
    }
    return 0;
}

static struct x70_fatfs_store_file *find_file(struct x70_fatfs_store *store,
                                               void *file)
{
    unsigned int index;
    for (index = 0; index < X70_FATFS_STORE_HANDLES; ++index)
        if (store->files[index].used && &store->files[index] == file)
            return &store->files[index];
    return 0;
}

static struct x70_fatfs_store_file *free_file(struct x70_fatfs_store *store)
{
    unsigned int index;
    for (index = 0; index < X70_FATFS_STORE_HANDLES; ++index)
        if (!store->files[index].used) return &store->files[index];
    return 0;
}

static int store_open(void *context, const char *path, int mode, void **file)
{
    struct x70_fatfs_store *store = context;
    struct x70_fatfs_store_file *entry;
    FRESULT result;
    BYTE flags;
    if (!store || !store->volume || !path || !file) return X70_OTA_ERROR_IO;
    if (mode != X70_OTA_OPEN_READ && mode != X70_OTA_OPEN_WRITE
            && mode != X70_OTA_OPEN_APPEND)
        return X70_OTA_ERROR_IO;
    *file = 0;
    entry = free_file(store);
    if (!entry) return X70_OTA_ERROR_IO;
    if (mode == X70_OTA_OPEN_READ) {
        flags = FA_READ;
    } else {
        int parents = make_parents(path);
        if (parents < 0) return parents;
        if (mode == X70_OTA_OPEN_WRITE)
            flags = FA_WRITE | FA_CREATE_ALWAYS;
        else
            flags = FA_WRITE | FA_OPEN_ALWAYS;
    }
    result = f_open(&entry->file, path, flags);
    if (result != FR_OK) return error_of(result);
    if (mode == X70_OTA_OPEN_APPEND) {
        result = f_lseek(&entry->file, f_size(&entry->file));
        if (result != FR_OK) {
            (void)f_close(&entry->file);
            return error_of(result);
        }
    }
    entry->used = 1;
    *file = entry;
    return 0;
}

static int store_read(void *context, void *file, void *data, unsigned int length)
{
    struct x70_fatfs_store *store = context;
    struct x70_fatfs_store_file *entry = find_file(store, file);
    uint32_t received = 0;
    int result;
    if (!entry || (!data && length)) return X70_OTA_ERROR_IO;
    result = x70_fatfs_read(&entry->file, data, length, &received);
    return result == FR_OK ? (int)received : error_of(result);
}

static int store_write(void *context, void *file, const void *data,
                       unsigned int length)
{
    struct x70_fatfs_store *store = context;
    struct x70_fatfs_store_file *entry = find_file(store, file);
    const BYTE *cursor = data;
    if (!entry || (!data && length)) return X70_OTA_ERROR_IO;
    while (length) {
        UINT written = 0;
        FRESULT result = f_write(&entry->file, cursor, length, &written);
        if (result != FR_OK) return error_of(result);
        if (!written) return X70_OTA_ERROR_IO;
        cursor += written;
        length -= written;
    }
    return 0;
}

static int store_sync(void *context, void *file)
{
    struct x70_fatfs_store *store = context;
    struct x70_fatfs_store_file *entry = find_file(store, file);
    return entry ? error_of(f_sync(&entry->file)) : X70_OTA_ERROR_IO;
}

static int store_close(void *context, void *file)
{
    struct x70_fatfs_store *store = context;
    struct x70_fatfs_store_file *entry = find_file(store, file);
    FRESULT result;
    if (!entry) return X70_OTA_ERROR_IO;
    result = f_close(&entry->file);
    entry->used = 0;
    return error_of(result);
}

static int store_rename(void *context, const char *from, const char *to)
{
    (void)context;
    if (!from || !to) return X70_OTA_ERROR_IO;
    return error_of(f_rename(from, to));
}

static int store_remove(void *context, const char *path)
{
    (void)context;
    if (!path) return X70_OTA_ERROR_IO;
    return error_of(f_unlink(path));
}

static int store_list(void *context, const char *path,
                      struct x70_ota_dirent *entries, unsigned int capacity)
{
    DIR directory;
    FILINFO info;
    FRESULT result;
    unsigned int total = 0;
    (void)context;
    if (!entries && capacity) return X70_OTA_ERROR_IO;
    result = f_opendir(&directory, path && *path ? path : "/");
    if (result != FR_OK) return error_of(result);
    for (;;) {
        result = f_readdir(&directory, &info);
        if (result != FR_OK) {
            (void)f_closedir(&directory);
            return error_of(result);
        }
        if (!info.fname[0]) break;
        if (!strcmp(info.fname, ".") || !strcmp(info.fname, "..")) continue;
        if (info.fattrib & FAT_ATTRIBUTE_VOLUME) continue;
        if (strlen(info.fname) >= X70_OTA_DIRENT_NAME) continue;
        if (total < capacity) {
            strcpy(entries[total].name, info.fname);
            entries[total].directory = (unsigned char)((info.fattrib & AM_DIR) != 0);
        }
        ++total;
    }
    (void)f_closedir(&directory);
    return (int)total;
}

static int store_size(void *context, const char *path, uint32_t *size)
{
    FILINFO info;
    FRESULT result;
    (void)context;
    if (!path || !size) return X70_OTA_ERROR_IO;
    result = f_stat(path, &info);
    if (result != FR_OK) return error_of(result);
    if (info.fattrib & AM_DIR) return X70_OTA_ERROR_IO;
    *size = (uint32_t)info.fsize;
    return 0;
}

void x70_fatfs_store_init(struct x70_fatfs_store *store,
                          struct x70_fatfs *volume)
{
    unsigned int index;
    if (!store) return;
    memset(store, 0, sizeof *store);
    store->volume = volume;
    store->ops = (struct x70_ota_file_ops)X70_OTA_FILE_OPS(store);
    for (index = 0; index < X70_FATFS_STORE_HANDLES; ++index)
        store->files[index].used = 0;
}

const struct x70_ota_file_ops *x70_fatfs_store_ops(
    struct x70_fatfs_store *store)
{
    return store ? &store->ops : 0;
}
