/* Whole-file ota-store operations over lib/cardio. See the README for the
 * write-twice rename fallback. */
#include <string.h>
#include "x70_cardio_store.h"
#include "job_status.h"

static int split_path(const char *path, char *folder, int folder_capacity,
                      char *name, int name_capacity)
{
    const char *slash = 0;
    const char *cursor;
    int length = 0, index = 0;
    if (!path || !path[0]) return X70_OTA_ERROR_NAME;
    for (cursor = path; *cursor; ++cursor)
        if (*cursor == '/') slash = cursor;
    if (!slash) {
        folder[0] = 0;
        for (cursor = path; *cursor; ++cursor) {
            if (index + 1 >= name_capacity) return X70_OTA_ERROR_NAME;
            name[index++] = *cursor;
        }
        name[index] = 0;
        return 0;
    }
    cursor = path;
    while (cursor != slash) {
        if (length + 1 >= folder_capacity) return X70_OTA_ERROR_NAME;
        folder[length++] = *cursor == '/' ? '\\' : *cursor;
        ++cursor;
    }
    folder[length] = 0;
    if (!slash || !slash[1]) return X70_OTA_ERROR_NAME;
    for (++slash; *slash; ++slash) {
        if (index + 1 >= name_capacity) return X70_OTA_ERROR_NAME;
        name[index++] = *slash;
    }
    name[index] = 0;
    return 0;
}

static int card_busy(void)
{
    if (FM_Cardio_busy() || !FM_Cardio_ready()) return 1;
#ifdef XPP_CARDIO_STOCK_GATE
    return FM_Cardio_stockBusy();
#else
    return 0;
#endif
}

/* Wait for exclusive Cardio access and the stock media quiet window.
 * The shorter start retry covers races after admission. */
static int wait_idle(struct x70_cardio_store *store)
{
    unsigned int attempts = 0;
    while (card_busy()) {
        if (x70_lifetime_stopping() || ++attempts > 20000u) return -1;
        pause_job(store->task);
    }
    return 0;
}

FM_CardioMedium x70_cardio_store_bind(struct x70_cardio_store *store)
{
    return store->medium = FM_CardioCurrentMedium();
}

static int cardio_read(struct x70_cardio_store *store, const char *folder,
                       const char *name, char *buffer, int size)
{
    unsigned int attempt;
    for (attempt = 0; attempt < 100u; ++attempt) {
        if (wait_idle(store)) return -1;
        if (FM_Cardio_read(&store->job, folder, name, buffer, size) == 0)
            return 0;
        pause_job(store->task);
    }
    return -1;
}

static int cardio_write(struct x70_cardio_store *store, const char *folder,
                        const char *name, char *buffer, int length)
{
    unsigned int attempt;
    for (attempt = 0; attempt < 100u; ++attempt) {
        if (wait_idle(store)) return -1;
        if (FM_Cardio_write(&store->job, store->medium, folder, name, buffer, length) == 0)
            return 0;
        pause_job(store->task);
    }
    return -1;
}

static int cardio_write_at(struct x70_cardio_store *store, const char *folder,
                           const char *name, char *buffer, int length,
                           unsigned int offset)
{
    unsigned int attempt;
    for (attempt = 0; attempt < 100u; ++attempt) {
        if (wait_idle(store)) return -1;
        if (FM_Cardio_writeAt(&store->job, store->medium, folder, name, buffer, length, offset) == 0)
            return 0;
        pause_job(store->task);
    }
    return -1;
}

static int cardio_list(struct x70_cardio_store *store, const char *folder,
                       const char *pattern, struct FM_CardioEntry *entries,
                       int capacity)
{
    unsigned int attempt;
    for (attempt = 0; attempt < 100u; ++attempt) {
        if (wait_idle(store)) return -1;
        if (FM_Cardio_list(&store->job, folder, pattern, entries, capacity) == 0)
            return 0;
        pause_job(store->task);
    }
    return -1;
}

static int cardio_delete(struct x70_cardio_store *store, const char *folder,
                         const char *name)
{
    unsigned int attempt;
    for (attempt = 0; attempt < 100u; ++attempt) {
        if (wait_idle(store)) return -1;
        if (FM_Cardio_delete(&store->job, store->medium, folder, name) == 0)
            return 0;
        pause_job(store->task);
    }
    return -1;
}

static int error_for_status(int status)
{
    if (status == 0) return 0;
    return X70_OTA_ERROR_IO;
}

static int missing_status(int status)
{
    if (status == 6 || status == 7 || status == 8) return X70_OTA_ERROR_MISSING;
    return error_for_status(status);
}

static int store_size(void *context, const char *path, uint32_t *size);

static int store_open(void *context, const char *path, int mode, void **file)
{
    struct x70_cardio_store *store = context;
    struct x70_cardio_store_file *slot = 0;
    int index;
    for (index = 0; index < X70_CARDIO_STORE_FILES; ++index)
        if (!store->files[index].used) { slot = &store->files[index]; break; }
    if (!slot) return X70_OTA_ERROR_SPACE;
    memset(slot, 0, sizeof *slot);
    if (split_path(path, slot->folder, sizeof slot->folder,
                   slot->name, sizeof slot->name) < 0)
        return X70_OTA_ERROR_NAME;
    slot->mode = mode;
    if (mode == X70_OTA_OPEN_READ) {
        /* One stock request: the read itself reports a missing file, and a
         * file that fills the buffer is refused as too large. A directory
         * listing first to learn the size cost 60 to 350 ms per file on the
         * X-E2S. */
        int result = cardio_read(store, slot->folder, slot->name, slot->buffer,
                                 X70_CARDIO_STORE_BUFFER);
        if (result != 0) return X70_OTA_ERROR_IO;
        result = job_status(&store->job, store->task);
        if (result != 0) {
            /* A failed job keeps stock's status: 6 to 8 are a missing entry. */
            int status = store->job.status;
            return status >= 6 && status <= 8 ? X70_OTA_ERROR_MISSING : X70_OTA_ERROR_IO;
        }
        if (store->job.length < 0) return X70_OTA_ERROR_IO;
        if (store->job.length >= X70_CARDIO_STORE_BUFFER) return X70_OTA_ERROR_SPACE;
        slot->length = (unsigned int)store->job.length;
    }
    if (mode == X70_OTA_OPEN_APPEND) {
        uint32_t current = 0;
        int result = store_size(store, path, &current);
        if (result < 0 && result != X70_OTA_ERROR_MISSING) return result;
        slot->offset = result == 0 ? current : 0;
    }
    slot->used = 1;
    *file = slot;
    return 0;
}

static int store_read(void *context, void *file, void *data, unsigned int length)
{
    (void)context;
    struct x70_cardio_store_file *slot = file;
    unsigned int count;
    if (!slot || !slot->used || slot->mode != X70_OTA_OPEN_READ)
        return X70_OTA_ERROR_IO;
    if (!length) return 0;
    if (slot->offset >= slot->length) return 0;
    count = slot->length - slot->offset;
    if (count > length) count = length;
    memcpy(data, slot->buffer + slot->offset, count);
    slot->offset += count;
    return (int)count;
}

static int store_write(void *context, void *file, const void *data, unsigned int length)
{
    struct x70_cardio_store *store = context;
    struct x70_cardio_store_file *slot = file;
    int result;
    if (!slot || !slot->used || slot->mode == X70_OTA_OPEN_READ || !length)
        return length ? X70_OTA_ERROR_IO : 0;
    if (slot->mode == X70_OTA_OPEN_WRITE && !slot->truncated)
        result = cardio_write(store, slot->folder, slot->name,
                              (char *)data, (int)length);
    else
        result = cardio_write_at(store, slot->folder, slot->name,
                                 (char *)data, (int)length, slot->offset);
    if (result != 0) return X70_OTA_ERROR_IO;
    result = job_status(&store->job, store->task);
    if (result != 0) return X70_OTA_ERROR_IO;
    slot->truncated = 1;
    slot->offset += length;
    return 0;
}

static int store_sync(void *context, void *file)
{
    (void)context;
    (void)file;
    /* Every cardio write completes its stock close before it reports done. */
    return 0;
}

static int store_close(void *context, void *file)
{
    struct x70_cardio_store_file *slot = file;
    (void)context;
    if (slot && slot->used) slot->used = 0;
    return 0;
}

static int copy_file(struct x70_cardio_store *store, const char *from,
                     const char *to)
{
    char from_folder[48], from_name[16], to_folder[48], to_name[16];
    uint32_t total = 0;
    int result;
    if (split_path(from, from_folder, sizeof from_folder, from_name, sizeof from_name) < 0
            || split_path(to, to_folder, sizeof to_folder, to_name, sizeof to_name) < 0)
        return X70_OTA_ERROR_NAME;
    result = store_size(store, from, &total);
    if (result < 0) return result;
    if (!total) return X70_OTA_ERROR_IO;
    if (total >= X70_CARDIO_STORE_BUFFER) return X70_OTA_ERROR_SPACE;
    if (cardio_read(store, from_folder, from_name, store->buffer,
                    X70_CARDIO_STORE_BUFFER) != 0)
        return X70_OTA_ERROR_IO;
    result = job_status(&store->job, store->task);
    if (result != 0) return X70_OTA_ERROR_IO;
    if ((uint32_t)store->job.length != total) return X70_OTA_ERROR_INCOMPLETE;
    if (cardio_write(store, to_folder, to_name, store->buffer, (int)total) != 0)
        return X70_OTA_ERROR_IO;
    if (job_status(&store->job, store->task) != 0) return X70_OTA_ERROR_IO;
    result = cardio_delete(store, from_folder, from_name);
    if (result != 0) return X70_OTA_ERROR_IO;
    result = missing_status(job_status(&store->job, store->task));
    return result == X70_OTA_ERROR_MISSING ? 0 : result;
}

static int store_rename(void *context, const char *from, const char *to)
{
    return copy_file(context, from, to);
}

static int store_remove(void *context, const char *path)
{
    struct x70_cardio_store *store = context;
    char folder[48], name[16];
    int result;
    if (split_path(path, folder, sizeof folder, name, sizeof name) < 0)
        return X70_OTA_ERROR_NAME;
    if (cardio_delete(store, folder, name) != 0)
        return X70_OTA_ERROR_IO;
    result = missing_status(job_status(&store->job, store->task));
    return result == X70_OTA_ERROR_MISSING ? 0 : result;
}

static int store_list(void *context, const char *path, struct x70_ota_dirent *entries,
                      unsigned int capacity)
{
    struct x70_cardio_store *store = context;
    char folder[48];
    unsigned int index, total, length;
    int result;
    if (!entries || !capacity || !path) return X70_OTA_ERROR_IO;
    length = (unsigned int)strlen(path);
    while (length && path[length - 1] == '/') --length;
    if (length + 1 > sizeof folder) return X70_OTA_ERROR_NAME;
    for (index = 0; index < length; ++index)
        folder[index] = path[index] == '/' ? '\\' : path[index];
    folder[length] = 0;
    if (cardio_list(store, folder, "*.*", store->entries,
                    X70_CARDIO_STORE_ENTRIES) != 0)
        return X70_OTA_ERROR_IO;
    result = job_status(&store->job, store->task);
    if (result != 0) return X70_OTA_ERROR_IO;
    total = (unsigned int)store->job.seen;
    for (index = 0; index < total && index < capacity && index < X70_CARDIO_STORE_ENTRIES; ++index) {
        memset(&entries[index], 0, sizeof entries[index]);
        memcpy(entries[index].name, store->entries[index].name,
               sizeof entries[index].name);
        entries[index].name[sizeof entries[index].name - 1] = 0;
        entries[index].directory = (store->entries[index].attributes & 0x10) != 0;
    }
    return (int)total;
}

static int store_size(void *context, const char *path, uint32_t *size)
{
    struct x70_cardio_store *store = context;
    char folder[48], name[16];
    int result, total;
    if (!size || split_path(path, folder, sizeof folder, name, sizeof name) < 0)
        return X70_OTA_ERROR_IO;
    if (cardio_list(store, folder, name, store->entries, 1) != 0)
        return X70_OTA_ERROR_IO;
    result = job_status(&store->job, store->task);
    if (result != 0) return X70_OTA_ERROR_IO;
    total = store->job.count;
    if (total == 0) return X70_OTA_ERROR_MISSING;
    if (store->entries[0].attributes & 0x10) return X70_OTA_ERROR_IO;
    *size = store->entries[0].bytes;
    return 0;
}

int x70_cardio_store_overwrite(struct x70_cardio_store *store, const char *path,
                               const void *data, unsigned int length)
{
    char folder[48], name[16];
    if (!store || !data || !length ||
            split_path(path, folder, sizeof folder, name, sizeof name) < 0)
        return X70_OTA_ERROR_NAME;
    if (cardio_write_at(store, folder, name, (char *)data, (int)length, 0) != 0)
        return X70_OTA_ERROR_IO;
    return job_status(&store->job, store->task) ? X70_OTA_ERROR_IO : 0;
}

void x70_cardio_store_init(struct x70_cardio_store *store, FM_TaskId task)
{
    memset(store, 0, sizeof *store);
    store->task = task;
}

const struct x70_ota_file_ops *x70_cardio_store_ops(struct x70_cardio_store *store)
{
    store->ops = (struct x70_ota_file_ops)X70_OTA_FILE_OPS(store);
    return &store->ops;
}
