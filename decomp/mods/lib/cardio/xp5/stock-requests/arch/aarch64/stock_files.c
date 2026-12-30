/* The worker as a registered stock task that sends whole-file requests (found on the X-E5 1.12). The
 * stock file functions (fs_file_write and the others) work only on the storage task filecont1 (and the
 * UI task): called from a mod's own thread, even a registered stock task, a file write fails. Stock's own tasks post a whole-file request
 * to filecont1 instead, and it replaces or reads the file there. Both requests need a registered stock
 * task as the caller (lib/stock-task): the SD card worker is one.
 *
 * Reading is asynchronous: filecont1 calls read_done, which wakes the worker through a ThreadX queue.
 * Writing waits for the result inside the request when no callback is given.
 *
 * No job begins while stock has a file of its own open on the SD card drive or a series is being
 * shot (stock_idle.h): stock saves a still some time after the shooting screen is back, and nothing
 * of ours is sent into that save. A job that has begun still meets a file stock opens after it: a
 * write is sent only once the worker, looking every 20 ms, saw 100 ms without a stock file, and the
 * write, a stream's block or a delete is refused with STOCK_BUSY after 5 s, or when the SD card went
 * meanwhile. filecont1 creates the folders of the path itself. */
#include <string.h>
#include "x70mod.h"
#include "api.h"
#include "stock_idle.h"
#include "../../../include/fm_cardio_xp5_storage.h"
#include "cardio_xp5_stock_requests_target.generated.h"

#define TX_QUEUE_BYTES 0x68u
#define WHOLE_SLOTS 4u
#define REPLY_WAIT_TICKS 1000u          /* 10 s at the 10 ms tick */
#define IDLE_PAUSE_TICKS 2u             /* 20 ms between looks at stock's open files */
#define IDLE_QUIET_LOOKS 5u             /* 100 ms without one */
#define IDLE_LIMIT_LOOKS 250u           /* 5 s, then the write is refused */
#define STOCK_BUSY 0x7b                 /* not a stock status: stock kept a file open */
#define STOCK_PLAIN_PATH 1              /* a path outside DCIM's picture names */
#define STOCK_OPEN_APPEND 1u            /* an existing file, for writing at its end */
#define STOCK_DELETE_PATH_BYTES 48u     /* the delete request's path field, copied unchecked */
#define STOCK_PATH_BYTES 52u            /* the open request's, likewise */

X70_SHARED static unsigned long long reply_queue[TX_QUEUE_BYTES / 8];
X70_SHARED static unsigned int reply_area[4];
X70_SHARED static volatile unsigned int reply_ready;
X70_SHARED static volatile unsigned long long reply_serial;
X70_SHARED static volatile unsigned int reply_status, reply_done;

static int reply_queue_ready(void)
{
    if (!reply_ready) {
        if (tx_queue_create_checked(reply_queue, "fujimod reply", 1, reply_area, sizeof reply_area,
                                    TX_QUEUE_BYTES) != 0)
            return 0;
        reply_ready = 1;
    }
    return 1;
}

static void read_done(unsigned long long argument, unsigned int status, int done)
{
    unsigned int message = 1;
    if (argument != reply_serial) return;     /* a request that timed out */
    reply_status = status;
    reply_done = (unsigned int)done;
    (void)tx_queue_send(reply_queue, &message, 0);
}

static int read_file(const char *path, void *buffer, unsigned int size,
                     unsigned long long offset, unsigned int *done)
{
    unsigned int message[1];
    int status;
    if (!reply_queue_ready())
        return FM_CARDIO_XP5_FAILED;
    while (tx_queue_receive(reply_queue, message, 0) == 0) {}   /* drop a late reply */
    reply_serial = reply_serial + 1;
    *done = 0;
    status = stock_file_read_async(path, buffer, size, offset, read_done, reply_serial, 0);
    if (status) return status;
    if (tx_queue_receive(reply_queue, message, REPLY_WAIT_TICKS) != 0) {
        reply_serial = reply_serial + 1;                         /* ignore the reply if it comes */
        return FM_CARDIO_XP5_FAILED;
    }
    *done = reply_done;
    return (int)reply_status;
}

/* Files of ours open in stock's table: an append handle between its first block and its close. */
X70_SHARED static volatile unsigned int own_files;

static unsigned int stock_files(void *context)
{
    unsigned int open = FM_CardioXp5_filesOpen((const volatile unsigned char *)(uintptr_t)
        (CARDIO_XP5_STOCK_REQUESTS_STOCK_OPEN_FILE_TABLE +
         (uintptr_t)FM_CardioXp5_drive() * CARDIO_XP5_STOCK_REQUESTS_STOCK_OPEN_FILE_DRIVE_BYTES));
    (void)context;
    return open > own_files ? open - own_files : 0;
}

/* A timed wait on the reply queue: a late read reply only ends one pause early. The slot is looked
 * at, so that an SD card taken out during the wait is missed. */
static void idle_pause(void *context)
{
    unsigned int message[1];
    (void)context;
    (void)tx_queue_receive(reply_queue, message, IDLE_PAUSE_TICKS);
    (void)FM_CardioQueue_look();
}

X70_SHARED volatile unsigned int FM_cardioXp5WriteRefusals;

static int wait_idle(unsigned int quiet)
{
    if (!reply_queue_ready())
        return FM_CARDIO_XP5_FAILED;
    if (!FM_CardioXp5_waitIdle(stock_files, idle_pause, 0, quiet, IDLE_LIMIT_LOOKS)) {
        FM_cardioXp5WriteRefusals = FM_cardioXp5WriteRefusals + 1;
        return STOCK_BUSY;
    }
    /* What was to be written belongs to the SD card the job began on. */
    return FM_CardioQueue_activeWriteRefusal() ? FM_CARDIO_XP5_FAILED : 0;
}

X70_SHARED static struct FM_CardioXp5Hold hold;

int FM_CardioXp5_stockHolds(unsigned int now)
{
    return FM_CardioXp5_holds(&hold, now, stock_files(0));
}

int FM_CardioXp5_stockWatched(void)
{
    return FM_CardioXp5_holdWatched(&hold);
}

void FM_CardioXp5_captureHold(int on, unsigned int now)
{
    FM_CardioXp5_holdSeries(&hold, on, now);
}

int FM_CardioXp5_captureHeld(unsigned int now)
{
    return FM_CardioXp5_seriesHolds(&hold, now, stock_files(0));
}

static int write_file(const char *path, const void *buffer, int size)
{
    int status = wait_idle(IDLE_QUIET_LOOKS);
    return status ? status : stock_file_write(path, buffer, size, 0, 0);
}

/* The blocks of a stream after its first, which write_file stored: the first call opens that file at
 * its end, and the handle stays open until append_close. Each block still waits while stock has a
 * file open, but needs no quiet time of its own. */
static int append_file(const char *path, unsigned int *handle, const void *buffer, int size)
{
    unsigned int done = 0;
    int status;
    if (strlen(path) >= STOCK_PATH_BYTES)
        return 1;
    status = wait_idle(*handle ? 1u : IDLE_QUIET_LOOKS);
    if (status) return status;
    if (!*handle) {
        status = stock_file_open(STOCK_PLAIN_PATH, path, STOCK_OPEN_APPEND, 0, handle);
        if (status) { *handle = 0; return status; }
        own_files = own_files + 1;
    }
    status = stock_handle_write(STOCK_PLAIN_PATH, buffer, (unsigned int)size, *handle, 0, &done);
    return status ? status : done == (unsigned int)size ? 0 : FM_CARDIO_XP5_FAILED;
}

static int append_close(unsigned int handle)
{
    int status = stock_handle_close(STOCK_PLAIN_PATH, handle, 0, 0);
    /* No longer counted as ours, whatever the close returned: were it still open, writes would be
     * refused, while a count left too high would hide a file of stock's. */
    if (own_files) own_files = own_files - 1;
    return status;
}

/* Only a path outside DCIM's picture names: stock does more than this request when it deletes one of
 * its pictures. */
static int delete_file(const char *path)
{
    int status;
    if (strlen(path) >= STOCK_DELETE_PATH_BYTES)
        return 1;
    status = wait_idle(IDLE_QUIET_LOOKS);
    return status ? status : stock_file_delete(STOCK_PLAIN_PATH, path);
}

/* lib/stock-task */
extern int x70_stock_task_start(void (*entry)(unsigned long long), unsigned long long argument,
                                void *stack, unsigned int stack_bytes, unsigned int priority);
extern void x70_stock_task_stop(int id);

int FM_CardioXp5_startThread(struct FM_CardioXp5Thread *thread, void (*entry)(unsigned long long), u32 argument)
{
    int id = x70_stock_task_start(entry, argument, thread->stack, WORKER_STACK_BYTES, WORKER_PRIORITY);
    if (id <= 0) return -1;
    thread->stock_id = id;
    return 0;
}

void FM_CardioXp5_stopThread(struct FM_CardioXp5Thread *thread)
{
    x70_stock_task_stop(thread->stock_id);
    if (!reply_ready) return;
    (void)tx_queue_delete(reply_queue);
    reply_ready = 0;
}

/* A write replaces the whole file, and only a stream adds to it: nothing is written into one. */
unsigned int FM_CardioXp5_capabilities(void)
{
    return FM_CARDIO_SEQUENTIAL_WRITES;
}

/* An open file is a path, a mode (0 read, 1 write, 2 append) and a read offset. An append handle opens
 * and closes, and refuses every seek and write: a write at offset 0 takes the refused seek as stock's
 * answer for an empty file, closes the handle and writes in create mode, which is the whole-file write.
 * It therefore replaces the file on these bodies, so pass the whole text, as lib/settings does. A
 * second write on one handle is a stream's next block: it goes through stock's own append handle,
 * opened then and closed with ours, because another whole-file write would leave only the last block
 * in the file. */
struct whole_file {
    int used, mode, written;
    unsigned int append;                 /* stock's handle for the blocks after the first; 0: none */
    long long offset;
    char path[PATH_BYTES];
};
X70_SHARED static struct whole_file whole_files[WHOLE_SLOTS];

static int whole_slot(const struct request *r)
{
    int slot = r->handle - 1;
    return slot >= 0 && slot < (int)WHOLE_SLOTS && whole_files[slot].used ? slot : -1;
}

/* The stock volume answers directory and file functions on the worker only after the storage task
 * has served one whole-file request (emulator: every list fails with FM_CARDIO_XP5_FAILED until then). Issue one
 * small read before the first request of any kind, once, whatever it returns. It never writes. */
X70_SHARED static volatile int volume_primed;

static void prime_volume(void)
{
    char path[] = "A:\\FUJIMOD\\.PRIME";
    unsigned char byte;
    unsigned int done = 0;
    if (volume_primed) return;
    volume_primed = 1;
    path[0] = (char)('A' + FM_CardioXp5_drive());
    (void)read_file(path, &byte, 1, 0, &done);
}

void FM_CardioXp5_run(struct request *r)
{
    int status = 0, slot;
    unsigned int done = 0;
    prime_volume();
    switch (r->op) {
    case OP_OPEN: {
        unsigned int i, n = 0;
        for (slot = 0; slot < (int)WHOLE_SLOTS && whole_files[slot].used; slot++) {}
        if (slot == (int)WHOLE_SLOTS) { ((FM_CardioValueCallback)r->callback)(FM_CARDIO_XP5_FAILED, 0); break; }
        for (i = 0; r->path[i] && n < PATH_BYTES - 1; i++) whole_files[slot].path[n++] = r->path[i];
        whole_files[slot].path[n] = 0;
        whole_files[slot].mode = r->mode;
        whole_files[slot].offset = 0;
        whole_files[slot].written = 0;
        whole_files[slot].append = 0;
        whole_files[slot].used = 1;
        ((FM_CardioValueCallback)r->callback)(0, slot + 1);
        break;
    }
    case OP_READ:
        slot = whole_slot(r);
        if (slot < 0 || whole_files[slot].mode != 0) { ((FM_CardioValueCallback)r->callback)(FM_CARDIO_XP5_FAILED, 0); break; }
        status = read_file(whole_files[slot].path, r->buffer, (unsigned int)r->size,
                                       (unsigned long long)whole_files[slot].offset, &done);
        if (status) { done = 0; if (FM_CardioXp5_missing(whole_files[slot].path, 0)) status = FM_CARDIO_MISSING; }
        else whole_files[slot].offset += done;
        ((FM_CardioValueCallback)r->callback)(status, (int)done);
        break;
    case OP_WRITE:
        slot = whole_slot(r);
        if (slot < 0 || whole_files[slot].mode != 1) { ((FM_CardioValueCallback)r->callback)(FM_CARDIO_XP5_FAILED, 0); break; }
        status = whole_files[slot].written
            ? append_file(whole_files[slot].path, &whole_files[slot].append, r->buffer, r->size)
            : write_file(whole_files[slot].path, r->buffer, r->size);
        if (!status) whole_files[slot].written = 1;
        ((FM_CardioValueCallback)r->callback)(status, status ? 0 : r->size);
        break;
    case OP_CLOSE:
        slot = whole_slot(r);
        if (slot < 0) { ((FM_CardioStatusCallback)r->callback)(FM_CARDIO_XP5_FAILED); break; }
        if (whole_files[slot].append) status = append_close(whole_files[slot].append);
        whole_files[slot].used = 0;
        ((FM_CardioStatusCallback)r->callback)(status);
        break;
    case OP_SEEK:
        slot = whole_slot(r);
        if (slot >= 0 && whole_files[slot].mode == 2) slot = -1;   /* append: no place to seek to */
        if (slot >= 0 && r->mode == 0) whole_files[slot].offset = r->offset;
        ((FM_CardioStatusCallback)r->callback)(slot >= 0 && r->mode == 0 ? 0 : FM_CARDIO_XP5_FAILED);
        break;
    case OP_MKDIR:
        /* Nothing on this thread: the whole-file write creates the path's folders on filecont1,
         * where stock's own writers do, and reports a failure there. */
        ((FM_CardioStatusCallback)r->callback)(0);
        break;
    case OP_LIST:
        ((FM_CardioStatusCallback)r->callback)(FM_CardioXp5_list(r->path, r->mode, r->buffer));
        break;
    case OP_UNLINK:
        status = delete_file(r->path);
        if (status && FM_CardioXp5_missing(r->path, 0)) status = FM_CARDIO_MISSING;
        ((FM_CardioStatusCallback)r->callback)(status);
        break;
    }
}
