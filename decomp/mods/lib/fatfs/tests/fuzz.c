/* Randomized FatFs operations against a host model of every file.
 *
 * usage: fatfs-fuzz IMAGE SEED OPERATIONS
 * The image is loaded into memory, mutated through FatFs and written back so
 * the caller can run fsck_msdos on it. Every read is compared with the model,
 * through f_read and through x70_fatfs_read. */
#include "x70_fatfs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NAMES 24
#define MAX_FILE (3u << 20)

static uint8_t *disk;
static uint32_t disk_sectors;
static uint64_t random_state;

static int disk_read(void *context, uint32_t lba, uint32_t sectors, void *data)
{
    (void)context;
    if (lba > disk_sectors || sectors > disk_sectors - lba) return -1;
    memcpy(data, disk + (size_t)lba * 512, (size_t)sectors * 512);
    return 0;
}

static int disk_write(void *context, uint32_t lba, uint32_t sectors, const void *data)
{
    (void)context;
    if (lba > disk_sectors || sectors > disk_sectors - lba) return -1;
    memcpy(disk + (size_t)lba * 512, data, (size_t)sectors * 512);
    return 0;
}

static int disk_sync(void *context) { (void)context; return 0; }

static uint32_t next(void)
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 7;
    random_state ^= random_state << 17;
    return (uint32_t)(random_state >> 11);
}

struct model {
    int present;
    uint32_t size;
    uint8_t *data;
};

static struct model files[NAMES];
static char paths[NAMES][32];
static uint32_t cluster_bytes;
static unsigned long operation;

static void fail(const char *what, int result)
{
    fprintf(stderr, "FAIL op %lu: %s (%d)\n", operation, what, result);
    exit(1);
}

/* Sizes and offsets cluster around sector and cluster edges. */
static uint32_t edge(uint32_t limit)
{
    uint32_t base, value;
    if (!limit) return 0;
    switch (next() % 4) {
    case 0: value = next() % (limit + 1); break;
    case 1: base = cluster_bytes * (next() % 8 + 1); value = base + next() % 3 - 1; break;
    case 2: base = 512 * (next() % 16 + 1); value = base + next() % 3 - 1; break;
    default: value = next() % 64; break;
    }
    return value > limit ? limit : value;
}

static void fill(uint8_t *data, uint32_t bytes)
{
    for (uint32_t i = 0; i < bytes; ++i) data[i] = (uint8_t)next();
}

static void resize(struct model *file, uint32_t size)
{
    uint8_t *data = realloc(file->data, size ? size : 1);
    if (!data) fail("model allocation", 0);
    if (size > file->size) memset(data + file->size, 0, size - file->size);
    file->data = data;
    file->size = size;
}

static void verify(int index)
{
    struct model *file = &files[index];
    FIL handle;
    FILINFO info;
    UINT got;
    uint32_t received;
    uint8_t *buffer;
    int result = f_stat(paths[index], &info);
    if (!file->present) {
        if (result != FR_NO_FILE) fail("deleted file still present", result);
        return;
    }
    if (result) fail("stat", result);
    if (info.fsize != file->size) fail("size differs", (int)info.fsize);
    buffer = malloc(file->size + 1);
    if ((result = f_open(&handle, paths[index], FA_READ))) fail("open read", result);
    if ((result = f_read(&handle, buffer, file->size + 1, &got)) || got != file->size)
        fail("f_read", result);
    if (memcmp(buffer, file->data, file->size)) fail("f_read contents differ", index);
    if ((result = f_lseek(&handle, 0))) fail("lseek", result);
    memset(buffer, 0, file->size);
    if ((result = x70_fatfs_read(&handle, buffer, file->size, &received)) || received != file->size)
        fail("x70_fatfs_read", result);
    if (memcmp(buffer, file->data, file->size)) fail("x70_fatfs_read contents differ", index);
    f_close(&handle);
    free(buffer);
}

static void write_range(int index, BYTE mode, uint32_t offset, uint32_t bytes)
{
    struct model *file = &files[index];
    FIL handle;
    UINT written;
    uint8_t *data = malloc(bytes ? bytes : 1);
    int result;
    fill(data, bytes);
    if ((result = f_open(&handle, paths[index], mode))) {
        free(data);
        if (result == FR_DENIED) return; /* volume full */
        fail("open write", result);
    }
    if (mode & FA_OPEN_APPEND) offset = (uint32_t)f_size(&handle);
    else if ((result = f_lseek(&handle, offset))) fail("lseek write", result);
    result = f_write(&handle, data, bytes, &written);
    if (result) fail("f_write", result);
    if (f_close(&handle)) fail("close write", 0);
    if (mode & FA_CREATE_ALWAYS) file->size = 0;
    file->present = 1;
    if (offset + written > file->size) resize(file, offset + written);
    memcpy(file->data + offset, data, written);
    free(data);
}

int main(int argc, char **argv)
{
    struct x70_fatfs_block_device device = {0, 0, 0, 0, disk_read, disk_write, disk_sync};
    struct x70_fatfs volume;
    FILE *image;
    long bytes;
    unsigned long count;
    int result;
    if (argc != 4) { fprintf(stderr, "usage: %s IMAGE SEED OPERATIONS\n", argv[0]); return 2; }
    random_state = strtoull(argv[2], 0, 0) * 2654435761u + 1;
    count = strtoul(argv[3], 0, 0);
    if (!(image = fopen(argv[1], "r+b")) || fseek(image, 0, SEEK_END)
            || (bytes = ftell(image)) <= 0 || bytes % 512) return 2;
    disk_sectors = (uint32_t)(bytes / 512);
    disk = malloc((size_t)bytes);
    rewind(image);
    if (fread(disk, 512, disk_sectors, image) != disk_sectors) return 2;
    device.sector_count = disk_sectors;
    if ((result = x70_fatfs_mount(&volume, &device))) fail("mount", result);
    cluster_bytes = (uint32_t)volume.volume.csize * 512;
    if ((result = f_mkdir("DIRA")) || (result = f_mkdir("DIRA/SUB"))) fail("mkdir", result);
    for (int i = 0; i < NAMES; ++i)
        snprintf(paths[i], sizeof paths[i], "%sF%02d.%s",
                 i % 3 == 0 ? "" : i % 3 == 1 ? "DIRA/" : "DIRA/SUB/", i, i & 1 ? "BIN" : "JSN");
    for (operation = 0; operation < count; ++operation) {
        int index = (int)(next() % NAMES), other;
        struct model *file = &files[index];
        switch (next() % 10) {
        case 0: case 1:
            write_range(index, FA_WRITE | FA_CREATE_ALWAYS, 0, edge(next() % 4 ? 70000 : MAX_FILE));
            break;
        case 2:
            if (file->present && file->size < MAX_FILE)
                write_range(index, FA_WRITE | FA_OPEN_APPEND, 0, edge(70000));
            break;
        case 3:
            if (file->present && file->size < MAX_FILE)
                write_range(index, FA_WRITE | FA_OPEN_EXISTING, edge(file->size), edge(70000));
            break;
        case 4:
            if (file->present) {
                FIL handle;
                uint32_t size = edge(file->size);
                if ((result = f_open(&handle, paths[index], FA_WRITE | FA_OPEN_EXISTING))
                        || (result = f_lseek(&handle, size)) || (result = f_truncate(&handle))
                        || (result = f_close(&handle)))
                    fail("truncate", result);
                resize(file, size);
            }
            break;
        case 5:
            if (file->present) {
                if ((result = f_unlink(paths[index]))) fail("unlink", result);
                file->present = 0;
                resize(file, 0);
            }
            break;
        case 6:
            other = (int)(next() % NAMES);
            if (file->present && other != index) {
                /* fatfs-store replace: remove the target, then rename. */
                if (files[other].present && (result = f_unlink(paths[other]))) fail("unlink target", result);
                if ((result = f_rename(paths[index], paths[other]))) fail("rename", result);
                free(files[other].data);
                files[other] = *file;
                memset(file, 0, sizeof *file);
            }
            break;
        case 7:
            x70_fatfs_unmount(&volume);
            if ((result = x70_fatfs_mount(&volume, &device))) fail("remount", result);
            break;
        default:
            verify(index);
            break;
        }
    }
    for (int i = 0; i < NAMES; ++i) verify(i);
    x70_fatfs_unmount(&volume);
    rewind(image);
    if (fwrite(disk, 512, disk_sectors, image) != disk_sectors || fclose(image)) return 2;
    printf("PASS fuzz operations=%lu\n", count);
    return 0;
}
