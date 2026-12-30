/* Card storage for the OTA update mod: the ota-store file interface over
 * lib/cardio, plus the root bundle and NETWORKS.JSN reads. */
#include "ota_update_platform.h"
#include "fm_setup_update_platform.h"
#include "x70_ota_update.h"

#include <string.h>

#include "fm_cardio.h"
#include "fm_caches.h"
#include "x70_ota_store.h"
#include "fm_tls_roots.h"

#define CARD_FOLDER_SIZE 48
#define CARD_NAME_SIZE 16
#define CARD_ENTRIES 128
#define CARD_FILES 4
#define CARD_INFLIGHT_LIMIT 20000u
#define CARD_START_RETRIES 100u
/* Read larger files through bounded card reads instead of one heap block. */
#define CARD_STREAM_LIMIT 0x8000u
#define CARD_STORE_FOLDER "FUJIMOD\\SYSTEM\\STORE"

extern void *x70_malloc(unsigned int bytes);
extern void x70_free(void *block);
extern int x70_lifetime_stopping(void);
extern const struct x70_ota_sha256 x70_ota_update_sha256;

struct card_io {
    struct FM_CardioJob job;
    FM_CardioMedium medium;     /* the SD card this update began on */
    struct FM_CardioEntry entries[CARD_ENTRIES];
};

struct card_file {
    int used;
    int mode;
    int streaming;
    unsigned int offset;
    unsigned int length;
    int truncated;
    char folder[CARD_FOLDER_SIZE];
    char name[CARD_NAME_SIZE];
    unsigned char *data;
    void *block;
};

struct card_store {
    struct card_io io;
    struct card_file files[CARD_FILES];
    /* Sticky once a job is abandoned: stock may still write that job's
     * buffer, so nothing is freed or reused again this boot (see wait_job). */
    int abandoned;
};

static struct card_store card;

/* Stock SD reads DMA whole sectors into the destination and cardio does no
 * cache maintenance, so a read lands in cache lines of its own: the buffer is
 * whole lines of this body's data cache (32 bytes on EXR II, 64 on
 * X-Processor Pro) inside a heap block one line larger, so no line it
 * maintains holds a neighbor's bytes. It is cleaned and invalidated before
 * the read (no dirty line can be written back over it) and invalidated after
 * it (no stale line hides it). A refused maintenance fails the read. */
static unsigned int dma_line(void)
{
    unsigned int line = FM_Caches_capabilities()->line_bytes;
    return line ? line : 1u;
}

static unsigned int dma_lines(unsigned int size, unsigned int line)
{
    return (size + line - 1u) & ~(line - 1u);
}

/* The read buffer, or 0 when the heap is short or maintenance was refused. */
static unsigned char *dma_buffer(unsigned int size, void **block)
{
    unsigned int line = dma_line();
    unsigned char *raw = x70_malloc(dma_lines(size, line) + line);
    unsigned char *lines;
    if (!raw) return 0;
    lines = (unsigned char *) (((unsigned long) raw + line - 1u) & ~(unsigned long) (line - 1u));
    if (!FM_Caches_transfer(lines, dma_lines(size, line), FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE)) {
        x70_free(raw);
        return 0;
    }
    *block = raw;
    return lines;
}

/* 1, or 0 when maintenance was refused: the bytes are not the card's. */
static int dma_received(unsigned char *lines, unsigned int size)
{
    return FM_Caches_transfer(lines, dma_lines(size, dma_line()), FM_CACHES_INVALIDATE, FM_CACHES_NONE);
}

static int split_path(const char *path, char *folder, int folder_capacity,
                      char *name, int name_capacity)
{
    const char *slash = 0;
    const char *cursor;
    int length = 0, index = 0;
    if (!path || !path[0]) return -1;
    for (cursor = path; *cursor; ++cursor)
        if (*cursor == '/' || *cursor == '\\') slash = cursor;
    if (!slash) {
        folder[0] = 0;
        for (cursor = path; *cursor; ++cursor) {
            if (index + 1 >= name_capacity) return -1;
            name[index++] = *cursor;
        }
        name[index] = 0;
        return 0;
    }
    cursor = path;
    while (cursor != slash) {
        if (length + 1 >= folder_capacity) return -1;
        folder[length++] = *cursor == '/' ? '\\' : *cursor;
        ++cursor;
    }
    folder[length] = 0;
    for (++slash; *slash; ++slash) {
        if (index + 1 >= name_capacity) return -1;
        name[index++] = *slash;
    }
    name[index] = 0;
    return 0;
}

static void folder_from_path(const char *path, char *folder, int capacity)
{
    int length = (int) strlen(path);
    int index;
    while (length && path[length - 1] == '/') --length;
    if (length + 1 > capacity) length = capacity - 1;
    for (index = 0; index < length; ++index)
        folder[index] = path[index] == '/' ? '\\' : path[index];
    folder[length] = 0;
}

static int wait_job(struct card_io *io)
{
    unsigned int attempts = 0;
    while (io->job.state == FM_CARDIO_BUSY) {
        if (x70_lifetime_stopping() || ++attempts > CARD_INFLIGHT_LIMIT) {
            /* The abandoned job's buffer stays stock's until power off or
             * forever (lib/cardio contract): latch the failure so no later
             * operation frees or reuses any buffer this layer handed out. */
            card.abandoned = 1;
            FM_Cardio_abandon(&io->job);
            return -1;
        }
        x70_ota_update_delay();
    }
    return io->job.status;
}

static int card_busy(void)
{
    if (FM_Cardio_busy() || !FM_Cardio_ready()) return 1;
#ifdef XPP_CARDIO_OTA_BATCH
    return FM_Cardio_stockBusyBesides(&card.io.job);
#elif defined(XPP_CARDIO_STOCK_GATE)
    return FM_Cardio_stockBusy();
#else
    return 0;
#endif
}

static int wait_idle(struct card_io *io)
{
    unsigned int attempts = 0;
    (void) io;
    while (card_busy()) {
        if (x70_lifetime_stopping() || ++attempts > CARD_INFLIGHT_LIMIT)
            return -1;
        x70_ota_update_delay();
    }
    return 0;
}

static int start_job(struct card_io *io, int (*start)(struct card_io *, void *),
                     void *context)
{
    unsigned int attempt;
    if (card.abandoned) return -1;
    for (attempt = 0; attempt < CARD_START_RETRIES; ++attempt) {
        if (wait_idle(io)) return -1;
        if (start(io, context) == 0) return 0;
        x70_ota_update_delay();
    }
    return -1;
}

struct read_request {
    const char *folder;
    const char *name;
    char *buffer;
    int size;
    unsigned int offset;
};

static int start_read(struct card_io *io, void *context)
{
    struct read_request *request = context;
    return FM_Cardio_read(&io->job, request->folder, request->name,
                           request->buffer, request->size);
}

static int start_read_at(struct card_io *io, void *context)
{
    struct read_request *request = context;
    return FM_Cardio_readAt(&io->job, request->folder, request->name,
                              request->buffer, request->size, request->offset);
}

/* Taken by an update's first write when no SD card was ready at its start. */
static FM_CardioMedium bound_medium(struct card_io *io)
{
    if (!io->medium) io->medium = FM_CardioCurrentMedium();
    return io->medium;
}

struct write_request {
    const char *folder;
    const char *name;
    char *buffer;
    int length;
    unsigned int offset;
    int at;
};

static int start_write(struct card_io *io, void *context)
{
    struct write_request *request = context;
    if (request->at)
        return FM_Cardio_writeAt(&io->job, bound_medium(io), request->folder, request->name,
                                   request->buffer, request->length,
                                   request->offset);
    return FM_Cardio_write(&io->job, bound_medium(io), request->folder, request->name,
                            request->buffer, request->length);
}

struct list_request {
    const char *folder;
    const char *pattern;
};

static int start_list(struct card_io *io, void *context)
{
    struct list_request *request = context;
    return FM_Cardio_listAll(&io->job, request->folder, request->pattern,
                               io->entries, CARD_ENTRIES);
}

struct delete_request {
    const char *folder;
    const char *name;
};

static int start_delete(struct card_io *io, void *context)
{
    struct delete_request *request = context;
    return FM_Cardio_delete(&io->job, bound_medium(io), request->folder, request->name);
}

static int missing_status(int status)
{
    return status == 6 || status == 7 || status == 8 ? X70_OTA_ERROR_MISSING
                                                     : X70_OTA_ERROR_IO;
}

static int card_read(struct card_io *io, const char *folder, const char *name,
                     char *buffer, int size, int *length)
{
    struct read_request request;
    int status;
    request.folder = folder;
    request.name = name;
    request.buffer = buffer;
    request.size = size;
    if (start_job(io, start_read, &request)) return X70_OTA_ERROR_IO;
    status = wait_job(io);
    if (status != 0) return missing_status(status);
    if (length) *length = io->job.length;
    return 0;
}

static int card_read_at(struct card_io *io, const char *folder, const char *name,
                        void *buffer, int length, unsigned int offset)
{
    struct read_request request = { folder, name, buffer, length, offset };
    int status;
    if (start_job(io, start_read_at, &request)) return X70_OTA_ERROR_IO;
    status = wait_job(io);
    return status ? missing_status(status) : io->job.length;
}

static int card_write(struct card_io *io, const char *folder, const char *name,
                      char *buffer, int length, unsigned int offset, int at)
{
    struct write_request request;
    int status;
    if (length <= 0) return X70_OTA_ERROR_IO;
    request.folder = folder;
    request.name = name;
    request.buffer = buffer;
    request.length = length;
    request.offset = offset;
    request.at = at;
    if (start_job(io, start_write, &request)) return X70_OTA_ERROR_IO;
    status = wait_job(io);
    return status == 0 ? 0 : missing_status(status);
}

static int card_find(struct card_io *io, const char *folder, const char *pattern,
                     unsigned int *count)
{
    struct list_request request;
    int status;
    request.folder = folder;
    request.pattern = pattern;
    if (start_job(io, start_list, &request)) return X70_OTA_ERROR_IO;
    status = wait_job(io);
    if (status != 0) return X70_OTA_ERROR_IO;
    if (count) *count = (unsigned int) io->job.seen;
    return 0;
}

static int card_size(struct card_io *io, const char *folder, const char *name,
                     uint32_t *size)
{
    unsigned int count = 0;
    int status = card_find(io, folder, name, &count);
    if (status) return status;
    if (!count) return X70_OTA_ERROR_MISSING;
    if (io->entries[0].attributes & 0x10) return X70_OTA_ERROR_IO;
    if (size) *size = io->entries[0].bytes;
    return 0;
}

static int card_remove(struct card_io *io, const char *folder, const char *name)
{
    struct delete_request request;
    int status;
    request.folder = folder;
    request.name = name;
    if (start_job(io, start_delete, &request)) return X70_OTA_ERROR_IO;
    status = wait_job(io);
    return status == 0 ? 0 : missing_status(status);
}

static struct card_file *free_file(void)
{
    int index;
    for (index = 0; index < CARD_FILES; ++index)
        if (!card.files[index].used) return &card.files[index];
    return 0;
}

static int store_open(void *context, const char *path, int mode, void **file)
{
    struct card_file *slot;
    uint32_t size;
    int status, length;
    (void) context;
    if (card.abandoned) return X70_OTA_ERROR_IO;
    slot = free_file();
    if (!slot) return X70_OTA_ERROR_SPACE;
    memset(slot, 0, sizeof *slot);
    if (split_path(path, slot->folder, sizeof slot->folder,
                   slot->name, sizeof slot->name) < 0)
        return X70_OTA_ERROR_NAME;
    slot->mode = mode;
    if (mode == X70_OTA_OPEN_READ) {
        status = card_size(&card.io, slot->folder, slot->name, &size);
        if (status) return status;
        if (size > 0x7ffffffeu) return X70_OTA_ERROR_SPACE;
        /* A large store file must not need its own size again on the heap:
         * the update keeps the pinned CA bundle resident. */
        if (size > CARD_STREAM_LIMIT) {
            slot->streaming = 1;
            slot->length = size;
        } else {
            slot->data = dma_buffer(size + 1u, &slot->block);
            if (!slot->data) return X70_OTA_ERROR_SPACE;
            status = card_read(&card.io, slot->folder, slot->name,
                               (char *) slot->data, (int) (size + 1u), &length);
            if (status) {
                /* wait_job abandons a stuck job that stock may still fill:
                 * leave that one block allocated rather than reuse it. */
                if (!card.abandoned) x70_free(slot->block);
                slot->data = 0;
                return status;
            }
            if ((uint32_t) length != size) {
                x70_free(slot->block);
                slot->data = 0;
                return X70_OTA_ERROR_IO;
            }
            if (!dma_received(slot->data, size + 1u)) {
                x70_free(slot->block);
                slot->data = 0;
                return X70_OTA_ERROR_IO;
            }
            slot->length = size;
            slot->data[length] = 0;
        }
    } else if (mode == X70_OTA_OPEN_APPEND) {
        status = card_size(&card.io, slot->folder, slot->name, &size);
        if (status == X70_OTA_ERROR_MISSING) {
            slot->offset = 0;
        } else if (status) {
            return status;
        } else {
            slot->offset = size;
        }
    }
    slot->used = 1;
    *file = slot;
    return 0;
}

static int store_read(void *context, void *file, void *data, unsigned int length)
{
    struct card_file *slot = file;
    unsigned int count;
    (void) context;
    if (!slot || !slot->used || slot->mode != X70_OTA_OPEN_READ)
        return X70_OTA_ERROR_IO;
    if (card.abandoned) return X70_OTA_ERROR_IO;
    if (!length) return 0;
    if (slot->offset >= slot->length) return 0;
    count = slot->length - slot->offset;
    if (count > length) count = length;
    if (slot->streaming) {
        struct read_request request;
        void *block;
        unsigned char *bounce = dma_buffer(count, &block);
        int status;
        if (!bounce) return X70_OTA_ERROR_SPACE;
        request = (struct read_request){ slot->folder, slot->name, (char *) bounce, (int) count, slot->offset };
        if (start_job(&card.io, start_read_at, &request)) {
            x70_free(block);
            return X70_OTA_ERROR_IO;
        }
        status = wait_job(&card.io);
        if (status != 0) {
            /* wait_job abandons a stuck job that stock may still fill:
             * leave that one block allocated rather than reuse it. */
            if (!card.abandoned) x70_free(block);
            return missing_status(status);
        }
        if (!dma_received(bounce, count)) {
            x70_free(block);
            return X70_OTA_ERROR_IO;
        }
        if (card.io.job.length < count) count = card.io.job.length;
        memcpy(data, bounce, count);
        x70_free(block);
        slot->offset += count;
        return (int) count;
    }
    memcpy(data, slot->data + slot->offset, count);
    slot->offset += count;
    return (int) count;
}

static int store_write(void *context, void *file, const void *data,
                       unsigned int length)
{
    struct card_file *slot = file;
    int status;
    (void) context;
    if (!slot || !slot->used || slot->mode == X70_OTA_OPEN_READ || !length)
        return length ? X70_OTA_ERROR_IO : 0;
    if (card.abandoned) return X70_OTA_ERROR_IO;
    if (slot->mode == X70_OTA_OPEN_WRITE && !slot->truncated) {
        status = card_write(&card.io, slot->folder, slot->name,
                            (char *) data, (int) length, 0, 0);
        if (!status) slot->truncated = 1;
    } else {
        status = card_write(&card.io, slot->folder, slot->name,
                            (char *) data, (int) length, slot->offset, 1);
    }
    if (status) return status;
    slot->offset += length;
    return 0;
}

static int store_sync(void *context, void *file)
{
    (void) context;
    (void) file;
    return card.abandoned ? X70_OTA_ERROR_IO : 0;
}

static int store_close(void *context, void *file)
{
    struct card_file *slot = file;
    (void) context;
    if (!slot || !slot->used) return X70_OTA_ERROR_IO;
    /* After an abandon this layer frees nothing: the caller keeps the
     * slot (and its block) parked for the rest of the boot. */
    if (card.abandoned) return X70_OTA_ERROR_IO;
    if (slot->data) x70_free(slot->block);
    memset(slot, 0, sizeof *slot);
    return 0;
}

static int store_rename(void *context, const char *from, const char *to)
{
    char from_folder[CARD_FOLDER_SIZE], from_name[CARD_NAME_SIZE];
    char to_folder[CARD_FOLDER_SIZE], to_name[CARD_NAME_SIZE];
    unsigned char *data;
    void *block;
    uint32_t size;
    int status, length;
    (void) context;
    if (card.abandoned) return X70_OTA_ERROR_IO;
    if (split_path(from, from_folder, sizeof from_folder, from_name,
                   sizeof from_name) < 0
            || split_path(to, to_folder, sizeof to_folder, to_name,
                          sizeof to_name) < 0)
        return X70_OTA_ERROR_NAME;
    status = card_size(&card.io, from_folder, from_name, &size);
    if (status) return status;
    if (!size || size > 0x7ffffffeu) return X70_OTA_ERROR_SPACE;
    data = dma_buffer(size + 1u, &block);
    if (!data) return X70_OTA_ERROR_SPACE;
    status = card_read(&card.io, from_folder, from_name, (char *) data,
                       (int) (size + 1u), &length);
    if (status || (uint32_t) length != size) {
        /* An abandoned read may still fill the block: leave it allocated. */
        if (!card.abandoned) x70_free(block);
        return status ? status : X70_OTA_ERROR_IO;
    }
    if (!dma_received(data, size + 1u)) {
        x70_free(block);
        return X70_OTA_ERROR_IO;
    }
    status = card_write(&card.io, to_folder, to_name, (char *) data,
                        (int) size, 0, 0);
    /* An abandoned write may still read the block: leave it allocated. */
    if (!card.abandoned) x70_free(block);
    if (status) return status;
    return card_remove(&card.io, from_folder, from_name);
}

static int store_publish_blob(void *context, const char *from, const char *to,
                              uint32_t size, void *workspace, unsigned int capacity)
{
    char from_folder[CARD_FOLDER_SIZE], from_name[CARD_NAME_SIZE];
    char to_folder[CARD_FOLDER_SIZE], to_name[CARD_NAME_SIZE];
    char *buffer = workspace;
    uint32_t present = 0, offset = 0;
    int status;
    (void) context;
    /* The borrowed workspace is a job buffer here: after an abandon it must
     * stay unused for the rest of the boot, so refuse before touching it. */
    if (card.abandoned) return X70_OTA_ERROR_IO;
    if (!capacity || size > 0x7ffffffeu) return X70_OTA_ERROR_SIZE;
    if (split_path(from, from_folder, sizeof from_folder, from_name, sizeof from_name) < 0 ||
        split_path(to, to_folder, sizeof to_folder, to_name, sizeof to_name) < 0)
        return X70_OTA_ERROR_NAME;
    status = card_size(&card.io, to_folder, to_name, &present);
    if (status != 0 && status != X70_OTA_ERROR_MISSING) return status;
    if (status == 0 && present >= size) return X70_OTA_ERROR_EXISTS;
    if (!size) return X70_OTA_ERROR_SIZE;
    if (capacity > CARD_STREAM_LIMIT) capacity = CARD_STREAM_LIMIT;
    if (present && capacity < 2) return X70_OTA_ERROR_SIZE;
    /* A previous copy may have stopped after closing one or more ranges.
     * Check those bytes before touching the destination. */
    while (offset < present) {
        unsigned int count = present - offset;
        if (count > capacity / 2) count = capacity / 2;
        status = card_read_at(&card.io, from_folder, from_name, buffer, (int)count, offset);
        if (status != (int)count) return status < 0 ? status : X70_OTA_ERROR_IO;
        status = card_read_at(&card.io, to_folder, to_name, buffer + count, (int)count, offset);
        if (status != (int)count) return status < 0 ? status : X70_OTA_ERROR_IO;
        if (memcmp(buffer, buffer + count, count)) return X70_OTA_ERROR_EXISTS;
        offset += count;
    }
    while (offset < size) {
        unsigned int count = size - offset;
        if (count > capacity) count = capacity;
        status = card_read_at(&card.io, from_folder, from_name, buffer, (int)count, offset);
        if (status != (int)count) return status < 0 ? status : X70_OTA_ERROR_IO;
        status = card_write(&card.io, to_folder, to_name, buffer, (int)count, offset, offset != 0);
        if (status) return status;
        offset += count;
    }
    return card_remove(&card.io, from_folder, from_name);
}

static int store_remove(void *context, const char *path)
{
    char folder[CARD_FOLDER_SIZE], name[CARD_NAME_SIZE];
    (void) context;
    if (split_path(path, folder, sizeof folder, name, sizeof name) < 0)
        return X70_OTA_ERROR_NAME;
    return card_remove(&card.io, folder, name);
}

static int store_list(void *context, const char *path,
                      struct x70_ota_dirent *entries, unsigned int capacity)
{
    char folder[CARD_FOLDER_SIZE];
    unsigned int index, total;
    (void) context;
    if (!entries || !capacity || !path) return X70_OTA_ERROR_IO;
    folder_from_path(path, folder, sizeof folder);
    if (card_find(&card.io, folder, "*.*", &total)) return X70_OTA_ERROR_IO;
    for (index = 0; index < total && index < capacity && index < CARD_ENTRIES;
         ++index) {
        memset(&entries[index], 0, sizeof entries[index]);
        memcpy(entries[index].name, card.io.entries[index].name,
               sizeof entries[index].name);
        entries[index].name[sizeof entries[index].name - 1] = 0;
        entries[index].directory =
            (card.io.entries[index].attributes & 0x10) != 0;
    }
    return (int) total;
}

static int store_size(void *context, const char *path, uint32_t *size)
{
    char folder[CARD_FOLDER_SIZE], name[CARD_NAME_SIZE];
    (void) context;
    if (!size || split_path(path, folder, sizeof folder, name, sizeof name) < 0)
        return X70_OTA_ERROR_IO;
    return card_size(&card.io, folder, name, size);
}

static const struct x70_ota_file_ops card_ops = {
    .context = &card,
    .open = store_open,
    .read = store_read,
    .write = store_write,
    .sync = store_sync,
    .close = store_close,
    .rename = store_rename,
    .remove = store_remove,
    .list = store_list,
    .size = store_size,
    .publish_blob = store_publish_blob
};

static struct x70_ota_store card_store_value = {
    .files = &card_ops,
    .sha256 = &x70_ota_update_sha256,
    .base = "",
    .firmware = X70_OTA_UPDATE_FIRMWARE
};

/* The start of an update or of one of its actions. */
struct x70_ota_store *x70_ota_update_store(void)
{
    card.io.medium = FM_CardioCurrentMedium();
    return &card_store_value;
}

struct x70_ota_store *FM_Setup__update_store(void)
{
    return x70_ota_update_store();
}

int FM_Setup__update_store_failed(void)
{
    return card.abandoned;
}

#ifdef XPP_CARDIO_OTA_BATCH
void FM_Setup__begin_update_io(void)
{
    FM_Cardio_beginBatch(&card.io.job);
}

void FM_Setup__end_update_io(void)
{
    FM_Cardio_endBatch(&card.io.job);
}
#endif

int x70_ota_update_read_file(void *context, const char *path, char *buffer,
                             int capacity)
{
    char folder[CARD_FOLDER_SIZE], name[CARD_NAME_SIZE];
    uint32_t size;
    int status, length;
    (void) context;
    if (!buffer || capacity <= 0
            || split_path(path, folder, sizeof folder, name, sizeof name) < 0)
        return -1;
    /* A failed read may have left the caller's buffer with an abandoned
     * job: the -1 tells the caller to keep it unused for the rest of the
     * boot, and this gate refuses every later read into any buffer. */
    if (card.abandoned) return -1;
    status = card_size(&card.io, folder, name, &size);
    if (status == X70_OTA_ERROR_MISSING) return -2;
    if (status) return -1;
    if (size >= (uint32_t) capacity) return -1;
    status = card_read(&card.io, folder, name, buffer, capacity, &length);
    if (status) return status == X70_OTA_ERROR_MISSING ? -2 : -1;
    return length;
}

int x70_ota_update_read_root_bundle(char **pem, unsigned int *size)
{
    int result;
    if (!pem || !size) return X70_OTA_UPDATE_ERROR_STORAGE;
    result = FM_TlsRoots__read(&card_store_value, X70_OTA_UPDATE_ROOT_BUNDLE,
                               pem, size);
    if (!result) return 0;
    return result == X70_OTA_ERROR_SPACE ? X70_OTA_UPDATE_ERROR_MEMORY
                                         : X70_OTA_UPDATE_ERROR_STORAGE;
}

int FM_Setup__read_root_bundle(char **pem, unsigned int *size)
{
    return FM_TlsRoots__read(&card_store_value, X70_OTA_UPDATE_ROOT_BUNDLE, pem, size);
}

void FM_Setup__free_root_bundle(char *pem)
{
    x70_ota_update_free_root_bundle(pem);
}

void x70_ota_update_free_root_bundle(char *pem)
{
    x70_free(pem);
}
