/* fm_boot_files_load and FM_bootFile on a host directory. */
#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "fm_boot_files.h"

static int reads;

static int read_file(void *context, const char *path, void *destination, uint32_t capacity,
                     uint32_t *length)
{
    (void)context;
    ++reads;
    if (!strcmp(path, "FUJIMOD/SETTINGS.JSN")) {
        static const char text[] = "{\"a\":1}";
        if (sizeof text - 1 > capacity)
            return -7;
        memcpy(destination, text, sizeof text - 1);
        *length = sizeof text - 1;
        return 0;
    }
    if (!strcmp(path, "FUJIMOD/BIG.JSN"))
        return -7;
    return -2;
}

static union {
    struct fm_boot_files files;
    uint8_t bytes[512];
} space;

static void layout(void)
{
    memset(&space, 0xa5, sizeof space);
    space.files.magic = FM_BOOT_FILES_MAGIC;
    space.files.count = 3;
    space.files.size = 16 + 3 * 64 + 32 + 8 + 8;
    space.files.reserved = 0;
    memset(space.files.files, 0, 3 * sizeof space.files.files[0]);
    strcpy(space.files.files[0].path, "FUJIMOD/SETTINGS.JSN");
    space.files.files[0].capacity = 32;
    space.files.files[0].offset = 16 + 3 * 64;
    strcpy(space.files.files[1].path, "FUJIMOD/BIG.JSN");
    space.files.files[1].capacity = 8;
    space.files.files[1].offset = 16 + 3 * 64 + 32;
    strcpy(space.files.files[2].path, "FUJIMOD/NONE.JSN");
    space.files.files[2].capacity = 8;
    space.files.files[2].offset = 16 + 3 * 64 + 40;
    for (int index = 0; index < 3; ++index)
        space.files.files[index].length = FM_BOOT_FILE_UNREAD;
}

int main(void)
{
    uint32_t length = 0;
    const char *text;

    layout();
    assert(fm_boot_files_load(&space.files, sizeof space, read_file, 0) == 0);
    assert(reads == 3);
    assert(space.files.files[0].length == 7);
    assert(space.files.files[1].length == -7);
    assert(space.files.files[2].length == -2);

    assert(!FM_bootFile("FUJIMOD/SETTINGS.JSN", &length));
    fm_boot_files_directory = &space.files;
    text = FM_bootFile("FUJIMOD/SETTINGS.JSN", &length);
    assert(text && length == 7 && !strcmp(text, "{\"a\":1}"));
    assert(!FM_bootFile("FUJIMOD/BIG.JSN", &length));
    assert(!FM_bootFile("FUJIMOD/NONE.JSN", &length));
    assert(!FM_bootFile("FUJIMOD/OTHER.JSN", &length));

    /* Malformed directories read nothing. */
    reads = 0;
    layout();
    space.files.size = sizeof space + 1;
    assert(fm_boot_files_load(&space.files, sizeof space, read_file, 0) == -1);
    layout();
    space.files.files[1].offset = 16;
    assert(fm_boot_files_load(&space.files, sizeof space, read_file, 0) == -1);
    layout();
    space.files.files[2].capacity = 9;
    assert(fm_boot_files_load(&space.files, sizeof space, read_file, 0) == -1);
    layout();
    memset(space.files.files[0].path, 'A', FM_BOOT_FILE_PATH_SIZE);
    assert(fm_boot_files_load(&space.files, sizeof space, read_file, 0) == -1);
    layout();
    space.files.count = 100;
    assert(fm_boot_files_load(&space.files, sizeof space, read_file, 0) == -1);
    assert(reads == 0);
    return 0;
}
