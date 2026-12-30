/* Atomic update storage over injected file and SHA-256 operations.
 *
 * Paths are supplied by the caller through x70_ota_store.base and firmware;
 * the firmware's directory is FM_OTA_firmwareFolder of its release identity.
 * The library allocates nothing and keeps no mutable global state. */
#ifndef X70_OTA_STORE_H
#define X70_OTA_STORE_H

#include <stdint.h>
#include "x70_ota_documents.h"

#define X70_OTA_NAME_SIZE 13
#define X70_OTA_HASH_SIZE 65
#define X70_OTA_PATH_SIZE 192
#define X70_OTA_DIRENT_NAME 32
#define FM_OTA_FOLDER_SIZE 9
#define X70_OTA_MANIFEST_SIZE 4096
#define X70_OTA_MANIFEST_FILES 32
#define X70_OTA_STATE_SIZE 1024
#define X70_OTA_ATTEMPTS 2
#define X70_OTA_CYCLES_UNMEASURED UINT64_MAX

enum {
    X70_OTA_OK = 0,
    X70_OTA_ERROR_IO = -1,
    X70_OTA_ERROR_FORMAT = -2,
    X70_OTA_ERROR_HASH = -3,
    X70_OTA_ERROR_NAME = -4,
    X70_OTA_ERROR_MISSING = -5,
    X70_OTA_ERROR_EXISTS = -6,
    X70_OTA_ERROR_SIZE = -7,
    X70_OTA_ERROR_SPACE = -8,
    X70_OTA_ERROR_STATE = -9,
    X70_OTA_ERROR_INCOMPLETE = -10
};

enum x70_ota_open_mode {
    X70_OTA_OPEN_READ = 0,
    X70_OTA_OPEN_WRITE = 1,
    X70_OTA_OPEN_APPEND = 2
};

struct x70_ota_dirent {
    char name[X70_OTA_DIRENT_NAME];
    unsigned char directory;
};

/* Backend contract:
 *   open     creates a handle; WRITE truncates, APPEND creates or appends.
 *   read     returns bytes read, 0 at end of file, or a negative error.
 *   write    returns 0 after writing every byte, or a negative error.
 *   rename, remove and size return 0 on success. size reports
 *            X70_OTA_ERROR_MISSING for an absent path. remove ignores are
 *            not required: the library accepts X70_OTA_ERROR_MISSING.
 *   list     writes up to capacity entries, excludes "." and "..", omits
 *            names that do not fit, and returns the total entry count or a
 *            negative error. A total above capacity means the listing was
 *            truncated.
 * Backends may translate platform errors to any negative value in this
 * range; the library propagates them. */
struct x70_ota_file_ops {
    void *context;
    int (*open)(void *context, const char *path, int mode, void **file);
    int (*read)(void *context, void *file, void *data, unsigned int length);
    int (*write)(void *context, void *file, const void *data, unsigned int length);
    int (*sync)(void *context, void *file);
    int (*close)(void *context, void *file);
    int (*rename)(void *context, const char *from, const char *to);
    int (*remove)(void *context, const char *path);
    int (*list)(void *context, const char *path, struct x70_ota_dirent *entries,
                unsigned int capacity);
    int (*size)(void *context, const char *path, uint32_t *size);
    /* Optional publication for backends that must copy instead of renaming.
     * The source has already been hashed. If a shorter target exists, the
     * backend must verify its prefix before appending and preserve the source
     * until the target is complete. Workspace is borrowed for this call. */
    int (*publish_blob)(void *context, const char *from, const char *to,
                        uint32_t size, void *workspace, unsigned int capacity);
};

/* A store whose operations are its translation unit's store_* functions. */
#define X70_OTA_FILE_OPS(context_) {     .context = (context_), .open = store_open, .read = store_read,     .write = store_write, .sync = store_sync, .close = store_close,     .rename = store_rename, .remove = store_remove, .list = store_list,     .size = store_size }

/* One hash operation at a time; callers serialize store work. */
struct x70_ota_sha256 {
    void *context;
    int (*init)(void *context);
    int (*update)(void *context, const void *data, unsigned int length);
    int (*finish)(void *context, unsigned char digest[32]);
};

struct x70_ota_store {
    const struct x70_ota_file_ops *files;
    const struct x70_ota_sha256 *sha256;
    const char *base;
    const char *firmware;
    /* Keep a confirmed release's healthy boot record instead of writing a
     * new one for every boot: its slot, gen, attempt, result and stage 1 are
     * the same, and only its times would change. */
    int reuse_confirmed_boot;
};

struct x70_ota_manifest {
    char text[X70_OTA_MANIFEST_SIZE];
    int length;
    int gen;
    int slot;
    int parsed;
    ota_system_manifest_t document;
};

struct x70_ota_file_entry {
    const char *path;
    const char *hash;
};

struct x70_ota_state_workspace {
    char text[X70_OTA_STATE_SIZE];
};

struct x70_ota_slot_state {
    int gen;
    int attempts;
    int confirmed;
};

enum x70_ota_boot_result {
    X70_OTA_BOOT_RUNNING = 1,
    X70_OTA_BOOT_CONFIRMED,
    X70_OTA_BOOT_PATCH_REFUSED,
    X70_OTA_BOOT_PATCH_INCOMPLETE,
    X70_OTA_BOOT_NO_RELEASE
};

enum x70_ota_stage1_source {
    X70_OTA_STAGE1_SD_CARD = 1,
    X70_OTA_STAGE1_INTERNAL_FLASH
};

/* A missing slot is -1. Time fields not yet reached are absent, not zero. */
struct x70_ota_last_boot {
    int present;
    int slot;
    int gen;
    int attempt;
    enum x70_ota_stage1_source stage1;
    enum x70_ota_boot_result result;
    char error[256];
    unsigned int time_fields;
    uint64_t stage2_cycles, stage3_cycles, patch_cycles, rec_cycles;
};

#define X70_OTA_TIME_STAGE2 1u
#define X70_OTA_TIME_STAGE3 2u
#define X70_OTA_TIME_PATCH 4u
#define X70_OTA_TIME_REC 8u

struct x70_ota_state {
    struct x70_ota_slot_state slot[2];
    int stage2_attempts;
    int stage2_confirmed;
    int parsed;
    struct x70_ota_last_boot last_boot;
};

struct x70_ota_download {
    struct x70_ota_store *store;
    char name[X70_OTA_NAME_SIZE];
    unsigned char digest[32];
    uint32_t size;
    uint32_t offset;
    uint32_t total;
    void *file;
    void *buffer;
    unsigned int capacity;
    int open;
    int existing;
};

struct x70_ota_output {
    struct x70_ota_store *store;
    void *file;
    int error;
};

enum x70_ota_stage2_action {
    X70_OTA_STAGE2_PROVEN = 0,
    X70_OTA_STAGE2_CHAIN = 1
};

struct x70_ota_boot_plan {
    int gen;
    int slot;
    int release_attempts;
    int stage2_action;
    int stage2_attempts;
    int stage2_error;
};

struct x70_ota_root {
    char name[X70_OTA_NAME_SIZE];
};

struct x70_ota_sweep {
    struct x70_ota_store *store;
    struct x70_ota_manifest *scratch;
    struct x70_ota_root *roots;
    unsigned int root_capacity;
    struct x70_ota_dirent *entries;
    unsigned int entry_capacity;
    const struct x70_ota_file_entry *pending;
    unsigned int pending_count;
    unsigned int root_count;
    unsigned int removed;
    int error;
};

void x70_ota_store_name(const unsigned char digest[32], char name[X70_OTA_NAME_SIZE]);
int x70_ota_hash_valid(const char *hash);
int x70_ota_hash_digest(const char *hash, unsigned char digest[32]);
int x70_ota_hash_store_name(const char *hash, char name[X70_OTA_NAME_SIZE]);
int x70_ota_store_name_valid(const char *name);
int x70_ota_valid_firmware_name(const char *firmware);
/* Keep directories within eight characters. Try dropping hyphens, then
 * use the model alone with the full identity in the system manifest. */
int FM_OTA_firmwareFolder(const char *firmware, char folder[FM_OTA_FOLDER_SIZE]);
int x70_ota_partial_name_valid(const char *name);

int x70_ota_temporary_name(const char *target, char *temporary, int capacity);
int x70_ota_file_read(struct x70_ota_store *store, const char *path, char *data,
                      int capacity, int *length);

int x70_ota_recover(struct x70_ota_store *store, const char *target);
int x70_ota_replace(struct x70_ota_store *store, const char *target,
                    int (*write)(struct x70_ota_output *, void *), void *context);
int x70_ota_replace_buffer(struct x70_ota_store *store, const char *target,
                           const void *data, unsigned int length);
int x70_ota_output_write(struct x70_ota_output *output, const void *data,
                         unsigned int length);

int x70_ota_manifest_read(struct x70_ota_store *store, int slot,
                          struct x70_ota_manifest *manifest);
int x70_ota_manifest_select(const struct x70_ota_manifest *a,
                            const struct x70_ota_manifest *b,
                            const struct x70_ota_manifest **selected);
int x70_ota_manifest_hash(const struct x70_ota_manifest *manifest, const char *path,
                          char hash[X70_OTA_HASH_SIZE]);
int x70_ota_manifest_files(const struct x70_ota_manifest *manifest,
                           int (*visit)(void *context, const char *path, const char *hash),
                           void *context);
int x70_ota_manifest_commit(struct x70_ota_store *store,
                            struct x70_ota_manifest *a, struct x70_ota_manifest *b,
                            const char *version, const char *date, const char *commit,
                            const struct x70_ota_file_entry *files, int count,
                            char *text, int capacity, int *gen, int *slot);
int x70_ota_store_path(struct x70_ota_store *store, const char *hash, char *path,
                       int capacity);

int x70_ota_download_begin(struct x70_ota_store *store, const unsigned char digest[32],
                           uint32_t size, struct x70_ota_download *download,
                           void *buffer, unsigned int capacity, int *existing);
int x70_ota_download_write(struct x70_ota_download *download, const void *data,
                           unsigned int length);
int x70_ota_download_finish(struct x70_ota_download *download);
void x70_ota_download_abort(struct x70_ota_download *download, int remove_partial);

int x70_ota_state_read(struct x70_ota_store *store, struct x70_ota_state *state,
                       struct x70_ota_state_workspace *workspace);
int x70_ota_state_write(struct x70_ota_store *store, const struct x70_ota_state *state);
int x70_ota_confirm(struct x70_ota_store *store, int slot, int gen, int chained,
                    uint64_t rec_cycles, const struct x70_ota_last_boot *boot,
                    struct x70_ota_state_workspace *workspace);

int x70_ota_stage2_plan(struct x70_ota_store *store, const char *bin_path,
                        const char *new_path, int chained,
                        struct x70_ota_state_workspace *workspace,
                        struct x70_ota_boot_plan *plan);
int x70_ota_boot_plan(struct x70_ota_store *store, struct x70_ota_manifest *a,
                      struct x70_ota_manifest *b,
                      struct x70_ota_state_workspace *workspace,
                      const char *bin_path, const char *new_path, int chained,
                      const struct x70_ota_last_boot *boot,
                      struct x70_ota_boot_plan *plan);

int x70_ota_sweep(struct x70_ota_sweep *sweep);

#endif
