/* Direct FatFs and FatFs-store checks against a raw FAT32 image. */
#include "x70_fatfs.h"
#include "x70_fatfs_store.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failures;

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __func__, __LINE__, #condition); \
        ++failures; \
    } \
} while (0)

struct image {
    FILE *stream;
    uint32_t sectors;
};

static int image_read(void *context, uint32_t lba, uint32_t sectors, void *data)
{
    struct image *image = context;
    if (lba > image->sectors || sectors > image->sectors - lba) return -1;
    if (fseeko(image->stream, (off_t)lba * 512, SEEK_SET)) return -1;
    return fread(data, 512, sectors, image->stream) == sectors ? 0 : -1;
}

static int image_write(void *context, uint32_t lba, uint32_t sectors,
                       const void *data)
{
    struct image *image = context;
    if (lba > image->sectors || sectors > image->sectors - lba) return -1;
    if (fseeko(image->stream, (off_t)lba * 512, SEEK_SET)) return -1;
    return fwrite(data, 512, sectors, image->stream) == sectors ? 0 : -1;
}

static int image_sync(void *context)
{
    struct image *image = context;
    return fflush(image->stream) || fsync(fileno(image->stream)) ? -1 : 0;
}

static int write_file(const char *path, const void *data, unsigned int bytes)
{
    FIL file;
    UINT written = 0;
    FRESULT result = f_open(&file, path, FA_WRITE | FA_CREATE_ALWAYS);
    if (result) return result;
    result = f_write(&file, data, bytes, &written);
    if (!result && (written != bytes || f_sync(&file))) result = FR_DISK_ERR;
    if (f_close(&file) && !result) result = FR_DISK_ERR;
    return result;
}

static int read_file(const char *path, void *data, unsigned int capacity,
                     unsigned int *bytes)
{
    FIL file;
    UINT received = 0;
    FRESULT result = f_open(&file, path, FA_READ);
    if (result) return result;
    result = f_read(&file, data, capacity, &received);
    if (!result && f_size(&file) != received) result = FR_INT_ERR;
    if (f_close(&file) && !result) result = FR_DISK_ERR;
    *bytes = received;
    return result;
}

static int fat_read(struct x70_fatfs *file_system, DWORD cluster, DWORD *value)
{
    uint8_t sector[512];
    uint32_t byte = cluster * 4;
    uint32_t lba = file_system->volume.fatbase + byte / 512;
    uint32_t offset = byte % 512;
    if (file_system->device->read(file_system->device->context, lba, 1, sector))
        return -1;
    memcpy(value, sector + offset, sizeof *value);
    *value &= 0x0fffffffu;
    return 0;
}

static int fat_write(struct x70_fatfs *file_system, DWORD cluster, DWORD value)
{
    uint8_t sector[512];
    uint32_t byte = cluster * 4;
    uint32_t offset = byte % 512;
    uint32_t lba = file_system->volume.fatbase + byte / 512;
    unsigned int copy;
    for (copy = 0; copy < file_system->volume.n_fats; ++copy) {
        if (file_system->device->read(file_system->device->context,
                                      lba + copy * file_system->volume.fsize,
                                      1, sector))
            return -1;
        value = (value & 0x0fffffffu)
            | ((DWORD)0xf0000000u & *(DWORD *)(sector + offset));
        memcpy(sector + offset, &value, sizeof value);
        if (file_system->device->write(file_system->device->context,
                                       lba + copy * file_system->volume.fsize,
                                       1, sector))
            return -1;
    }
    return file_system->device->sync(file_system->device->context);
}

static int fragment_file(struct x70_fatfs *file_system, const char *path)
{
    FIL file;
    FATFS *volume = &file_system->volume;
    uint32_t cluster_bytes = (uint32_t)volume->csize * 512;
    uint32_t clusters[3], lbas[3], count = 0, sectors, lba;
    uint32_t index;
    uint8_t *data = 0;
    int result;
    result = f_open(&file, path, FA_READ);
    if (result) return result;
    while (count < 3) {
        result = x70_fatfs_next_extent(&file, volume->csize, &lba, &sectors);
        if (result || !sectors || sectors != volume->csize) {
            (void)f_close(&file);
            return result ? result : FR_INT_ERR;
        }
        lbas[count] = lba;
        clusters[count] = (lba - volume->database) / volume->csize + 2;
        ++count;
    }
    result = f_close(&file);
    if (result) return result;

    for (index = clusters[2] + 1; index < volume->n_fatent; ++index) {
        DWORD value;
        if (fat_read(file_system, index, &value)) return FR_DISK_ERR;
        if (!value) break;
    }
    if (index >= volume->n_fatent || index == clusters[0]
            || index == clusters[1] || index == clusters[2])
        return FR_DENIED;
    data = malloc(cluster_bytes);
    if (!data) return FR_NOT_ENOUGH_CORE;
    if (file_system->device->read(file_system->device->context, lbas[1],
                                  volume->csize, data)
            || file_system->device->write(file_system->device->context,
                    volume->database + (index - 2) * volume->csize,
                    volume->csize, data)) {
        free(data);
        return FR_DISK_ERR;
    }
    free(data);
    if (fat_write(file_system, clusters[0], index)
            || fat_write(file_system, index, clusters[2])
            || fat_write(file_system, clusters[1], 0))
        return FR_DISK_ERR;
    return FR_OK;
}

static int count_extents(FIL *file, unsigned int *extents)
{
    uint32_t lba, sectors;
    int result;
    *extents = 0;
    for (;;) {
        result = x70_fatfs_next_extent(file, 0xffffffffu, &lba, &sectors);
        if (result) return result;
        if (!sectors) return 0;
        ++*extents;
    }
}

static void test_fatfs(struct x70_fatfs *file_system)
{
    static const char text[] = "short names in a FAT32 subdirectory\n";
    uint8_t *fragment;
    FIL file;
    FILINFO info;
    DIR directory;
    unsigned int bytes = 0, extents = 0, index;
    uint32_t cluster_bytes = (uint32_t)file_system->volume.csize * 512;

    CHECK(f_mkdir("FATFS") == FR_OK);
    CHECK(f_mkdir("FATFS/SUB") == FR_OK);
    CHECK(write_file("FATFS/SUB/SHORT.TXT", text, (unsigned int)strlen(text)) == FR_OK);
    {
        char received[sizeof text + 1];
        memset(received, 0, sizeof received);
        CHECK(read_file("FATFS/SUB/SHORT.TXT", received, sizeof received - 1, &bytes) == FR_OK);
        CHECK(bytes == strlen(text) && !memcmp(received, text, bytes));
    }
    CHECK(f_opendir(&directory, "FATFS") == FR_OK);
    CHECK(f_readdir(&directory, &info) == FR_OK && (info.fattrib & AM_DIR) &&
          !strcmp(info.fname, "SUB"));
    CHECK(f_closedir(&directory) == FR_OK);

    fragment = malloc(cluster_bytes * 3);
    CHECK(fragment != 0);
    if (!fragment) return;
    for (index = 0; index < cluster_bytes * 3; ++index)
        fragment[index] = (uint8_t)(index * 29u + 7u);
    CHECK(write_file("FATFS/FRAG.BIN", fragment, cluster_bytes * 3) == FR_OK);
    CHECK(fragment_file(file_system, "FATFS/FRAG.BIN") == FR_OK);
    {
        const struct x70_fatfs_block_device *device = file_system->device;
        x70_fatfs_unmount(file_system);
        CHECK(x70_fatfs_mount(file_system, device) == 0);
    }
    CHECK(f_open(&file, "FATFS/FRAG.BIN", FA_READ) == FR_OK);
    CHECK(count_extents(&file, &extents) == 0 && extents == 3);
    CHECK(f_close(&file) == FR_OK);
    {
        uint8_t *received = malloc(cluster_bytes * 3);
        CHECK(received != 0);
        if (received) {
            CHECK(read_file("FATFS/FRAG.BIN", received, cluster_bytes * 3, &bytes) == FR_OK);
            CHECK(bytes == cluster_bytes * 3 && !memcmp(received, fragment, bytes));
            free(received);
        }
    }
    free(fragment);
}

static void test_store(struct x70_fatfs *file_system)
{
    static const char manifest[] =
        "{\"gen\":7,\"version\":\"0.4.0\",\"fs\":{}}";
    struct x70_fatfs_store adapter;
    struct x70_ota_store store;
    struct x70_ota_manifest a, b;
    struct x70_ota_state_workspace workspace;
    struct x70_ota_state state;
    struct x70_ota_dirent entries[8];
    void *file = 0;
    uint32_t size = 0;
    char text[128], workspace_text[4096];
    int result, gen = -1, slot = -1;

    x70_fatfs_store_init(&adapter, file_system);
    store.files = x70_fatfs_store_ops(&adapter);
    store.sha256 = 0;
    store.base = "";
    store.firmware = "X70-110";
    CHECK(store.files != 0);
    CHECK(store.files->open(store.files->context,
          "FUJIMOD/SYSTEM/X70-110/A.JSN", X70_OTA_OPEN_WRITE, &file) == 0);
    CHECK(store.files->write(store.files->context, file, manifest,
          (unsigned int)strlen(manifest)) == 0);
    CHECK(store.files->sync(store.files->context, file) == 0);
    CHECK(store.files->close(store.files->context, file) == 0);
    CHECK(store.files->size(store.files->context,
          "FUJIMOD/SYSTEM/X70-110/A.JSN", &size) == 0);
    CHECK(size == strlen(manifest));
    CHECK(x70_ota_manifest_read(&store, 0, &a) == 1 && a.gen == 7);
    CHECK(x70_ota_manifest_commit(&store, &a, &b, "0.4.1", 0, 0, 0, 0,
          workspace_text, sizeof workspace_text, &gen, &slot) == 1);
    CHECK(gen == 8 && slot == 1);
    CHECK(x70_ota_manifest_read(&store, 1, &b) == 1 && b.gen == 8);
    CHECK(x70_ota_replace_buffer(&store, "FUJIMOD/SYSTEM/X70-110/A.JSN",
          "{\"gen\":9,\"fs\":{}}", 17) == 0);
    CHECK(x70_ota_manifest_read(&store, 0, &a) == 1 && a.gen == 9);
    memset(&state, 0, sizeof state);
    state.slot[0].gen = 9;
    state.slot[0].attempts = 1;
    state.slot[0].confirmed = 1;
    CHECK(x70_ota_state_write(&store, &state) == 0);
    CHECK(x70_ota_state_read(&store, &state, &workspace) == 1);
    CHECK(state.slot[0].confirmed && state.slot[0].gen == 9);
    result = store.files->list(store.files->context, "FUJIMOD/SYSTEM/X70-110",
                               entries, 8);
    CHECK(result >= 3);
    result = store.files->list(store.files->context, "FUJIMOD", entries, 1);
    CHECK(result == 1 && entries[0].directory);
    result = store.files->list(store.files->context, "", entries, 8);
    CHECK(result >= 2);
    CHECK(store.files->open(store.files->context,
          "FUJIMOD/SYSTEM/X70-110/A.JSN", X70_OTA_OPEN_READ, &file) == 0);
    result = store.files->read(store.files->context, file, text, sizeof text - 1);
    CHECK(result > 0);
    if (result > 0) text[result] = 0;
    CHECK(result > 0 && strstr(text, "\"gen\":9") != 0);
    CHECK(store.files->close(store.files->context, file) == 0);
    CHECK(store.files->open(store.files->context,
          "FUJIMOD/SYSTEM/X70-110/A.JSN", X70_OTA_OPEN_APPEND, &file) == 0);
    CHECK(store.files->write(store.files->context, file, "\n", 1) == 0);
    CHECK(store.files->close(store.files->context, file) == 0);
    CHECK(store.files->rename(store.files->context,
          "FUJIMOD/SYSTEM/X70-110/A.JSN", "FUJIMOD/SYSTEM/X70-110/C.JSN") == 0);
    CHECK(store.files->remove(store.files->context,
          "FUJIMOD/SYSTEM/X70-110/C.JSN") == 0);
    store.base = "0:/";
    CHECK(x70_ota_manifest_read(&store, 1, &b) == 1 && b.gen == 8);
    CHECK(store.files->size(store.files->context,
          "0:/FUJIMOD/SYSTEM/X70-110/B.JSN", &size) == 0);
}

int main(int argc, char **argv)
{
    struct image image = {0, 0};
    struct x70_fatfs_block_device device = {0, 0, 0, 0, image_read, image_write, image_sync};
    struct x70_fatfs file_system;
    long bytes;
    int result;
    if (argc != 2) {
        fprintf(stderr, "usage: %s IMAGE\n", argv[0]);
        return 2;
    }
    image.stream = fopen(argv[1], "r+b");
    if (!image.stream) {
        perror(argv[1]);
        return 2;
    }
    if (fseek(image.stream, 0, SEEK_END) || (bytes = ftell(image.stream)) < 0
            || bytes % 512) {
        fprintf(stderr, "image size is not a sector multiple\n");
        return 2;
    }
    image.sectors = (uint32_t)(bytes / 512);
    device.context = &image;
    device.sector_count = image.sectors;
    result = x70_fatfs_mount(&file_system, &device);
    CHECK(result == FR_OK);
    if (!result) {
        test_fatfs(&file_system);
        test_store(&file_system);
    }
    fclose(image.stream);
    if (failures) {
        fprintf(stderr, "%d FatFs failures\n", failures);
        return 1;
    }
    puts("PASS fatfs fragments=3 directories=2");
    return 0;
}
