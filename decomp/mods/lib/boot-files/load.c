/* Stage 3's half of boot files: fill the directory the builder laid out. */
#include "fm_boot_files.h"

static int path_ok(const char *path)
{
    uint32_t index;
    if (!path[0])
        return 0;
    for (index = 0; index < FM_BOOT_FILE_PATH_SIZE; ++index) {
        if (!path[index])
            return 1;
    }
    return 0;
}

int fm_boot_files_load(struct fm_boot_files *files, uint32_t space, fm_boot_file_read read,
                       void *context)
{
    uint32_t index;
    uint32_t records;

    if (!files || !read || space < sizeof *files || files->magic != FM_BOOT_FILES_MAGIC ||
        files->size > space || files->count > (files->size - sizeof *files) / sizeof files->files[0])
        return -1;
    records = sizeof *files + files->count * sizeof files->files[0];
    for (index = 0; index < files->count; ++index) {
        const struct fm_boot_file *file = &files->files[index];
        if (!path_ok(file->path) || file->capacity < 2 || file->offset < records ||
            file->offset > files->size || file->capacity > files->size - file->offset)
            return -1;
    }
    for (index = 0; index < files->count; ++index) {
        struct fm_boot_file *file = &files->files[index];
        char *buffer = (char *)files + file->offset;
        uint32_t length = 0;
        int result = read(context, file->path, buffer, file->capacity - 1, &length);
        if (result < 0 || length > file->capacity - 1) {
            file->length = result < 0 ? result : FM_BOOT_FILE_UNREAD;
            continue;
        }
        buffer[length] = 0;
        file->length = (int32_t)length;
    }
    return 0;
}
