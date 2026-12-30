/* Mods' half of boot files: look up what stage 3 read. */
#include "fm_boot_files.h"

/* Initialized data, so the word is in the region bytes the builder patches. */
#ifdef __ELF__
__attribute__((section(".data.fm_boot_files_directory")))
#endif
const struct fm_boot_files *volatile fm_boot_files_directory = 0;

static int same_path(const char *a, const char *b)
{
    uint32_t index;
    for (index = 0; index < FM_BOOT_FILE_PATH_SIZE; ++index) {
        if (a[index] != b[index])
            return 0;
        if (!a[index])
            return 1;
    }
    return 0;
}

const char *FM_bootFile(const char *path, uint32_t *length)
{
    const struct fm_boot_files *files = fm_boot_files_directory;
    uint32_t index;

    if (!files || files->magic != FM_BOOT_FILES_MAGIC)
        return 0;
    for (index = 0; index < files->count; ++index) {
        const struct fm_boot_file *file = &files->files[index];
        if (!same_path(file->path, path))
            continue;
        if (file->length < 0)
            return 0;
        if (length)
            *length = (uint32_t)file->length;
        return (const char *)files + file->offset;
    }
    return 0;
}
