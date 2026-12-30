/* Boot files: SD card files the SD boot loader reads before any stock code
 * runs, so a mod has their bytes at FM_BootSettings.
 *
 * A library declares each file in its lib.json ("boot_files": [{"path":
 * "FUJIMOD/SETTINGS.JSN", "max_bytes": 8192}]). The boot patch builder lays
 * out one directory for every declared file: this header, one record per
 * file, then each file's buffer. It stores the directory without buffers in
 * the patch, places it at the top of the resident range and writes its
 * address to fm_boot_files_directory in the mod region. Stage 3 copies the
 * directory there after installing the patch and reads every file into its
 * buffer (fm_boot_files_load). The resident range is reused once the boot
 * patch's last group is applied, so the mod side clears the address at
 * FM_BootBackground. */
#ifndef FM_BOOT_FILES_H
#define FM_BOOT_FILES_H

#include <stdint.h>

#define FM_BOOT_FILES_MAGIC 0x46424d46u /* "FMBF" */
#define FM_BOOT_FILE_PATH_SIZE 52u
/* A record's length before stage 3 reads it, and after a failed read. A
 * negative length is the store's error for that file: absent, too large or
 * unreadable. */
#define FM_BOOT_FILE_UNREAD (-1)

struct fm_boot_file {
    char path[FM_BOOT_FILE_PATH_SIZE]; /* relative to the SD card root, NUL-terminated */
    uint32_t capacity;                 /* buffer bytes, including one terminating NUL */
    uint32_t offset;                   /* buffer offset from the directory */
    int32_t length;                    /* bytes read, or a negative error */
};

struct fm_boot_files {
    uint32_t magic;
    uint32_t count;
    uint32_t size; /* the directory's bytes, buffers included */
    uint32_t reserved;
    struct fm_boot_file files[];
};

typedef char fm_boot_file_record_size[sizeof(struct fm_boot_file) == 64 ? 1 : -1];
typedef char fm_boot_files_header_size[sizeof(struct fm_boot_files) == 16 ? 1 : -1];

/* Reads the whole file at path into destination, at most capacity bytes.
 * Returns zero and sets *length, or a negative error. */
typedef int (*fm_boot_file_read)(void *context, const char *path, void *destination,
                                 uint32_t capacity, uint32_t *length);

/* Stage 3: checks the copied directory against its own size and the space
 * it may occupy, then reads each file and terminates it with a NUL. Returns
 * zero, or -1 when the directory is malformed (nothing is read). */
int fm_boot_files_load(struct fm_boot_files *files, uint32_t space, fm_boot_file_read read,
                       void *context);

/* Mods: the bytes stage 3 read for path, NUL-terminated, with their length
 * in *length (if given). Null when the boot had no boot patch, the file was
 * absent or unreadable, or the boot has reached FM_BootBackground. */
const char *FM_bootFile(const char *path, uint32_t *length);

/* The directory address the boot patch builder writes into the mod region. */
extern const struct fm_boot_files *volatile fm_boot_files_directory;

#endif
