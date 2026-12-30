#ifndef FM_TEST_MEMORY_FILES_H
#define FM_TEST_MEMORY_FILES_H

/* What the host checks of this library share: CHECK and a file system in memory. */
#include "x70_ota_store.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition) do { \
    if (!(condition)) { \
        printf("FAIL %s:%d: %s\n", __func__, __LINE__, #condition); \
        ++failures; \
    } \
} while (0)

/* A flat in-memory file system: enough for the replace helper. */
#define FILES 6
static struct memory_file {
    char path[X70_OTA_PATH_SIZE];
    char data[X70_OTA_MANIFEST_SIZE];
    unsigned int size;
    int used;
} files[FILES];
static struct memory_handle {
    struct memory_file *file;
    unsigned int offset;
} handles[FILES];
static int fail_reads;
/* Changes to the SD card left before the power goes; -1 while it stays on. */
static int power_left = -1;

static int powered(void)
{
    if (power_left > 0) --power_left;
    else if (!power_left) return 0;
    return 1;
}

static struct memory_file *find(const char *path)
{
    int index;
    for (index = 0; index < FILES; ++index)
        if (files[index].used && !strcmp(files[index].path, path)) return &files[index];
    return 0;
}

static int memory_open(void *context, const char *path, int mode, void **file)
{
    struct memory_file *entry = find(path);
    int index;
    (void)context;
    if (mode == X70_OTA_OPEN_READ ? fail_reads || !power_left : !powered()) return X70_OTA_ERROR_IO;
    if (!entry) {
        if (mode == X70_OTA_OPEN_READ) return X70_OTA_ERROR_MISSING;
        for (index = 0; index < FILES && files[index].used; ++index) {}
        if (index == FILES) return X70_OTA_ERROR_SPACE;
        entry = &files[index];
        memset(entry, 0, sizeof *entry);
        entry->used = 1;
        strcpy(entry->path, path);
    }
    if (mode == X70_OTA_OPEN_WRITE) entry->size = 0;
    for (index = 0; index < FILES && handles[index].file; ++index) {}
    if (index == FILES) return X70_OTA_ERROR_SPACE;
    handles[index].file = entry;
    handles[index].offset = mode == X70_OTA_OPEN_APPEND ? entry->size : 0;
    *file = &handles[index];
    return 0;
}

static int memory_read(void *context, void *file, void *data, unsigned int length)
{
    struct memory_handle *handle = file;
    unsigned int left = handle->file->size - handle->offset;
    (void)context;
    if (length > left) length = left;
    memcpy(data, handle->file->data + handle->offset, length);
    handle->offset += length;
    return (int)length;
}

static int memory_write(void *context, void *file, const void *data, unsigned int length)
{
    struct memory_handle *handle = file;
    (void)context;
    if (!powered()) return X70_OTA_ERROR_IO;
    if (handle->offset + length > sizeof handle->file->data) return X70_OTA_ERROR_SPACE;
    if (!power_left) length /= 2;       /* the write the power cut */
    memcpy(handle->file->data + handle->offset, data, length);
    handle->offset += length;
    if (handle->offset > handle->file->size) handle->file->size = handle->offset;
    return 0;
}

static int memory_sync(void *context, void *file)
{
    (void)context;
    (void)file;
    return 0;
}

static int memory_close(void *context, void *file)
{
    struct memory_handle *handle = file;
    (void)context;
    handle->file = 0;
    return 0;
}

static int memory_rename(void *context, const char *from, const char *to)
{
    struct memory_file *entry = find(from);
    (void)context;
    if (!powered()) return X70_OTA_ERROR_IO;
    if (!entry) return X70_OTA_ERROR_MISSING;
    if (find(to)) return X70_OTA_ERROR_EXISTS;
    strcpy(entry->path, to);
    return 0;
}

static int memory_remove(void *context, const char *path)
{
    struct memory_file *entry = find(path);
    (void)context;
    if (!powered()) return X70_OTA_ERROR_IO;
    if (!entry) return X70_OTA_ERROR_MISSING;
    entry->used = 0;
    return 0;
}

static int memory_list(void *context, const char *path, struct x70_ota_dirent *entries,
                       unsigned int capacity)
{
    (void)context;
    (void)path;
    (void)entries;
    (void)capacity;
    return 0;
}

static int memory_size(void *context, const char *path, uint32_t *size)
{
    struct memory_file *entry = find(path);
    (void)context;
    if (!entry) return X70_OTA_ERROR_MISSING;
    *size = entry->size;
    return 0;
}

static const struct x70_ota_file_ops memory_ops = {
    0, memory_open, memory_read, memory_write, memory_sync, memory_close,
    memory_rename, memory_remove, memory_list, memory_size,
};

static void put(const char *path, const char *text)
{
    void *file;
    CHECK(memory_open(0, path, X70_OTA_OPEN_WRITE, &file) == 0);
    CHECK(memory_write(0, file, text, (unsigned int)strlen(text)) == 0);
    memory_close(0, file);
}

#endif
