/* The storage requests cardio/camera issues, on X-Processor 5 bodies whose
 * file layer is synchronous.
 *
 * X70 stock queues each storage request and calls its callback on the storage
 * task. These bodies have no such queue: their file wrappers (fs_file_*,
 * fs_path_mkdir, ledger signatures in api.h) complete in the caller. So a
 * request is copied into a small ring and its index sent to a worker thread
 * that blocks on a ThreadX queue. The worker runs the request
 * (FM_CardioXp5_run, a variant per kind of file call) and calls its callback,
 * as the X70 storage task does; a callback that issues the job's next request
 * queues it behind itself. The worker (thread, stack and queue in one heap
 * block) starts at the first request; TEARDOWN stops it while it waits for work
 * (x70_lifetime_hold) and frees the block.
 *
 * Handles: callbacks receive the stock descriptor + 1, so that 0 keeps
 * cardio's meaning of "no handle open". Status values are the wrappers'
 * nonzero failure codes (1 bad argument, 9 mkdir failure, 0x13 file failure).
 * They do not tell a missing file from other failures; a failed open or delete
 * reports FM_CARDIO_MISSING only when the folder's listing proves the file
 * absent, because cardio answers that by reopening an append in write mode,
 * which truncates an existing file.
 *
 * A listing runs whole on the worker and fills the job's entries before its
 * one callback.
 *
 * The queue is blocked (FM_CardioProvider_blocked) while stock holds the SD card,
 * which the variant answers, and while the worker is still in a request the
 * watchdog gave up: stock's calls wait without a limit, and a job queued behind
 * one that never answers would only time out in its turn. From the first time
 * someone meets that, the worker looks at stock's files between requests, says
 * when they may ask again, and stops looking once nothing of stock's is left. */
#include <string.h>
#include "x70mod.h"
#include "api.h"
#include "x70_lifetime.h"
#include "../../include/fm_cardio_xp5_storage.h"
#include "../../../include/fm_cardio_capture.h"
#include "cardio_xp5_target.generated.h"

#define TICK_MS 10u                  /* the ThreadX tick of these bodies */
#define TX_QUEUE_BYTES 0x68u         /* sizeof(TX_QUEUE), checked by tx_queue_create_checked */
#define TX_WAIT_FOREVER 0xffffffffu
#define SLOTS 8u                     /* requests in flight: one per bank, and slack */
#define LOOK SLOTS                   /* a message without a request: look at stock */
#define LOOK_TICKS 10u               /* 100 ms from one look to the next */

#define DRIVE_EMPTY 0xffffffffu
/* fs_drive_mount_kind[drive] is 0..3 when mounted and 0xffffffff when empty. */
extern volatile unsigned int fs_drive_mount_kind[4];
#define DIR_ENTRY_BYTES 0x60         /* fs_dir_read writes up to +0x4e */
#define DIR_END 0x11                 /* fs_dir_read: no more entries */
#define ATTRIBUTE_DIRECTORY 0x10

struct worker {
    struct FM_CardioXp5Thread thread;
    unsigned long long queue[TX_QUEUE_BYTES / 8];
    u32 area[SLOTS + 2];             /* and a LOOK, or a second sent as the first one is taken */
    volatile u32 waiting;            /* parked in tx_queue_receive, without a time limit */
    volatile u32 running, since;     /* in a request, which began then (ms) */
    volatile int looking;            /* stock's files are looked at every LOOK_TICKS */
    volatile int refused;            /* someone was told to wait: FM_CardioQueue_released is due */
    int hold;
};

X70_SHARED static struct request requests[SLOTS];
X70_SHARED static struct worker *volatile worker;
X70_SHARED static volatile int starting;

/* The folder, unless it already exists. */
int FM_CardioXp5_makeFolder(const char *path)
{
    int status = fs_path_mkdir(path), directory = -1;
    if (status == 0 || fs_dir_open(path, &directory) != 0)
        return status;
    (void)fs_dir_close(directory);
    return 0;
}

static int upper(int c)
{
    return c >= 'a' && c <= 'z' ? c - 32 : c;
}

/* FAT wildcards, case-insensitive: '*' any run, '?' one character; "*.*"
 * also matches names without a dot, as stock's find-first does. */
static int matches(const char *pattern, const char *name)
{
    if (pattern[0] == '*' && pattern[1] == '.' && pattern[2] == '*' && !pattern[3])
        return 1;
    while (*pattern) {
        if (*pattern == '*') {
            for (++pattern; ; ++name) {
                if (matches(pattern, name)) return 1;
                if (!*name) return 0;
            }
        }
        if (!*name || (*pattern != '?' && upper(*pattern) != upper(*name)))
            return 0;
        ++pattern;
        ++name;
    }
    return !*name;
}

/* 1 when the folder's listing, read to its end, lacks `name`; 0 when it has it
 * or breaks off; -1 when the folder does not open. */
static int folder_lacks(const char *folder, const char *name)
{
    unsigned char raw[DIR_ENTRY_BYTES];
    unsigned int directory = 0;
    int status;
    if (FM_CardioXp5_openFolder(folder, &directory) != 0) return -1;
    for (;;) {
        const char *entry = (const char *)raw;
        unsigned int i = 0;
        memset(raw, 0, sizeof raw);
        status = FM_CardioXp5_readFolder(directory, raw);
        if (status != 0) break;
        while (entry[i] && upper(entry[i]) == upper(name[i])) i++;
        if (!entry[i] && !name[i]) break;
    }
    (void)FM_CardioXp5_closeFolder(directory);
    return status == DIR_END;
}

/* Cuts the last name off a path; the root keeps its backslash. 0 for the root itself. */
static int split(char *path, char *name)
{
    unsigned int n = strlen(path), leaf = n;
    while (leaf && path[leaf - 1] != '\\' && path[leaf - 1] != '/') leaf--;
    if (leaf < 3 || leaf == n) return 0;
    memcpy(name, path + leaf, n - leaf + 1);
    path[leaf > 3 ? leaf - 1 : leaf] = 0;
    return 1;
}

/* Whether a folder that did not open is absent. The open's status does not say:
 * bodies answer a missing folder with different values (15 on the X-M5 1.30),
 * and other failures share them. The nearest parent that opens decides: a folder
 * that is there but does not open must never read as empty. */
static int folder_absent(const char *path)
{
    char parent[PATH_BYTES], name[PATH_BYTES];
    int lacks = -1;
    if (strlen(path) >= sizeof parent) return 0;
    strcpy(parent, path);
    while (lacks < 0) {
        if (!split(parent, name)) return 0;     /* the root itself did not open */
        lacks = folder_lacks(parent, name);
    }
    return lacks;
}

/* The whole listing, on the worker: stores the matching entries, counts every
 * match in `seen`. Names longer than 8.3 (12 characters) are counted but not
 * stored: an entry holds short names. These bodies report no write times. A
 * folder proved absent lists as empty; no other failure does. */
int FM_CardioXp5_list(const char *path, int filter, struct FM_CardioJob *job)
{
    unsigned char raw[DIR_ENTRY_BYTES];
    unsigned int directory = 0;
    int status = FM_CardioXp5_openFolder(path, &directory);
    if (status != 0) return folder_absent(path) ? 0 : status == FM_CARDIO_MISSING ? FM_CARDIO_XP5_FAILED : status;
    for (;;) {
        unsigned int n = 0, attributes;
        const char *name = (const char *)raw;
        unsigned long long bytes;
        memset(raw, 0, sizeof raw);
        status = FM_CardioXp5_readFolder(directory, raw);
        if (status != 0)
            break;
        attributes = raw[0x40];
        while (n < 0x30 && name[n]) n++;
        if (n == 0x30 || (filter == FM_CARDIO_FILES && (attributes & ATTRIBUTE_DIRECTORY)) ||
            !matches(job->pattern, name))
            continue;
        memcpy(&bytes, raw + 0x30, sizeof bytes);
        if (n > 12) {
            const int capacity = job->capacity;
            job->capacity = 0;
            FM_CardioQueue_listed(job, name, attributes, 0, 0);
            job->capacity = capacity;
        } else {
            FM_CardioQueue_listed(job, name, attributes,
                                  bytes > 0xffffffffull ? 0xffffffffu : (unsigned int)bytes, 0);
        }
    }
    (void)FM_CardioXp5_closeFolder(directory);
    return status == DIR_END ? 0 : status == FM_CARDIO_MISSING ? FM_CARDIO_XP5_FAILED : status;
}

/* 1 when the SD card's own listing, read to its end, proves the file absent. 0
 * when it exists, or when the SD card cannot be listed: callers (settings among
 * them) take a missing file as "start from defaults" and anything else as a
 * fault to retry. A folder that does not open counts as missing where the SD
 * card's root opens; `sure` leaves that guess out. */
int FM_CardioXp5_missing(const char *path, int sure)
{
    char folder[PATH_BYTES], name[PATH_BYTES];
    unsigned int directory = 0;
    int lacks;
    if (strlen(path) >= sizeof folder) return 0;
    strcpy(folder, path);
    if (!split(folder, name)) return 0;
    lacks = folder_lacks(folder, name);
    if (lacks >= 0) return lacks;
    folder[3] = 0;
    if (sure || FM_CardioXp5_openFolder(folder, &directory) != 0) return 0;
    (void)FM_CardioXp5_closeFolder(directory);
    return 1;
}

/* The end of a refusal is told here and nowhere else, so that nobody finds the queue free without the
 * event that follows. `looking` is cleared before `refused` is read, and set after it (look_on): one
 * side sees the other. */
static void look(struct worker *w)
{
    const int held = FM_CardioXp5_stockHolds(tx_time_get() * TICK_MS);
    if (!FM_CardioXp5_stockWatched()) {
        w->looking = 0;
        __sync_synchronize();
    }
    if (!held && __sync_bool_compare_and_swap(&w->refused, 1, 0))
        FM_CardioQueue_released();
}

static void worker_main(u32 input)
{
    struct worker *w = (struct worker *)(uintptr_t)input;
    for (;;) {
        u32 index = LOOK, status;
        struct request copy;
        /* TEARDOWN stops the worker while it waits without a limit, and only then. */
        const int looks = w->looking && !x70_lifetime_stopping();
        w->waiting = !looks;
        __sync_synchronize();
        status = tx_queue_receive(w->queue, &index, looks ? LOOK_TICKS : TX_WAIT_FOREVER);
        w->waiting = 0;
        __sync_synchronize();
        if (w->looking) look(w);
        if (status != 0 || index >= SLOTS) continue;
        copy = requests[index];
        __sync_synchronize();
        requests[index].used = 0;
        w->since = tx_time_get() * TICK_MS;
        w->running = 1;
        FM_CardioXp5_run(&copy);
        w->running = 0;
    }
}

/* The stock task layer passes its entry a 64-bit argument; the worker takes the 32-bit block address. */
static void worker_entry(unsigned long long input)
{
    worker_main((u32)input);
}

/* TEARDOWN: only while the worker waits for work. Outstanding callbacks keep
 * the region held (x70_callback_issued), so its queue is empty by then. */
static int stop_worker(void *context)
{
    struct worker *w = context;
    if (!w->waiting) return X70_LIFETIME_BUSY;
    FM_CardioXp5_stopThread(&w->thread);
    (void)tx_queue_delete(w->queue);
    worker = 0;
    x70_free(w);
    return 0;
}

static struct worker *start_worker(void)
{
    struct worker *w = worker;
    if (w) return w;
    if (__sync_lock_test_and_set(&starting, 1)) return 0;
    w = worker;
    if (w) goto out;
    /* uITRON/ThreadX words are 32 bits here: the thread input and queue
     * messages carry the worker pointer and request indexes. */
    w = x70_calloc(1, sizeof *w);
    if (!w || (uintptr_t)w > 0xffffffffu) goto fail;
    if (tx_queue_create_checked(w->queue, "fujimod cardio", 1, w->area, sizeof w->area,
                                TX_QUEUE_BYTES) != 0)
        goto fail;
    w->hold = x70_lifetime_hold(stop_worker, w);
    if (w->hold <= 0) {
        (void)tx_queue_delete(w->queue);
        goto fail;
    }
    if (FM_CardioXp5_startThread(&w->thread, worker_entry, (u32)(uintptr_t)w) != 0) {
        x70_lifetime_release(w->hold);
        (void)tx_queue_delete(w->queue);
        goto fail;
    }
    worker = w;
    goto out;
fail:
    if (w) x70_free(w);
    w = 0;
out:
    __sync_lock_release(&starting);
    return w;
}

int FM_CardioProvider_prepare(void)
{
    return start_worker() ? 0 : -1;
}

static struct worker *live_worker(void)
{
    return x70_lifetime_stopping() ? 0 : start_worker();
}

/* Have the worker look at stock's files from now on. */
static void look_on(struct worker *w)
{
    u32 message = LOOK;
    __sync_synchronize();
    /* A full queue wakes the worker as well. */
    if (__sync_bool_compare_and_swap(&w->looking, 0, 1))
        (void)tx_queue_send(w->queue, &message, 0);
}

int FM_CardioProvider_blocked(void)
{
    struct worker *w = worker;
    const u32 now = tx_time_get() * TICK_MS;
    const int stuck = w && w->running && now - w->since >= FM_CARDIO_JOB_TIMEOUT_MS;
    if (!stuck && !FM_CardioXp5_stockHolds(now)) return w && w->refused;
    /* Without a worker nobody looks: whoever asks again finds out. */
    w = live_worker();
    if (w) {
        w->refused = 1;
        look_on(w);
    }
    return 1;
}

void FM_Cardio_captureHold(int on)
{
    struct worker *w = on ? 0 : live_worker();
    FM_CardioXp5_captureHold(on, tx_time_get() * TICK_MS);
    if (w) look_on(w);
}

int FM_Cardio_captureHeld(void)
{
    return FM_CardioXp5_captureHeld(tx_time_get() * TICK_MS);
}

/* Queue one request. A refused request returns the caller's issue count
 * (x70_lifetime.h) and its callback never runs; cardio's watchdog fails the
 * job. */
static int submit(int op, void (*callback)(void), int handle, int size, void *buffer,
                  long long offset, int mode, const char *path)
{
    struct worker *w = live_worker();
    u32 index;
    for (index = 0; w && index < SLOTS; index++)
        if (__sync_bool_compare_and_swap(&requests[index].used, 0, 1))
            break;
    if (!w || index >= SLOTS) {
        x70_callback_returned();
        return -1;
    }
    {
        struct request *r = &requests[index];
        r->op = op;
        r->callback = callback;
        r->handle = handle;
        r->size = size;
        r->buffer = buffer;
        r->offset = offset;
        r->mode = mode;
        unsigned int n = 0;
        /* cardio's paths are under 48 bytes */
        while (path && path[n] && n < sizeof r->path - 1) {
            r->path[n] = path[n];
            n++;
        }
        r->path[n] = 0;
    }
    __sync_synchronize();
    if (tx_queue_send(w->queue, &index, 0) != 0) {
        requests[index].used = 0;
        x70_callback_returned();
        return -1;
    }
    return 0;
}

int storage_open_file_async(FM_CardioValueCallback callback, const char *path, int mode)
{
    return submit(OP_OPEN, (void (*)(void))callback, 0, 0, 0, 0, mode, path);
}

int storage_read_async_wrapper(FM_CardioValueCallback callback, int handle, int size, void *buf)
{
    return submit(OP_READ, (void (*)(void))callback, handle, size, buf, 0, 0, 0);
}

int storage_write_file_async(FM_CardioValueCallback callback, int handle, int size, const void *buf)
{
    return submit(OP_WRITE, (void (*)(void))callback, handle, size, (void *)buf, 0, 0, 0);
}

int storage_entry_async(FM_CardioStatusCallback callback, int handle, int zero1, int zero2)
{
    (void)zero1; (void)zero2;
    return submit(OP_CLOSE, (void (*)(void))callback, handle, 0, 0, 0, 0, 0);
}

/* After a failed request: X70 flushes the handle; here it is closed. */
int storage_submit_handle(FM_CardioStatusCallback callback, int handle)
{
    return storage_entry_async(callback, handle, 0, 0);
}

void storage_seek_async(FM_CardioStatusCallback callback, void *handle, unsigned int low, int high, int origin)
{
    long long offset = (long long)(((unsigned long long)(unsigned int)high << 32) | low);
    (void)submit(OP_SEEK, (void (*)(void))callback, (int)(uintptr_t)handle, 0, 0, offset,
                 origin, 0);
}

#define FM_CARDIO_DELIVER(bank, step, a, b) do { step(bank, a, b); x70_callback_returned(); } while (0)
#include "../../../include/fm_cardio_callbacks.h"
FM_CARDIO_STATUS_CALLBACKS(FM_cardioXp5FolderMade, FM_CardioStep_folderMade);
/* A delete, or a listing: its job is filled already. */
FM_CARDIO_STATUS_CALLBACKS(FM_cardioXp5Answered, FM_CardioStep_answered);

_Static_assert(CARDIO_XP5_SD_DRIVE_INDEX < 4u, "sd_drive_index must fit in fs_drive_mount_kind[4]");
int FM_CardioXp5_drive(void) { return (int)CARDIO_XP5_SD_DRIVE_INDEX; }

int FM_CardioProvider_makeFolder(int bank, const char *path)
{
    x70_callback_issued();
    return submit(OP_MKDIR, (void (*)(void))FM_cardioXp5FolderMade[bank], 0, 0, 0, 0, 0, path);
}

/* Asked on the worker, inside the callback of the folder before it. */
int FM_CardioProvider_makeFolderNow(const char *path)
{
    return FM_CardioXp5_makeFolder(path);
}

void FM_CardioProvider_list(int bank, struct FM_CardioJob *job, enum FM_CardioListing listing)
{
    char path[48];
    FM_CardioQueue_path(job, path, 0, 0);
    x70_callback_issued();
    if (submit(OP_LIST, (void (*)(void))FM_cardioXp5Answered[bank], 0, 0, job, 0, listing, path) != 0)
        FM_CardioQueue_finish(job, FM_CARDIO_REFUSED);
}

void FM_CardioProvider_delete(int bank, struct FM_CardioJob *job, const char *path)
{
    x70_callback_issued();
    /* A refused request has returned its issue: the job fails now. */
    if (submit(OP_UNLINK, (void (*)(void))FM_cardioXp5Answered[bank], 0, 0, 0, 0, 0, path) != 0)
        FM_CardioQueue_finish(job, FM_CARDIO_REFUSED);
}

unsigned int FM_CardioProvider_capabilities(void)
{
    return FM_CARDIO_SENSED_PRESENCE | FM_CARDIO_LISTING | FM_CARDIO_LISTED_FOLDERS | FM_CARDIO_RANGE_READS |
        FM_CARDIO_CHECKED_WRITES | FM_CARDIO_DELETES | FM_CARDIO_WATCHDOG | FM_CardioXp5_capabilities();
}

int storage_current_drive_wrapper(void)
{
    return 'A' + FM_CardioXp5_drive();
}

int dispatch_elapsed_milliseconds(int start_ticks)
{
    return (int)(tx_time_get() * TICK_MS) - start_ticks * (int)TICK_MS;
}

/* The SD card slot's mount word: removal empties it. */
int FM_CardioProvider_present(void)
{
    return fs_drive_mount_kind[FM_CardioXp5_drive()] != DRIVE_EMPTY;
}

int FM_CardioProvider_reportsRemovals(void) { return 0; }

FM_CardState FM_cardState(void) { return FM_CardioQueue_sampledState(); }

