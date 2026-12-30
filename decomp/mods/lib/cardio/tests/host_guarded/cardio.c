/* Host harness for lib/cardio's guarded Cortex-A7 SD card switches (guarded_target.h): the
 * task-context request issue, the handle and token checks, lost-request recovery, the stock-busy
 * gate, the drive guard, the shot window and the capture-state rule; the S1-switch and open-still-file
 * shot gates, the lost-request latch, checked writes and their execution gate.
 */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "fm_cardio.h"
#include "fm_cardio_events.h"
#include "fm_cardio_xpp_state.h"
#undef READ
#undef Q
#ifdef XPP_CARDIO_WORKER
#include <pthread.h>
static _Thread_local int FM_host_owner;
static volatile int FM_host_pending;
static int FM_host_closing;
static void (*FM_host_enter_action)(void);
static pthread_mutex_t FM_native_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t FM_native_condition = PTHREAD_COND_INITIALIZER;
static int FM_native_block, FM_native_entered;
static int (*const FM_raw_busy)(void) = FM_Cardio_busy;
static int (*const FM_raw_read)(struct FM_CardioJob *, const char *, const char *, char *, int) = FM_Cardio_read;
static int (*const FM_raw_write)(struct FM_CardioJob *, FM_CardioMedium, const char *, const char *, char *, int) = FM_Cardio_write;
int FM_CardioWorker_owner(void) { return FM_host_owner; }
int FM_CardioWorker_ready(void) { return !FM_host_closing; }
int FM_CardioWorker_enter(void)
{
    if (FM_host_enter_action) {
        void (*action)(void) = FM_host_enter_action;
        FM_host_enter_action = 0;
        action();
    }
    return !FM_host_closing;
}
int FM_CardioWorker_closing(void) { return FM_host_closing; }
void FM_CardioWorker_leave(void) {}
void FM_CardioWorker_wake(void) { __sync_lock_test_and_set(&FM_host_pending, 1); }
static void FM_host_step(void)
{
    if (!__sync_lock_test_and_set(&FM_host_pending, 0)) return;
    FM_host_owner = 1;
    FM_CardioWorker_drain();
    FM_host_owner = 0;
}
static int FM_host_busy(void)
{
    int result;
    FM_host_step(); result = FM_Cardio_busy(); FM_host_step(); return result;
}
static int FM_host_read(struct FM_CardioJob *job, const char *folder,
                        const char *name, char *buffer, int size)
{
    int result = FM_Cardio_read(job, folder, name, buffer, size);
    FM_host_step(); return result;
}
static int FM_host_write_at(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder,
                            const char *name, char *buffer, int size, unsigned int offset)
{
    int result = FM_Cardio_writeAt(job, medium, folder, name, buffer, size, offset);
    FM_host_step(); return result;
}
static int FM_host_write(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder,
                         const char *name, char *buffer, int size)
{
    int result = FM_Cardio_write(job, medium, folder, name, buffer, size);
    FM_host_step(); return result;
}
static int FM_host_write_checked(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder,
                                 const char *name, char *buffer, int size,
                                 int (*proceed)(struct FM_CardioJob *),
                                 void (*closing)(struct FM_CardioJob *))
{
    int result = FM_Cardio_writeChecked(job, medium, folder, name, buffer, size, proceed, closing);
    FM_host_step(); return result;
}
/* Ordinary cases deliver one worker turn explicitly after each caller poll.
 * Queue ordering cases call the public APIs directly. */
#define FM_Cardio_busy FM_host_busy
#define FM_Cardio_read FM_host_read
#define FM_Cardio_writeAt FM_host_write_at
#define FM_Cardio_write FM_host_write
#define FM_Cardio_writeChecked FM_host_write_checked
#endif

unsigned char cardio_host_stock[0x100] __attribute__((aligned(8)));
int cardio_host_drive_index[26];
unsigned long cardio_host_drive_exports[26];
unsigned int cardio_host_fs_map[32];
unsigned char *cardio_host_fs_slots;
unsigned int cardio_host_fs_slot_last;
static unsigned char fs_slot[0x100];
static unsigned char open_exports[0x80] __attribute__((aligned(8)));
static void (*seek_callback)(int);
static unsigned int seek_expected;

extern volatile unsigned int FM_cardioLost, FM_cardioRetries, FM_cardioLeaks;
extern volatile unsigned int FM_cardioZeroOpens, FM_cardioForeignOpens, FM_cardioBadHandles;
extern volatile unsigned int FM_cardioDriveRefusals, FM_cardioStockWaits;
extern volatile unsigned int FM_cardioShotWaits;

static int now, s1_level, next_token, opens, reads, closes, writes, close_size, open_mode;
static unsigned int seek_offset, seeks;
static unsigned int completions;
static void (*open_callback)(int, int);
static void (*read_callback)(int, int);
static void (*close_callback)(int);
static void (*write_callback)(int, int);
static int read_handle, close_handle;
static int *device;
int *storage_context_slot;
#ifdef XPP_CARDIO_BATCH
static int inject_foreign_presence;
static void (*inject_presence_action)(void);
void FM_CardioXpp_noteMediaMessage(unsigned int queue, const unsigned int *packet);
#endif

void cardio_host_event(const void *payload) { (void)payload; completions++; }
/* The guarded targets use the device presence word, with no extra mount gate. */
int FM_CardioXpp_driveMounted(void) { return 1; }
int FM_CardioXpp_selected(void)
{
    const volatile int *device_context = storage_context_slot;
#ifdef XPP_CARDIO_BATCH
    if (inject_foreign_presence) {
        const unsigned int packet[] = { XPP_CARDIO_READ_REQUEST, 4, 0 };
        inject_foreign_presence = 0;
        FM_CardioXpp_noteMediaMessage(7, packet);
    }
    if (inject_presence_action) {
        void (*action)(void) = inject_presence_action;
        inject_presence_action = 0;
        action();
    }
#endif
    return device_context && device_context[0x114 / sizeof *device_context] != -1;
}
void x70_callback_issued(void) {}
void x70_callback_returned(void) {}
int dispatch_elapsed_milliseconds(int start_ticks) { return now - start_ticks; }
int gpio_input_get(unsigned int id) { assert(id == 0); return s1_level; }
#ifndef XPP_CARDIO_NO_LIST
/* The listing cases drive lib/cardio's find-first (0x1370) and find-next (0x1371)
 * requests through a fake media task: the posted packet is recorded here and the
 * case answers it with find_answer(). The other request tests never list. */
volatile unsigned char storage_media_queue;

struct cardio_host_message {
    unsigned short code;
    unsigned char category, queue;
    unsigned int size;
    const void *payload;
};

static void (*find_callback)(int);
static unsigned char *find_details;
static unsigned char find_payload[96];
static int find_requests;
static unsigned int find_code;
#ifdef XPP_CARDIO_OTA_BATCH
/* The OTA batch case reads the same recorded request under its own names. */
#define list_callback find_callback
#define list_request_code find_code
#endif

/* The recorded find-first payload's pattern (callback, record, path[32], pattern[16]). */
static const char *find_pattern(void)
{
    return (const char *)find_payload + sizeof find_callback + sizeof find_details + 32;
}

int storage_send_request_packet(const void *message)
{
    const struct cardio_host_message *m = message;
    assert(m->size <= sizeof find_payload);
    /* find first and next, and the folder pair */
    assert(m->code == 0x1370u || m->code == 0x1371u || m->code == 0x1372u || m->code == 0x1373u);
    find_code = m->code;
    memcpy(find_payload, m->payload, m->size);
    /* Both payloads start with the callback and its details buffer. */
    memcpy(&find_callback, find_payload, sizeof find_callback);
    memcpy(&find_details, find_payload + sizeof find_callback, sizeof find_details);
    find_requests += 1;
    assert(find_callback && find_details);
    return 0;
}
unsigned int dispatch_current_task(void) { return 7; }
int storage_media_ready(int drive) { (void)drive; return 0; }

/* Answers the recorded find request on the media task: status 0 fills the stock
 * record (path at 0, attributes +0x30, size +0x34, allocated +0x38, created text
 * +0x3c, written text +0x50), any other status reports no more entries or a
 * failure. Each answer ends with the worker step that runs the callback's body. */
static void find_answer(int status, const char *path, unsigned char attributes,
                        unsigned int bytes, const char *created, const char *written)
{
    unsigned int i;
    assert(find_requests == 1);
    find_requests = 0;
    if (status == 0) {
        memset(find_details, 0, 120);
        for (i = 0; path[i] && i < 47; ++i) find_details[i] = (unsigned char)path[i];
        find_details[0x30] = attributes;
        find_details[0x34] = (unsigned char)bytes;
        find_details[0x35] = (unsigned char)(bytes >> 8);
        find_details[0x36] = (unsigned char)(bytes >> 16);
        find_details[0x37] = (unsigned char)(bytes >> 24);
        for (i = 0; created[i] && i < 20; ++i) find_details[0x3c + i] = (unsigned char)created[i];
        for (i = 0; written[i] && i < 20; ++i) find_details[0x50 + i] = (unsigned char)written[i];
    }
    find_callback(status);
    (void)FM_Cardio_busy();                /* the callback only records; run its body */
}
#endif

/* The drive's open export (wait argument 0): returns the token its builder issued. */
static int open_export(void (*callback)(int, int), const char *path, int mode, int wait)
{
#ifdef XPP_CARDIO_WORKER
    assert(FM_host_owner);
    pthread_mutex_lock(&FM_native_mutex);
    if (FM_native_block) {
        FM_native_entered = 1;
        pthread_cond_broadcast(&FM_native_condition);
        while (FM_native_block) pthread_cond_wait(&FM_native_condition, &FM_native_mutex);
    }
    pthread_mutex_unlock(&FM_native_mutex);
#endif
    assert(path[0] == 'A' && path[1] == ':' && mode >= 0 && mode <= 2 && wait == 0);
    open_mode = mode;
    open_callback = callback;
    opens++;
    return next_token;
}
int storage_open_file_async(void (*callback)(int, int), const char *path, int mode)
{ (void)callback; (void)path; (void)mode; abort(); }
#ifdef XPP_CARDIO_READONLY
static void (*read_only_callback)(int);
static char read_only_path[48];
static int read_only_option;
/* Stock's protect request. */
int storage_request_readonly_path(void (*callback)(int), const char *path, int option)
{
    read_only_callback = callback;
    assert(strlen(path) < sizeof read_only_path);
    strcpy(read_only_path, path);
    read_only_option = option;
    return 0;
}
#endif
int storage_read_async_wrapper(void (*callback)(int, int), int handle, int size, void *buffer)
{
#ifdef XPP_CARDIO_WORKER
    assert(FM_host_owner);
#endif
    assert(size > 0 && buffer);
    read_callback = callback;
    read_handle = handle;
    reads++;
    return 0;
}
int storage_entry_async(void (*callback)(int), int handle, int size, int zero)
{
#ifdef XPP_CARDIO_WORKER
    assert(FM_host_owner);
#endif
    assert(zero == 0);
    close_size = size;
    close_callback = callback;
    close_handle = handle;
    closes++;
    return 0;
}
int storage_write_file_async(void (*callback)(int, int), int handle, int size, const void *buffer)
{
#ifdef XPP_CARDIO_WORKER
    assert(FM_host_owner);
#endif
    assert(size > 0 && buffer && handle);
    write_callback = callback;
    writes++;
    return 0;
}
void storage_seek_async(void (*callback)(int), void *handle, unsigned int low, int high, int origin)
{
#ifdef XPP_CARDIO_WORKER
    assert(FM_host_owner);
#endif
    /* A range test names the offset it expects; other tests record seeks. */
    assert(handle && high == 0 && origin == 0);
    assert(!seek_expected || low == seek_expected);
    seek_offset = low;
    ++seeks;
    seek_callback = callback;
}

static void reset(void)
{
    memset(device, 0, 0x200);
    device[0x114 / 4] = 1;
    storage_context_slot = device;
    memset(cardio_host_stock, 0, sizeof cardio_host_stock);
    memset(cardio_host_drive_index, 0xff, sizeof cardio_host_drive_index);
    cardio_host_drive_index[0] = 0;
    {
        unsigned long entry = (unsigned long)open_export;
        memcpy(open_exports + XPP_CARDIO_OPEN_EXPORT, &entry, sizeof entry);
    }
    cardio_host_drive_exports[0] = (unsigned long)open_exports;
    now = 100000;
    s1_level = 1;               /* released (active low) */
    next_token = 0x21;
    opens = reads = closes = writes = 0;
    seeks = seek_offset = 0;
    close_size = open_mode = -1;
    completions = 0;
    open_callback = 0;
    read_callback = 0;
    close_callback = 0;
    write_callback = 0;
    seek_callback = 0;
    seek_expected = 0;
    memset(cardio_host_fs_map, 0, sizeof cardio_host_fs_map);
    memset(fs_slot, 0, sizeof fs_slot);
    cardio_host_fs_slots = fs_slot;
    cardio_host_fs_slot_last = 0;
#ifndef XPP_CARDIO_NO_LIST
    find_callback = 0;
    find_details = 0;
    find_requests = 0;
#endif
}

static void finish_read(struct FM_CardioJob *job, int handle)
{
    assert(read_callback && read_handle == handle);
    read_callback(0, 5);
    assert(closes == 0);             /* recorded on the media task, issued at the next poll */
    (void)FM_Cardio_busy();
    assert(close_callback && close_handle == handle);
    close_callback(0);
    (void)FM_Cardio_busy();
    assert(job->state == FM_CARDIO_DONE && job->status == 0 && job->length == 5);
}

/* A callback only records; the chain's next request is issued from the polling task. */
static void test_task_issue(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    reset();
    assert(FM_Cardio_read(&job, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == 0);
    assert(opens == 1 && open_callback);
    open_callback(0, 0x21);
    assert(reads == 0 && job.state == FM_CARDIO_BUSY);
    (void)FM_Cardio_busy();
    assert(reads == 1);
    finish_read(&job, 0x21);
    assert(completions == 1 && !FM_Cardio_busy());
}

/* Status 0 with handle 0 (no completion token was free): no stub sees it. */
static void test_zero_handle(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    reset();
    assert(FM_Cardio_read(&job, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == 0);
    open_callback(0, 0);
    (void)FM_Cardio_busy();
    assert(reads == 0 && closes == 0);
    assert(job.state == FM_CARDIO_FAILED && job.status == FM_CARDIO_BAD_HANDLE);
    assert(FM_cardioZeroOpens == 1);
}

/* A handle the open's builder did not issue: refused, and the issued token counts as leaked. */
static void test_foreign_handle(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    reset();
    assert(FM_Cardio_read(&job, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == 0);
    open_callback(0, 0x99);
    (void)FM_Cardio_busy();
    assert(reads == 0 && job.status == FM_CARDIO_BAD_HANDLE);
    assert(FM_cardioForeignOpens == 1 && FM_cardioLeaks == 1);
}

static void test_zero_open_budget(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    int i;
    reset();
    for (i = 0; i < XPP_CARDIO_MAX_LEAKS; i++) {
        assert(FM_Cardio_read(&job, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == 0);
        open_callback(0, 0);
        (void)FM_Cardio_busy();
        assert(job.status == FM_CARDIO_BAD_HANDLE);
    }
    assert(FM_Cardio_read(&job, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == -1);
    assert(opens == XPP_CARDIO_MAX_LEAKS && reads == 0 && closes == 0);
}

static void test_many_completed_jobs(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    int i;
    reset();
    for (i = 0; i < 1000; i++) {
        assert(FM_Cardio_read(&job, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == 0);
        open_callback(0, next_token);
        (void)FM_Cardio_busy();
        read_callback(0, 1);
        (void)FM_Cardio_busy();
        close_callback(0);
        (void)FM_Cardio_busy();
        assert(job.state == FM_CARDIO_DONE && job.status == 0);
        assert(!FM_Cardio_busy() && FM_cardioLeaks == 0 && FM_cardioZeroOpens == 0);
        now += 3000;
    }
    assert(opens == 1000 && reads == 1000 && closes == 1000);
}

#ifdef XPP_CARDIO_WORKER
static void *FM_host_blocked_worker(void *unused)
{
    (void)unused;
    FM_host_step();
    return NULL;
}

static void test_blocked_worker_leaves_timer_poll_bounded(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    pthread_t thread;
    int i;
    reset();
    FM_native_block = 1;
    FM_native_entered = 0;
    assert(FM_raw_read(&job, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == 0);
    assert(opens == 0);                 /* caller only published the request */
    assert(!pthread_create(&thread, NULL, FM_host_blocked_worker, NULL));
    pthread_mutex_lock(&FM_native_mutex);
    while (!FM_native_entered) pthread_cond_wait(&FM_native_condition, &FM_native_mutex);
    pthread_mutex_unlock(&FM_native_mutex);
    now += 180000;                      /* longer than every job/orphan timeout */
    for (i = 0; i < 10000; ++i) assert(FM_raw_busy());
    assert(job.state == FM_CARDIO_BUSY && opens == 0);
    /* A call still inside stock retains its bank and buffer ownership. */
    pthread_mutex_lock(&FM_native_mutex);
    FM_native_block = 0;
    pthread_cond_broadcast(&FM_native_condition);
    pthread_mutex_unlock(&FM_native_mutex);
    assert(!pthread_join(thread, NULL));
    assert(opens == 1);
    assert(!job.lost && FM_cardioLost == 0 && FM_cardioLeaks == 0);
    assert(FM_raw_busy());
    FM_host_step();
    assert(!job.lost && FM_cardioLost == 0); /* fresh budget after issue returns */
    open_callback(0, next_token);
    assert(FM_raw_busy() && reads == 0); /* caller cannot run the continuation */
    FM_host_step();
    assert(reads == 1);
    finish_read(&job, next_token);
}

static void test_abandon_before_worker_open(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    reset();
    assert(FM_raw_read(&job, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == 0);
    assert(job.state == FM_CARDIO_BUSY && opens == 0);
    FM_Cardio_abandon(&job);
    assert(job.state == FM_CARDIO_FAILED && job.status == -1);
    FM_host_step();
    assert(opens == 0 && !open_callback && !FM_raw_busy());
}

static void test_media_replaced_before_worker_write(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64] = "settings";
    reset();
    assert(FM_raw_write(&job, FM_CardioCurrentMedium(), "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == 0);
    assert(job.state == FM_CARDIO_BUSY && opens == 0);
    device[0x114 / 4] = -1;
    assert(!FM_Cardio_ready());
    device[0x114 / 4] = 1;
    assert(FM_Cardio_ready() && FM_Cardio_mediaEpoch() == 1);
    FM_host_step();
    assert(opens == 0 && !open_callback && writes == 0);
    assert(job.state == FM_CARDIO_FAILED && job.status == FM_CARDIO_WRITES_REFUSED);
    assert(!FM_raw_busy());
}

static void test_unchecked_write_rejected_at_execution(int remove_media)
{
    struct FM_CardioJob job = {0};
    char buffer[64] = "settings";
    reset();
    assert(FM_raw_write(&job, FM_CardioCurrentMedium(), "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == 0);
    assert(opens == 0);
    FM_host_step();
    assert(opens == 1 && open_callback && open_mode == 1 && job.state == FM_CARDIO_BUSY);
    assert(FM_CardioXpp_openExecuting((const void *)open_callback) == 1);
    if (remove_media) {
        device[0x114 / 4] = -1;
        assert(!FM_Cardio_ready());
        device[0x114 / 4] = 1;
        assert(FM_Cardio_ready() && FM_Cardio_mediaEpoch() == 1);
    } else {
        FM_Cardio_abandon(&job);
        assert(job.state == FM_CARDIO_FAILED && job.status == -1);
    }
    assert(FM_CardioXpp_openExecuting((const void *)open_callback) == 0);
    open_callback(8, 0);               /* stock rejects the invalid mode before opening */
    FM_host_step();
    assert(job.state == FM_CARDIO_FAILED && writes == 0 && closes == 0);
    assert(!FM_raw_busy());
}

#ifdef XPP_CARDIO_DELETE
static void (*delete_callback)(int);

void storage_request_delete_path(void (*callback)(int), const char *path)
{
    assert(FM_CardioWorker_owner());
    assert(strcmp(path, "A:\\FUJIMOD\\CSETTING\\OLD.JSN") == 0);
    delete_callback = callback;
}

static void start_delete(struct FM_CardioJob *job)
{
    reset();
    assert(FM_Cardio_delete(job, FM_CardioCurrentMedium(), "FUJIMOD\\CSETTING", "*") == -1);
    assert(FM_Cardio_delete(job, FM_CardioCurrentMedium(), "FUJIMOD\\CSETTING", "OLD.JSN") == 0);
    assert(job->state == FM_CARDIO_BUSY && !delete_callback);
}

static void replace_media(void)
{
    device[0x114 / 4] = -1;
    assert(!FM_Cardio_ready());
    device[0x114 / 4] = 1;
    assert(FM_Cardio_ready() && FM_Cardio_mediaEpoch() == 1);
}

static void test_delete_worker(void)
{
    struct FM_CardioJob job = {0};
    start_delete(&job);
    FM_host_step();
    assert(delete_callback && job.state == FM_CARDIO_BUSY);
    assert(FM_CardioXpp_deleteExecuting((const void *)delete_callback));
    assert(FM_CardioXpp_deleteExecuting((const void *)storage_request_delete_path));
    delete_callback(0);
    assert(job.state == FM_CARDIO_BUSY);
    FM_host_step();
    assert(job.state == FM_CARDIO_DONE && FM_CardioWorker_idle());
}

static void test_delete_canceled_before_issue(int remove_media)
{
    struct FM_CardioJob job = {0};
    start_delete(&job);
    if (remove_media) replace_media();
    else FM_Cardio_abandon(&job);
    FM_host_step();
    assert(!delete_callback && job.state == FM_CARDIO_FAILED && FM_CardioWorker_idle());
    assert(job.status == (remove_media ? FM_CARDIO_WRITES_REFUSED : -1));
}

static void test_delete_canceled_before_execution(int remove_media, int observed)
{
    struct FM_CardioJob job = {0};
    start_delete(&job);
    FM_host_step();
    assert(delete_callback);
    if (!remove_media) FM_Cardio_abandon(&job);
    else if (observed) replace_media();
    else device[0x114 / 4] = -1;
    assert(!FM_CardioXpp_deleteExecuting((const void *)delete_callback));
    delete_callback(FM_CARDIO_WRITES_REFUSED);   /* execution gate drops native request */
    FM_host_step();
    assert(job.state == FM_CARDIO_FAILED && FM_CardioWorker_idle());
    assert(job.status == (remove_media ? FM_CARDIO_WRITES_REFUSED : -1));
}

static void test_delete_timeout(void)
{
    struct FM_CardioJob job = {0};
    start_delete(&job);
    FM_host_step();
    assert(delete_callback);
    now += XPP_CARDIO_REQUEST_TIMEOUT_MS + 1;
    assert(FM_raw_busy());
    FM_host_step();
    assert(job.state == FM_CARDIO_FAILED && job.status == FM_CARDIO_TIMED_OUT && job.lost);
    assert(!FM_CardioWorker_idle());
    assert(!FM_CardioXpp_deleteExecuting((const void *)delete_callback));
    delete_callback(FM_CARDIO_WRITES_REFUSED);
    FM_host_step();
    assert(job.status == FM_CARDIO_TIMED_OUT && FM_CardioWorker_idle());
}
#endif
#endif

/* A lost open (no callback for the request timeout while the media layer is idle) leaks its
 * token, and the read restarts once on a new bank. */
static void test_lost_open_restarts(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    reset();
    assert(FM_Cardio_read(&job, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == 0);
    assert(opens == 1);
    ((volatile unsigned int *)cardio_host_stock)[0] = 0x21;   /* stock still holds the lost token */
    (void)FM_Cardio_busy();                                  /* stamps the request clock */
    now += 5001;
    next_token = 0x22;
    (void)FM_Cardio_busy();
    assert(FM_cardioLost == 1 && FM_cardioLeaks == 1);
    assert(FM_cardioRetries == 1 && opens == 2);
    open_callback(0, 0x22);
    (void)FM_Cardio_busy();
    finish_read(&job, 0x22);
}

/* No job starts while stock does card I/O, nor without a registered drive. */
static void test_stock_and_drive_gates(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    reset();
    ((volatile unsigned int *)cardio_host_stock)[3] = 0x30;   /* a stock open file */
    assert(FM_Cardio_read(&job, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == -1);
    ((volatile unsigned int *)cardio_host_stock)[3] = 0;
    *(volatile unsigned int *)(cardio_host_stock + 0x44) = (unsigned int)(now - 500);
    assert(FM_Cardio_read(&job, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == -1);
    now += 2000;
    cardio_host_drive_index[0] = -1;
    assert(FM_Cardio_read(&job, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == -1);
    assert(FM_cardioDriveRefusals >= 1 && FM_cardioStockWaits == 2 && opens == 0);
    cardio_host_drive_index[0] = 0;
    assert(FM_Cardio_read(&job, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == 0);
}

#ifdef XPP_CARDIO_BATCH
void FM_CardioXpp_noteMediaMessage(unsigned int queue, const unsigned int *packet);

static int start_batch_read(struct FM_CardioJob *job, char *buffer)
{
    FM_Cardio_beginBatch(job);
    return FM_Cardio_read(job, "FUJIMOD\\RECIPES", "A.JSN", buffer, 64);
}

static void batch_packet(unsigned int code, unsigned int callback)
{
    const unsigned int packet[] = { code, 4, callback };
    FM_CardioXpp_noteMediaMessage(7, packet);
    *(unsigned int *)(cardio_host_stock + 0x44) = (unsigned int)now;
}

static void complete_batch_read(struct FM_CardioJob *job)
{
    *(unsigned int *)(cardio_host_stock + 0x50) = (unsigned int)(unsigned long)open_callback;
    batch_packet(XPP_CARDIO_OPEN_REQUEST, XPP_CARDIO_MEDIAMSG_OPEN_DONE);
    open_callback(0, next_token);
    (void)FM_Cardio_busy();
    batch_packet(XPP_CARDIO_READ_REQUEST, (unsigned int)(unsigned long)read_callback);
    read_callback(0, 5);
    (void)FM_Cardio_busy();
    batch_packet(XPP_CARDIO_CLOSE_REQUEST, (unsigned int)(unsigned long)close_callback);
    close_callback(0);
    (void)FM_Cardio_busy();
    assert(job->state == FM_CARDIO_DONE && job->length == 5);
}

static int start_batch_range(struct FM_CardioJob *job, char *buffer)
{
    return FM_Cardio_readAt(job, "FUJIMOD\\LUTS", "LOOK.CUB", buffer, 64, 4096);
}

static void complete_batch_range(struct FM_CardioJob *job, int foreign_seek)
{
    (void)FM_Cardio_busy();
    assert(open_callback);
    batch_packet(XPP_CARDIO_OPEN_REQUEST, (unsigned int)(unsigned long)open_callback);
    open_callback(0, next_token);
    (void)FM_Cardio_busy();
    assert(seek_callback);
    if (foreign_seek)
        batch_packet(XPP_CARDIO_SEEK_REQUEST, 0);
    batch_packet(XPP_CARDIO_SEEK_REQUEST, (unsigned int)(unsigned long)seek_callback);
    seek_callback(0);
    (void)FM_Cardio_busy();
    batch_packet(XPP_CARDIO_READ_REQUEST, (unsigned int)(unsigned long)read_callback);
    read_callback(0, 64);
    (void)FM_Cardio_busy();
    batch_packet(XPP_CARDIO_CLOSE_REQUEST, (unsigned int)(unsigned long)close_callback);
    close_callback(0);
    (void)FM_Cardio_busy();
    assert(job->state == FM_CARDIO_DONE && job->length == 64);
}

static void test_batch_range_read(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64] = {0};
    reset();
    cardio_host_stock[0x4c] = 7;
    *(unsigned int *)(cardio_host_stock + 0x44) = (unsigned int)now;
    seek_expected = 4096;
    FM_Cardio_beginBatch(&job);
    assert(start_batch_range(&job, buffer) == -1);
    now += XPP_CARDIO_MEDIA_QUIET_MS;
    assert(start_batch_range(&job, buffer) == 0);
    complete_batch_range(&job, 0);
    assert(start_batch_range(&job, buffer) == 0);
    complete_batch_range(&job, 1);
    assert(start_batch_range(&job, buffer) == -1);
    FM_Cardio_endBatch(&job);
}

static void test_batch_uses_only_owned_media_activity(void)
{
    struct FM_CardioJob job = {0}, other = {0};
    char buffer[64] = "test";
    reset();
    cardio_host_stock[0x4c] = 7;
    *(unsigned int *)(cardio_host_stock + 0x44) = (unsigned int)now;
    assert(start_batch_read(&job, buffer) == -1);
    now += XPP_CARDIO_MEDIA_QUIET_MS;
    assert(start_batch_read(&job, buffer) == 0);
    complete_batch_read(&job);

    /* The first completion can grant continuation if the native media
     * timestamp still matched admission at the owned open. */
    assert(start_batch_read(&job, buffer) == 0);
    complete_batch_read(&job);

    /* No continuation can bypass a stock token. */
    ((unsigned int *)cardio_host_stock)[3] = 0x30;
    assert(start_batch_read(&job, buffer) == -1);
    assert(FM_Cardio_read(&other, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == -1);
    ((unsigned int *)cardio_host_stock)[3] = 0;
    /* Proven ownership applies to ordinary clients as well as the batch. */
    assert(FM_Cardio_stockBusy() == 0);
    assert(start_batch_read(&job, buffer) == 0);
    batch_packet(XPP_CARDIO_READ_REQUEST, 0); /* a stock request during this read */
    complete_batch_read(&job);
    assert(start_batch_read(&job, buffer) == -1);
    assert(FM_Cardio_read(&other, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == -1);
    now += XPP_CARDIO_MEDIA_QUIET_MS;
    assert(start_batch_read(&job, buffer) == 0);
    complete_batch_read(&job);

    assert(FM_Cardio_write(&job, FM_CardioCurrentMedium(), "FUJIMOD\\RECIPES", "SAVING.TMP", buffer, 4) == 0);
    batch_packet(XPP_CARDIO_OPEN_REQUEST, (unsigned int)(unsigned long)open_callback);
    open_callback(0, next_token);
    (void)FM_Cardio_busy();
    batch_packet(XPP_CARDIO_WRITE_REQUEST, (unsigned int)(unsigned long)write_callback);
    write_callback(0, 4);
    (void)FM_Cardio_busy();
    batch_packet(XPP_CARDIO_CLOSE_REQUEST, (unsigned int)(unsigned long)close_callback);
    close_callback(0);
    (void)FM_Cardio_busy();
    assert(job.state == FM_CARDIO_DONE);

    assert(FM_Cardio_delete(&job, FM_CardioCurrentMedium(), "FUJIMOD\\CSETTING", "OLD.JSN") == 0);
    FM_host_step();
    batch_packet(XPP_CARDIO_DELETE_REQUEST, (unsigned int)(unsigned long)delete_callback);
    delete_callback(0);
    (void)FM_Cardio_busy();
    assert(job.state == FM_CARDIO_DONE);
    assert(start_batch_read(&job, buffer) == 0);
    complete_batch_read(&job);

    /* A different Cardio client preserves the same proven media window. */
    assert(FM_Cardio_read(&other, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == 0);
    complete_batch_read(&other);
    assert(start_batch_read(&job, buffer) == 0);
    complete_batch_read(&job);

    FM_Cardio_endBatch(&job);
    batch_packet(XPP_CARDIO_READ_REQUEST, 0); /* force a new strict admission */
    now += XPP_CARDIO_MEDIA_QUIET_MS;
    assert(start_batch_read(&job, buffer) == 0);
    /* A request dequeued before monitoring wrote its completion tick after
     * admission. It still requires the full quiet period on continuation. */
    *(unsigned int *)(cardio_host_stock + 0x44) = (unsigned int)now;
    complete_batch_read(&job);
    assert(start_batch_read(&job, buffer) == -1);
    FM_Cardio_endBatch(&job);
    assert(start_batch_read(&job, buffer) == -1);
    FM_Cardio_endBatch(&job);
}

#ifdef XPP_CARDIO_READONLY_REQUEST
static int start_protect(struct FM_CardioJob *job, const char *name)
{
    read_only_callback = 0;
    int result = FM_Cardio_setReadOnly(job, FM_CardioCurrentMedium(), "DCIM\\100_FUJI", name, 1);
    if (result == 0) {
        FM_host_step();
        assert(read_only_callback && strstr(read_only_path, name) && read_only_option == 1);
    }
    return result;
}

static void finish_protect(struct FM_CardioJob *job, int status)
{
    batch_packet(XPP_CARDIO_READONLY_REQUEST, (unsigned int)(unsigned long)read_only_callback);
    *(unsigned int *)(cardio_host_stock + 0x44) = (unsigned int)now;
    read_only_callback(status);
    (void)FM_Cardio_busy();
    assert(job->state == (status ? FM_CARDIO_FAILED : FM_CARDIO_DONE));
}

/* PROTECT on a JPEG and RAW frame sends one request per file. The second one, and the read after it, start at once;
 * stock's own protect and a failed one still ask for the full quiet time. */
static void test_protect_continuation(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];

    reset();
    cardio_host_stock[0x4c] = 7;
    now += XPP_CARDIO_MEDIA_QUIET_MS;
    assert(start_protect(&job, "DSCF0099.JPG") == 0);
    finish_protect(&job, 0);
    assert(start_protect(&job, "DSCF0099.RAF") == 0);
    finish_protect(&job, 0);
    assert(start_batch_read(&job, buffer) == 0);
    complete_batch_read(&job);

    batch_packet(XPP_CARDIO_READONLY_REQUEST, 0);
    *(unsigned int *)(cardio_host_stock + 0x44) = (unsigned int)now;
    assert(start_protect(&job, "DSCF0099.JPG") != 0);
    now += XPP_CARDIO_MEDIA_QUIET_MS;
    assert(start_protect(&job, "DSCF0099.JPG") == 0);
    finish_protect(&job, 5);
    assert(start_protect(&job, "DSCF0099.RAF") != 0);
}
#endif

static int start_ordinary_read(struct FM_CardioJob *job, char *buffer)
{
    return FM_Cardio_read(job, "FUJIMOD", "SETTINGS.JSN", buffer, 64);
}

static void test_global_continuation(void)
{
    struct FM_CardioJob first = {0}, second = {0};
    char buffer[64];
    reset();
    cardio_host_stock[0x4c] = 7;
    assert(start_ordinary_read(&first, buffer) == 0);
    complete_batch_read(&first);
    assert(!FM_Cardio_stockBusy());
    assert(start_ordinary_read(&second, buffer) == 0);
    complete_batch_read(&second);

    /* Beginning and ending an explicit group does not reset provenance. */
    FM_Cardio_beginBatch(&first);
    assert(!FM_Cardio_stockBusyBesides(&first));
    assert(start_ordinary_read(&second, buffer) == 0);
    complete_batch_read(&second);
    FM_Cardio_endBatch(&first);
    assert(start_ordinary_read(&first, buffer) == 0);
    complete_batch_read(&first);
    assert(now == 100000 && opens == 4); /* no simulated quiet-time sleeps */
}

static void test_continuation_foreign_idle(int malformed)
{
    struct FM_CardioJob job = {0}, other = {0};
    char buffer[64];
    unsigned int packet[3] = { XPP_CARDIO_READ_REQUEST, 4, 0 };
    reset();
    cardio_host_stock[0x4c] = 7;
    assert(start_ordinary_read(&job, buffer) == 0);
    complete_batch_read(&job);
    packet[2] = (unsigned int)(unsigned long)read_callback;
    if (malformed) packet[1] = 0;
    /* Neither a different queue nor the timestamp's millisecond equality
     * may confuse ownership. Idle/stale callbacks on the media queue revoke. */
    FM_CardioXpp_noteMediaMessage(8, packet);
    assert(!FM_Cardio_stockBusy());
    FM_CardioXpp_noteMediaMessage(7, packet);
    assert(FM_Cardio_stockBusy());
    assert(start_ordinary_read(&other, buffer) == -1);
    now += XPP_CARDIO_MEDIA_QUIET_MS;
    assert(start_ordinary_read(&other, buffer) == 0);
    complete_batch_read(&other);
    assert(!FM_Cardio_stockBusy());
}

static void test_continuation_unknown_active(int malformed)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    unsigned int packet[3] = { 0xffff, 4, 0 };
    reset();
    cardio_host_stock[0x4c] = 7;
    assert(start_ordinary_read(&job, buffer) == 0);
    packet[2] = (unsigned int)(unsigned long)open_callback;
    if (malformed) { packet[0] = XPP_CARDIO_OPEN_REQUEST; packet[1] = 0; }
    FM_CardioXpp_noteMediaMessage(7, packet);
    complete_batch_read(&job);
    assert(FM_Cardio_stockBusy());
    assert(start_ordinary_read(&job, buffer) == -1);
}

static void test_continuation_predecessor(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    reset();
    cardio_host_stock[0x4c] = 7;
    assert(start_ordinary_read(&job, buffer) == 0);
    /* A dequeue that preceded observer installation finishes after our
     * strict admission, before the first owned packet. */
    *(unsigned int *)(cardio_host_stock + 0x44) = (unsigned int)now;
    complete_batch_read(&job);
    assert(FM_Cardio_stockBusy());
    assert(start_ordinary_read(&job, buffer) == -1);
}

static void test_continuation_native_stamp_after_callback(void)
{
    struct FM_CardioJob job = {0}, other = {0};
    char buffer[64];
    unsigned int packet[3] = { XPP_CARDIO_CLOSE_REQUEST, 4, 0 };
    reset();
    cardio_host_stock[0x4c] = 7;
    assert(start_ordinary_read(&job, buffer) == 0);
    batch_packet(XPP_CARDIO_OPEN_REQUEST, (unsigned int)(unsigned long)open_callback);
    open_callback(0, next_token);
    (void)FM_Cardio_busy();
    batch_packet(XPP_CARDIO_READ_REQUEST, (unsigned int)(unsigned long)read_callback);
    read_callback(0, 5);
    (void)FM_Cardio_busy();
    now++;
    packet[2] = (unsigned int)(unsigned long)close_callback;
    FM_CardioXpp_noteMediaMessage(7, packet);
    *(unsigned int *)(cardio_host_stock + 0x40) = 1;
    close_callback(0);
    (void)FM_Cardio_busy();
    assert(job.state == FM_CARDIO_DONE);
    assert(FM_Cardio_stockBusy());
    assert(start_ordinary_read(&other, buffer) == -1);
    /* Even if busy clears before the final native timestamp store, the
     * store belongs to the observed close and must not break continuation. */
    *(unsigned int *)(cardio_host_stock + 0x40) = 0;
    assert(start_ordinary_read(&other, buffer) == 0);
    *(unsigned int *)(cardio_host_stock + 0x44) = (unsigned int)now;
    complete_batch_read(&other);
    assert(!FM_Cardio_stockBusy());
}

static void test_continuation_failure(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    reset();
    cardio_host_stock[0x4c] = 7;
    assert(start_ordinary_read(&job, buffer) == 0);
    complete_batch_read(&job);
    assert(start_ordinary_read(&job, buffer) == 0);
    batch_packet(XPP_CARDIO_OPEN_REQUEST, (unsigned int)(unsigned long)open_callback);
    open_callback(5, 0);
    (void)FM_Cardio_busy();
    assert(job.state == FM_CARDIO_FAILED);
    assert(FM_Cardio_stockBusy());
    assert(start_ordinary_read(&job, buffer) == -1);
}

/* A file that is not there is a complete answer: the next job need not wait
 * out the quiet period. A foreign request beside it still ends the grant. */
static void test_continuation_absent(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    reset();
    cardio_host_stock[0x4c] = 7;
    for (int foreign = 0; foreign < 2; ++foreign) {
        assert(start_ordinary_read(&job, buffer) == 0);
        batch_packet(XPP_CARDIO_OPEN_REQUEST, (unsigned int)(unsigned long)open_callback);
        if (foreign) batch_packet(XPP_CARDIO_OPEN_REQUEST, 1);
        *(unsigned int *)(cardio_host_stock + 0x44) = (unsigned int)now;
        open_callback(6, 0);
        (void)FM_Cardio_busy();
        assert(job.state == FM_CARDIO_FAILED && job.status == 6);
        assert(FM_Cardio_stockBusy() == foreign);
    }
    assert(start_ordinary_read(&job, buffer) == -1);
}

static void test_continuation_unobserved(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    reset();
    cardio_host_stock[0x4c] = 7;
    assert(start_ordinary_read(&job, buffer) == 0);
    open_callback(0, next_token);
    (void)FM_Cardio_busy();
    finish_read(&job, next_token);
    *(unsigned int *)(cardio_host_stock + 0x44) = (unsigned int)now;
    assert(FM_Cardio_stockBusy());
    assert(start_ordinary_read(&job, buffer) == -1);
}

static void test_continuation_lost_restart(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    reset();
    cardio_host_stock[0x4c] = 7;
    assert(start_ordinary_read(&job, buffer) == 0);
    batch_packet(XPP_CARDIO_OPEN_REQUEST, (unsigned int)(unsigned long)open_callback);
    ((unsigned int *)cardio_host_stock)[0] = 0x21;
    (void)FM_Cardio_busy();
    now += XPP_CARDIO_REQUEST_TIMEOUT_MS + 1;
    next_token = 0x22;
    (void)FM_Cardio_busy();
    assert(opens == 2 && job.lost && FM_cardioRetries == 1);
    complete_batch_read(&job);
    ((unsigned int *)cardio_host_stock)[0] = 0;
    assert(job.lost && FM_Cardio_stockBusy());
    assert(start_ordinary_read(&job, buffer) == -1);
}

static void test_continuation_epoch(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    reset();
    cardio_host_stock[0x4c] = 7;
    assert(start_ordinary_read(&job, buffer) == 0);
    complete_batch_read(&job);
    replace_media();
    assert(FM_Cardio_stockBusy());
    assert(start_ordinary_read(&job, buffer) == -1);
    now += XPP_CARDIO_MEDIA_QUIET_MS;
    assert(start_ordinary_read(&job, buffer) == 0);
    complete_batch_read(&job);
    assert(!FM_Cardio_stockBusy());
}

static void test_continuation_admission_race(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    reset();
    cardio_host_stock[0x4c] = 7;
    assert(start_ordinary_read(&job, buffer) == 0);
    complete_batch_read(&job);
    /* A foreign dequeue during the card-presence gate must not be absorbed
     * into a fresh attribution snapshot after admission. */
    inject_foreign_presence = 1;
    assert(start_ordinary_read(&job, buffer) == -1);
    assert(!inject_foreign_presence && opens == 1);
    assert(FM_Cardio_stockBusy());
}

static void test_continuation_other_gates(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    reset();
    cardio_host_stock[0x4c] = 7;
    assert(start_ordinary_read(&job, buffer) == 0);
    complete_batch_read(&job);
    *(unsigned int *)(cardio_host_stock + 0x40) = 1;
    assert(start_ordinary_read(&job, buffer) == -1);
    *(unsigned int *)(cardio_host_stock + 0x40) = 0;
    *(unsigned int *)(cardio_host_stock + 0x48) = 1;
    assert(start_ordinary_read(&job, buffer) == -1);
    *(unsigned int *)(cardio_host_stock + 0x48) = 0;
    ((unsigned char *)device)[0x18c] = 1;
    assert(start_ordinary_read(&job, buffer) == -1);
    ((unsigned char *)device)[0x18c] = 0;
    assert(start_ordinary_read(&job, buffer) == 0);
    complete_batch_read(&job);
}

#ifdef XPP_CARDIO_SETTLED_QUIET_MS
/* Stock has shown its picture: reads and listings start after the short quiet time and go on without
 * another wait. Writes, deletes and the stock query keep the full time after stock's last request. */
static void test_settled_quiet(void)
{
    struct FM_CardioJob job = {0}, other = {0};
    struct FM_CardioTimedEntry entries[2];
    char buffer[64] = "test";
    unsigned int *last = (unsigned int *)(cardio_host_stock + 0x44);
    reset();
    cardio_host_stock[0x4c] = 7;
    *last = (unsigned int)now;
    now += XPP_CARDIO_SETTLED_QUIET_MS;
    assert(start_ordinary_read(&job, buffer) == -1);        /* not announced: the full time */
    FM_Cardio_stockSettled(1);
    now--;
    assert(start_ordinary_read(&job, buffer) == -1);
    now++;
    assert(FM_Cardio_stockBusy());
    assert(FM_Cardio_write(&other, FM_CardioCurrentMedium(), "FUJIMOD", "A.TMP", buffer, 4) == -1);
    assert(FM_Cardio_delete(&other, FM_CardioCurrentMedium(), "FUJIMOD", "A.TMP") == -1);
    *(unsigned int *)(cardio_host_stock + 0x40) = 1;        /* the other gates stay */
    assert(start_ordinary_read(&job, buffer) == -1);
    *(unsigned int *)(cardio_host_stock + 0x40) = 0;
    ((unsigned int *)cardio_host_stock)[3] = 0x30;
    assert(start_ordinary_read(&job, buffer) == -1);
    ((unsigned int *)cardio_host_stock)[3] = 0;

    assert(start_ordinary_read(&job, buffer) == 0);
    complete_batch_read(&job);
    *last = (unsigned int)now;                              /* our own requests move stock's stamp */
    assert(start_ordinary_read(&job, buffer) == 0);
    complete_batch_read(&job);
    *last = (unsigned int)now;
    assert(FM_Cardio_stockBusy());
    assert(FM_Cardio_write(&other, FM_CardioCurrentMedium(), "FUJIMOD", "A.TMP", buffer, 4) == -1);
    assert(FM_Cardio_listAllTimed(&job, "DCIM\\100_FUJI", "*.JPG", entries, 2) == 0);
    (void)FM_Cardio_busy();
    batch_packet(XPP_MEDIA_FIND_FIRST, (unsigned int)(unsigned long)find_callback);
    find_answer(6, "", 0, 0, "", "");
    assert(job.state == FM_CARDIO_DONE);
    *last = (unsigned int)now;

    /* The full time counts from stock's last request, not from ours. */
    now += XPP_CARDIO_MEDIA_QUIET_MS - XPP_CARDIO_SETTLED_QUIET_MS - 1;
    assert(FM_Cardio_write(&other, FM_CardioCurrentMedium(), "FUJIMOD", "A.TMP", buffer, 4) == -1);
    now++;
    assert(!FM_Cardio_stockBusy());

    /* A stock request ends the series; reads wait the short time again. */
    batch_packet(XPP_CARDIO_READ_REQUEST, 0);
    *last = (unsigned int)now;
    assert(start_ordinary_read(&job, buffer) == -1);
    now += XPP_CARDIO_SETTLED_QUIET_MS;
    assert(start_ordinary_read(&job, buffer) == 0);
    complete_batch_read(&job);
    *last = (unsigned int)now;
    FM_Cardio_stockSettled(0);                              /* taken back: the full time for reads too */
    assert(start_ordinary_read(&job, buffer) == -1);
    now += XPP_CARDIO_MEDIA_QUIET_MS;
    assert(start_ordinary_read(&job, buffer) == 0);
    complete_batch_read(&job);
}
#endif

static void complete_competing_failure(void)
{
    static struct FM_CardioJob competing;
    static char buffer[64];
    assert(start_ordinary_read(&competing, buffer) == 0);
    batch_packet(XPP_CARDIO_OPEN_REQUEST, (unsigned int)(unsigned long)open_callback);
    open_callback(5, 0);
    (void)FM_Cardio_busy();
    assert(competing.state == FM_CARDIO_FAILED);
}

static void test_continuation_competing_admission(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    reset();
    cardio_host_stock[0x4c] = 7;
    assert(start_ordinary_read(&job, buffer) == 0);
    complete_batch_read(&job);
    /* A complete owned operation can interleave between the advisory stock
     * gate and active reservation without changing the foreign revision. */
    inject_presence_action = complete_competing_failure;
    assert(start_ordinary_read(&job, buffer) == -1);
    assert(!inject_presence_action && opens == 2);
    assert(FM_Cardio_stockBusy());
}

#ifdef XPP_CARDIO_OTA_BATCH
static void test_ota_batch(void)
{
    const char *folder = "FUJIMOD\\SYSTEM\\STORE";
    struct FM_CardioJob job = {0}, competing = {0};
    struct FM_CardioEntry entries[2];
    char buffer[64] = "test";
    reset();
    cardio_host_stock[0x4c] = 7;
    *(unsigned int *)(cardio_host_stock + 0x44) = (unsigned int)now;
    FM_Cardio_beginBatch(&job);
    FM_Cardio_beginBatch(&competing);
    FM_Cardio_endBatch(&competing);
    assert(FM_Cardio_stockBusyBesides(&job));
    now += XPP_CARDIO_MEDIA_QUIET_MS;

    assert(FM_Cardio_listAll(&job, folder, "*.*", entries, 2) == 0);
    FM_host_step();
    /* A list_all whose pattern matches folders lists them first: none here. */
    assert(list_request_code == XPP_MEDIA_FIND_FOLDER_FIRST);
    batch_packet(list_request_code, (unsigned int)(unsigned long)list_callback);
    list_callback(6);
    (void)FM_Cardio_busy();
    assert(list_request_code == XPP_MEDIA_FIND_FIRST);
    batch_packet(list_request_code, (unsigned int)(unsigned long)list_callback);
    memcpy(find_details, "A:\\A.BIN", sizeof "A:\\A.BIN");
    list_callback(0);
    (void)FM_Cardio_busy();
    assert(list_request_code == XPP_MEDIA_FIND_NEXT);
    batch_packet(list_request_code, (unsigned int)(unsigned long)list_callback);
    list_callback(6);
    (void)FM_Cardio_busy();
    assert(job.state == FM_CARDIO_DONE && job.count == 1);
    assert(!FM_Cardio_stockBusyBesides(&job));

    assert(FM_Cardio_readAt(&job, folder, "A.BIN", buffer, 4, 1) == 0);
    FM_host_step();
    batch_packet(XPP_CARDIO_OPEN_REQUEST, (unsigned int)(unsigned long)open_callback);
    open_callback(0, next_token);
    (void)FM_Cardio_busy();
    batch_packet(XPP_CARDIO_SEEK_REQUEST, (unsigned int)(unsigned long)seek_callback);
    seek_callback(0);
    (void)FM_Cardio_busy();
    batch_packet(XPP_CARDIO_READ_REQUEST, (unsigned int)(unsigned long)read_callback);
    read_callback(0, 4);
    (void)FM_Cardio_busy();
    batch_packet(XPP_CARDIO_CLOSE_REQUEST, (unsigned int)(unsigned long)close_callback);
    close_callback(0);
    (void)FM_Cardio_busy();
    assert(job.state == FM_CARDIO_DONE);
    assert(!FM_Cardio_stockBusyBesides(&job));

    assert(FM_Cardio_writeAt(&job, FM_CardioCurrentMedium(), folder, "A.BIN", buffer, 4, 1) == 0);
    batch_packet(XPP_CARDIO_OPEN_REQUEST, (unsigned int)(unsigned long)open_callback);
    open_callback(0, next_token);
    (void)FM_Cardio_busy();
    batch_packet(XPP_CARDIO_SEEK_REQUEST, (unsigned int)(unsigned long)seek_callback);
    seek_callback(0);
    (void)FM_Cardio_busy();
    batch_packet(XPP_CARDIO_SEEK_REQUEST, (unsigned int)(unsigned long)seek_callback);
    seek_callback(0);
    (void)FM_Cardio_busy();
    batch_packet(XPP_CARDIO_WRITE_REQUEST, (unsigned int)(unsigned long)write_callback);
    write_callback(0, 4);
    (void)FM_Cardio_busy();
    batch_packet(XPP_CARDIO_CLOSE_SIZED_REQUEST, (unsigned int)(unsigned long)close_callback);
    close_callback(0);
    (void)FM_Cardio_busy();
    assert(job.state == FM_CARDIO_DONE);
    assert(!FM_Cardio_stockBusyBesides(&job));

    batch_packet(XPP_CARDIO_SEEK_REQUEST, 0);
    assert(FM_Cardio_stockBusyBesides(&job));
    assert(FM_Cardio_writeAt(&job, FM_CardioCurrentMedium(), folder, "A.BIN", buffer, 4, 1) == -1);
    now += XPP_CARDIO_MEDIA_QUIET_MS;
    assert(!FM_Cardio_stockBusyBesides(&job));
    FM_Cardio_endBatch(&job);
}
#endif
#endif

/* The capture state byte's value 1 is REC control state: it counts as a shot only while the S1
 * switch is down. A shot window holds jobs off until the quiet time has passed. */
#ifdef XPP_CARDIO_SHOT_QUIET_MS
static void test_shot_window(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    reset();
    cardio_host_stock[0x50] = 1;
    assert(!FM_Cardio_captureActive() && !FM_Cardio_shotWindow());
    s1_level = 0;
    assert(FM_Cardio_captureActive() && FM_Cardio_shotWindow());
    assert(FM_Cardio_read(&job, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == -1);
    s1_level = 1;
    cardio_host_stock[0x50] = 0;
    cardio_host_stock[0x54] = 1;                               /* still planes mapped */
    assert(FM_Cardio_shotWindow());
    cardio_host_stock[0x54] = 0;
    assert(FM_Cardio_shotWindow());                          /* quiet time after the shot */
    now += 2001;
    assert(!FM_Cardio_shotWindow());
    assert(FM_Cardio_read(&job, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == 0);
    assert(FM_cardioShotWaits >= 3);
}

#endif

/* Listing is fenced off: find requests would move stock's one directory cursor. */
#ifdef XPP_CARDIO_NO_LIST
static void test_no_list(void)
{
    struct FM_CardioJob job = {0};
    struct FM_CardioEntry entries[2];
    reset();
    assert(FM_Cardio_list(&job, "FUJIMOD", "*.JSN", entries, 2) == FM_CARDIO_UNSUPPORTED);
    assert(FM_Cardio_listAll(&job, "FUJIMOD", "*.JSN", entries, 2) == FM_CARDIO_UNSUPPORTED);
    assert(opens == 0);
}

#endif

/* The X-T20 find listing, answered by the fake media task above. */

#ifndef XPP_CARDIO_NO_LIST
/* A timed listing reports each file's last-write time. */
static void test_list_times(void)
{
    struct FM_CardioJob job = {0};
    struct FM_CardioTimedEntry entries[4];
    reset();
    memset(entries, 0, sizeof entries);
    assert(FM_Cardio_listAllTimed(&job, "DCIM\\100_FUJI", "*.JPG", entries, 4) == 0);
    (void)FM_Cardio_busy();
    find_answer(0, "A:\\DCIM\\100_FUJI\\DSCF0001.JPG", 0x20, 100,
                "2019.01.02 03:04:05", "2021.09.01 00:00:00");
    find_answer(0, "A:\\DCIM\\100_FUJI\\DSCF0002.JPG", 0x20, 200,
                "2018.12.31 23:59:59", "2024.02.29 12:00:00");
    find_answer(6, "", 0, 0, "", "");            /* no more entries */
    assert(job.state == FM_CARDIO_DONE && job.status == 0);
    assert(job.count == 2 && job.seen == 2);
    assert(!strcmp(entries[0].entry.name, "DSCF0001.JPG"));
    assert(!strcmp(entries[1].entry.name, "DSCF0002.JPG"));
    assert(entries[0].entry.attributes == 0x20 && entries[0].entry.bytes == 100);
    assert(entries[1].entry.bytes == 200);
    assert(entries[0].written == 1630454400u);   /* 2021.09.01 00:00:00 */
    assert(entries[1].written == 1709208000u);   /* 2024.02.29 12:00:00 */
}

/* The plain listing stores 20-byte records and writes no time anywhere. */
static void test_list_plain_leaves_no_time(void)
{
    struct FM_CardioJob job = {0};
    unsigned char buffer[3 * 24];
    struct FM_CardioEntry *entries = (struct FM_CardioEntry *)(void *)buffer;
    unsigned int i;
    reset();
    memset(buffer, 0xa5, sizeof buffer);
    assert(FM_Cardio_listAll(&job, "DCIM\\100_FUJI", "*.JPG", entries, 3) == 0);
    (void)FM_Cardio_busy();
    find_answer(0, "A:\\DCIM\\100_FUJI\\DSCF0001.JPG", 0x20, 8,
                "2019.01.02 03:04:05", "2021.09.01 00:00:00");
    find_answer(0, "A:\\DCIM\\100_FUJI\\DSCF0002.JPG", 0x20, 9,
                "2019.01.02 03:04:05", "2024.02.29 12:00:00");
    find_answer(6, "", 0, 0, "", "");
    assert(job.state == FM_CARDIO_DONE && job.count == 2);
    assert((unsigned char *)(void *)&entries[1] == buffer + 20);   /* 20-byte records */
    assert(!strcmp(entries[0].name, "DSCF0001.JPG"));
    assert(!strcmp(entries[1].name, "DSCF0002.JPG") && entries[1].bytes == 9);
    for (i = 40; i < sizeof buffer; ++i) assert(buffer[i] == 0xa5);
}

/* A listing that stock fails and lib/cardio restarts keeps its write times. */
static void test_list_restart_keeps_times(void)
{
    struct FM_CardioJob job = {0};
    struct FM_CardioTimedEntry entries[4];
    reset();
    memset(entries, 0, sizeof entries);
    assert(FM_Cardio_listAllTimed(&job, "DCIM\\100_FUJI", "*.JPG", entries, 4) == 0);
    (void)FM_Cardio_busy();
    assert(find_code == 0x1370u);                /* an extension: no folder pass */
    find_answer(0, "A:\\DCIM\\100_FUJI\\DSCF0001.JPG", 0x20, 1,
                "2020.01.01 00:00:00", "2019.05.06 07:08:09");
    assert(job.count == 1 && job.seen == 1);
    find_answer(5, "", 0, 0, "", "");            /* stock lost the scan: restart, skipping */
    assert(job.seen == 1 && find_code == 0x1370u);
    find_answer(0, "A:\\DCIM\\100_FUJI\\DSCF0001.JPG", 0x20, 1, "2020.01.01 00:00:00",
                "1999.09.09 09:09:09");          /* skipped, not stored */
    assert(job.count == 1 && job.seen == 1);
    find_answer(0, "A:\\DCIM\\100_FUJI\\DSCF0002.JPG", 0x20, 2, "2020.01.01 00:00:00",
                "2018.02.03 04:05:06");
    find_answer(6, "", 0, 0, "", "");
    assert(job.state == FM_CARDIO_DONE && job.count == 2 && job.seen == 2);
    assert(!strcmp(entries[0].entry.name, "DSCF0001.JPG"));
    assert(!strcmp(entries[1].entry.name, "DSCF0002.JPG"));
    assert(entries[0].written == 1557126489u);   /* 2019.05.06 07:08:09 */
    assert(entries[1].written == 1517630706u);   /* 2018.02.03 04:05:06 */
}

/* Stock's find requests return files only, so a list_all asks for the folders first with the
 * folder pair of requests and the pattern's name part, then for the files. A folder record is
 * its path with a closing backslash; the entry gets the directory attribute and no time. */
static void test_list_all_folders_then_files(void)
{
    struct FM_CardioJob job = {0};
    struct FM_CardioTimedEntry entries[4];
    reset();
    memset(entries, 0xa5, sizeof entries);
    assert(FM_Cardio_listAllTimed(&job, "DCIM", "*.*", entries, 4) == 0);
    (void)FM_Cardio_busy();
    assert(find_code == 0x1372u && !strcmp(find_pattern(), "*"));
    find_answer(0, "A:\\DCIM\\100_FUJI\\", 0, 0, "", "");
    assert(find_code == 0x1373u && job.count == 1);
    find_answer(5, "", 0, 0, "", "");            /* a lost folder scan restarts as a folder scan */
    assert(find_code == 0x1372u && !strcmp(find_pattern(), "*"));
    find_answer(0, "A:\\DCIM\\100_FUJI\\", 0, 0, "", "");      /* skipped */
    assert(find_code == 0x1373u && job.count == 1 && job.seen == 1);
    find_answer(0, "A:\\DCIM\\101_FUJI\\", 0, 0, "", "");
    assert(find_code == 0x1373u);
    find_answer(6, "", 0, 0, "", "");            /* no more folders: the files */
    assert(job.state != FM_CARDIO_DONE);
    assert(find_code == 0x1370u && !strcmp(find_pattern(), "*.*"));
    find_answer(0, "A:\\DCIM\\NOTES.TXT", 0x20, 7, "2020.01.01 00:00:00", "2021.09.01 00:00:00");
    assert(find_code == 0x1371u);
    find_answer(5, "", 0, 0, "", "");            /* a lost file scan skips only the files seen */
    assert(find_code == 0x1370u);
    find_answer(0, "A:\\DCIM\\NOTES.TXT", 0x20, 7, "2020.01.01 00:00:00", "2021.09.01 00:00:00");
    assert(job.count == 3 && job.seen == 3);     /* skipped */
    find_answer(0, "A:\\DCIM\\SECOND.TXT", 0x20, 9, "2020.01.01 00:00:00", "2024.02.29 12:00:00");
    assert(job.count == 4 && job.seen == 4);     /* the folders are not skipped again */
    find_answer(6, "", 0, 0, "", "");
    assert(job.state == FM_CARDIO_DONE && job.status == 0 && job.count == 4 && job.seen == 4);
    assert(!strcmp(entries[3].entry.name, "SECOND.TXT") && entries[3].written == 1709208000u);
    assert(!strcmp(entries[0].entry.name, "100_FUJI") && entries[0].entry.attributes == 0x10);
    assert(entries[0].entry.bytes == 0 && entries[0].written == 0);
    assert(!strcmp(entries[1].entry.name, "101_FUJI") && entries[1].entry.attributes == 0x10);
    assert(!strcmp(entries[2].entry.name, "NOTES.TXT") && entries[2].entry.attributes == 0x20);
    assert(entries[2].entry.bytes == 7 && entries[2].written == 1630454400u);
}

/* Only a list_all whose pattern can match a name without an extension asks for folders. */
static void test_list_folder_pass_selection(void)
{
    struct FM_CardioJob job = {0};
    struct FM_CardioEntry entries[2];
    reset();
    assert(FM_Cardio_list(&job, "DCIM", "*.*", entries, 2) == 0);      /* files only */
    (void)FM_Cardio_busy();
    assert(find_code == 0x1370u && !strcmp(find_pattern(), "*.*"));
    find_answer(6, "", 0, 0, "", "");
    assert(job.state == FM_CARDIO_DONE && job.count == 0);
    assert(FM_Cardio_listAll(&job, "DCIM", "???_FUJI", entries, 2) == 0);
    (void)FM_Cardio_busy();
    assert(find_code == 0x1372u && !strcmp(find_pattern(), "???_FUJI"));
    find_answer(0, "A:\\DCIM\\100_FUJI\\", 0, 0, "", "");
    find_answer(6, "", 0, 0, "", "");
    assert(find_code == 0x1370u && !strcmp(find_pattern(), "???_FUJI"));
    find_answer(6, "", 0, 0, "", "");
    assert(job.state == FM_CARDIO_DONE && job.count == 1);
    assert(!strcmp(entries[0].name, "100_FUJI") && entries[0].attributes == 0x10);
    assert(FM_Cardio_listAll(&job, "FUJIMOD", "REPORT.TXT", entries, 2) == 0);
    (void)FM_Cardio_busy();
    assert(find_code == 0x1370u && !strcmp(find_pattern(), "REPORT.TXT"));
    find_answer(6, "", 0, 0, "", "");
    assert(job.state == FM_CARDIO_DONE && job.count == 0);
}

/* Folders and files share the caller's array and capacity, and the folders come first: a
 * list_all with no room left after the folders stores the folders only. The listing still
 * completes normally (status 0), so a caller that wants the files can only tell them apart by
 * job->seen > job->count; nothing is truncated, failed or paged for it. */
/* OS metadata entries (macOS AppleDouble "._*" with ATTR_HIDDEN 0x02, ".DS_Store",
 * dot-prefixed entries, system/volume entries, hidden/dot folders) are skipped without
 * consuming caller capacity or inflating job->seen, and restarts skip the raw count. */
static void test_list_skips_hidden_and_dotfiles(void)
{
    struct FM_CardioJob job = {0};
    struct FM_CardioEntry entries[2];
    reset();
    memset(entries, 0, sizeof entries);
    assert(FM_Cardio_list(&job, "FUJIMOD\\RECIPES", "*.*", entries, 2) == 0);
    (void)FM_Cardio_busy();
    /* macOS AppleDouble 8.3 SFN with HIDDEN|ARCHIVE (0x22) */
    find_answer(0, "A:\\FUJIMOD\\RECIPES\\_PORT~1.JSN", 0x22, 4096, "", "");
    /* macOS .DS_Store with HIDDEN (0x02) */
    find_answer(0, "A:\\FUJIMOD\\RECIPES\\DS_STO~1", 0x02, 6148, "", "");
    /* Leading-dot entry even without HIDDEN attribute */
    find_answer(0, "A:\\FUJIMOD\\RECIPES\\._KODAK.JSN", 0x20, 4096, "", "");
    /* System and volume entries */
    find_answer(0, "A:\\FUJIMOD\\RECIPES\\SYS.JSN", 0x04, 10, "", "");
    find_answer(0, "A:\\FUJIMOD\\RECIPES\\VOLUME", 0x08, 0, "", "");
    assert(job.count == 0 && job.seen == 0);
    /* First real recipe */
    find_answer(0, "A:\\FUJIMOD\\RECIPES\\PORTRA.JSN", 0x20, 512, "", "");
    assert(job.count == 1 && job.seen == 1);
    /* Another hidden AppleDouble right before a cursor-loss restart */
    find_answer(0, "A:\\FUJIMOD\\RECIPES\\_KODA~1.JSN", 0x22, 4096, "", "");
    assert(job.count == 1 && job.seen == 1);
    find_answer(5, "", 0, 0, "", "");            /* restart: must skip all 7 raw entries */
    assert(find_code == 0x1370u);
    find_answer(0, "A:\\FUJIMOD\\RECIPES\\_PORT~1.JSN", 0x22, 4096, "", "");
    find_answer(0, "A:\\FUJIMOD\\RECIPES\\DS_STO~1", 0x02, 6148, "", "");
    find_answer(0, "A:\\FUJIMOD\\RECIPES\\._KODAK.JSN", 0x20, 4096, "", "");
    find_answer(0, "A:\\FUJIMOD\\RECIPES\\SYS.JSN", 0x04, 10, "", "");
    find_answer(0, "A:\\FUJIMOD\\RECIPES\\VOLUME", 0x08, 0, "", "");
    find_answer(0, "A:\\FUJIMOD\\RECIPES\\PORTRA.JSN", 0x20, 512, "", "");
    find_answer(0, "A:\\FUJIMOD\\RECIPES\\_KODA~1.JSN", 0x22, 4096, "", "");
    assert(job.count == 1 && job.seen == 1);
    /* Second real recipe fits within capacity=2 despite 6 skipped metadata entries */
    find_answer(0, "A:\\FUJIMOD\\RECIPES\\KODAK.JSN", 0x20, 600, "", "");
    find_answer(6, "", 0, 0, "", "");
    assert(job.state == FM_CARDIO_DONE && job.status == 0);
    assert(job.count == 2 && job.seen == 2);
    assert(!strcmp(entries[0].name, "PORTRA.JSN") && entries[0].bytes == 512);
    assert(!strcmp(entries[1].name, "KODAK.JSN") && entries[1].bytes == 600);
}

#ifdef XPP_MEDIA_FIND_FOLDER_FIRST
static void test_list_folder_capacity(void)
{
    struct FM_CardioJob job = {0};
    unsigned char buffer[2 * 20];
    struct FM_CardioEntry *entries = (struct FM_CardioEntry *)(void *) buffer;
    reset();
    memset(buffer, 0xa5, sizeof buffer);
    assert(FM_Cardio_listAll(&job, "DCIM", "*.*", entries, 2) == 0);
    (void)FM_Cardio_busy();
    assert(find_code == 0x1372u && !strcmp(find_pattern(), "*"));
    find_answer(0, "A:\\DCIM\\100_FUJI\\", 0, 0, "", "");
    find_answer(0, "A:\\DCIM\\101_FUJI\\", 0, 0, "", "");
    assert(job.count == 2 && job.seen == 2);
    find_answer(6, "", 0, 0, "", "");            /* no more folders: the files */
    assert(find_code == 0x1370u && !strcmp(find_pattern(), "*.*"));
    find_answer(0, "A:\\DCIM\\NOTES.TXT", 0x20, 7, "2020.01.01 00:00:00", "2020.01.01 00:00:00");
    assert(job.count == 2 && job.seen == 3);     /* the file is seen, not stored */
    find_answer(6, "", 0, 0, "", "");
    assert(job.state == FM_CARDIO_DONE && job.status == 0);
    assert(job.count == 2 && job.seen == 3);
    assert(job.count < job.seen);                /* the caller's only sign of the dropped file */
    assert(!strcmp(entries[0].name, "100_FUJI") && entries[0].attributes == 0x10);
    assert(!strcmp(entries[1].name, "101_FUJI") && entries[1].attributes == 0x10);
}
#endif
#endif

/* The S1 switch itself is a shot from the press on, before stock shows it; m70 9 with the switch
 * released (left after a menu exit) is not. */
#ifdef XPP_CARDIO_SHOT_QUIET_MS
static void test_s1_pin(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    reset();
    *(volatile unsigned short *)(cardio_host_stock + 0x52) = 9;
    assert(!FM_Cardio_shotWindow());
    *(volatile unsigned short *)(cardio_host_stock + 0x52) = 0;
    s1_level = 0;
    assert(FM_Cardio_shotWindow());
    assert(FM_Cardio_read(&job, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == -1 && opens == 0);
    s1_level = 1;
    assert(FM_Cardio_shotWindow());          /* quiet time from the release */
    now += 2001;
    assert(!FM_Cardio_shotWindow());
}

#endif

/* A file stock has open other than for reading holds lib/cardio off the card until its close and
 * the quiet time; lib/cardio's own open handle and a read-only stock file do not. */
#ifdef XPP_CARDIO_SHOT_QUIET_MS
static void test_still_open(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    reset();
    cardio_host_fs_map[0] = 1;                 /* slot 1, a stock read */
    cardio_host_fs_map[1] = 0x55;
    fs_slot[0x84] = 'r';
    assert(!FM_Cardio_shotWindow());
    assert(FM_Cardio_read(&job, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == 0);
    cardio_host_fs_map[3] = 0x21;              /* our own open, mapped while it is issued */
    cardio_host_fs_map[2] = 2;
    assert(!FM_Cardio_shotWindow());
    open_callback(0, 0x21);
    (void)FM_Cardio_busy();
    assert(!FM_Cardio_shotWindow());         /* our handle, bank live */
    fs_slot[0x84] = 'w';                       /* the stock file now saves a still */
    assert(FM_Cardio_shotWindow());
    read_callback(0, 5);                       /* a request already issued completes */
    (void)FM_Cardio_busy();
    assert(closes == 0);                       /* the chain's close is held */
    cardio_host_fs_map[0] = cardio_host_fs_map[1] = 0;
    (void)FM_Cardio_busy();
    assert(closes == 0 && FM_Cardio_shotWindow());   /* quiet time after stock's close */
    now += 2001;
    (void)FM_Cardio_busy();
    assert(closes == 1 && close_handle == 0x21);
    close_callback(0);
    (void)FM_Cardio_busy();
    assert(job.state == FM_CARDIO_DONE && job.status == 0);
}

#endif

/* job->lost latches a lost request even when the job then ends DONE, until the next job. */
static void test_lost_latch(void)
{
    struct FM_CardioJob job = {0};
    char buffer[64];
    reset();
    assert(FM_Cardio_read(&job, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == 0);
    assert(job.lost == 0);
    ((volatile unsigned int *)cardio_host_stock)[0] = 0x21;
    (void)FM_Cardio_busy();
    now += 5001;
    next_token = 0x22;
    (void)FM_Cardio_busy();
    assert(job.lost == 1 && opens == 2);
    open_callback(0, 0x22);
    (void)FM_Cardio_busy();
    finish_read(&job, 0x22);
    assert(job.lost == 1);
    ((volatile unsigned int *)cardio_host_stock)[0] = 0;
    assert(FM_Cardio_read(&job, "FUJIMOD", "SETTINGS.JSN", buffer, sizeof buffer) == 0);
    assert(job.lost == 0);
}

static int proceed_calls, proceed_answer[2], proceed_executing[2];
static int closing_calls;
static int proceed(struct FM_CardioJob *job)
{
    int i = proceed_calls < 2 ? proceed_calls : 1;
    proceed_executing[i] = job->executing;
    proceed_calls++;
    return proceed_answer[i];
}
static void closing(struct FM_CardioJob *job) { (void)job; closing_calls++; }

/* A checked write whose proceed refuses before the open ends CANCELLED with no request; one that
 * proceeds runs its closing step and closes with the written size. */
static void test_checked_write(void)
{
    struct FM_CardioJob job = {0};
    static char buffer[64] __attribute__((aligned(64)));
    reset();
    proceed_calls = closing_calls = 0;
    proceed_answer[0] = proceed_answer[1] = 0;
    assert(FM_Cardio_writeChecked(&job, FM_CardioCurrentMedium(), "FUJIMOD", "A.BIN", buffer, 10, proceed, closing) == 0);
    assert(opens == 0 && job.state != FM_CARDIO_BUSY && job.status == FM_CARDIO_CANCELED);
    proceed_calls = 0;
    proceed_answer[0] = proceed_answer[1] = 1;
    assert(FM_Cardio_writeChecked(&job, FM_CardioCurrentMedium(), "FUJIMOD", "A.BIN", buffer, 10, proceed, closing) == 0);
    assert(opens == 1 && open_mode == 1 && proceed_calls == 1 && !proceed_executing[0]);
    assert(FM_CardioXpp_openExecuting((const void *)open_callback) == 1);
    assert(proceed_calls == 2 && proceed_executing[1] && !job.executing);
    open_callback(0, 0x21);
    (void)FM_Cardio_busy();
    assert(writes == 1 && write_callback);
    write_callback(0, 10);
    (void)FM_Cardio_busy();
    assert(closing_calls == 1 && closes == 1 && close_size == 10);
    close_callback(0);
    (void)FM_Cardio_busy();
    assert(job.state == FM_CARDIO_DONE && job.status == 0);
}

/* A failed append probe must reopen through the counter-preserving export,
 * just like an initial write. The outer storage_open_file_async stub aborts. */
static void test_append_probe_reopen(void)
{
    struct FM_CardioJob job = {0};
    static char buffer[64] __attribute__((aligned(64)));
    reset();
    assert(FM_Cardio_writeAt(&job, FM_CardioCurrentMedium(), "", "PROBE.BIN", buffer, 10, 0) == 0);
    assert(opens == 1 && open_mode == 2);
    open_callback(0, 0x21);
    (void)FM_Cardio_busy();
    assert(seek_callback);
    seek_callback(6);
    (void)FM_Cardio_busy();
    assert(closes == 1 && close_callback);
    close_callback(0);
    next_token = 0x22;
    (void)FM_Cardio_busy();
    assert(opens == 2 && open_mode == 1);
    open_callback(0, 0x22);
    (void)FM_Cardio_busy();
    assert(writes == 1);
    write_callback(0, 10);
    (void)FM_Cardio_busy();
    close_callback(0);
    (void)FM_Cardio_busy();
    assert(job.state == FM_CARDIO_DONE && job.status == 0);
}

/* The execution gate: proceed refusing when stock dequeues the open rejects it there; the job ends
 * CANCELLED and nothing is written. Unchecked opens always pass. */
static void test_exec_gate(void)
{
    struct FM_CardioJob job = {0};
    static char buffer[64] __attribute__((aligned(64)));
    extern volatile unsigned int FM_cardioExecChecks, FM_cardioExecCancels;
    unsigned int checks = FM_cardioExecChecks, cancels = FM_cardioExecCancels;
    reset();
    assert(FM_CardioXpp_openExecuting((const void *)open_export) == 1);   /* not one of ours */
    proceed_calls = 0;
    proceed_answer[0] = 1;
    proceed_answer[1] = 0;
    assert(FM_Cardio_writeChecked(&job, FM_CardioCurrentMedium(), "FUJIMOD", "A.BIN", buffer, 10, proceed, 0) == 0);
    assert(FM_CardioXpp_openExecuting((const void *)open_callback) == 0);
    assert(proceed_executing[1] && FM_cardioExecChecks == checks + 1 && FM_cardioExecCancels == cancels + 1);
    open_callback(8, 0);                       /* stock failed the rejected open */
    (void)FM_Cardio_busy();
    assert(writes == 0 && job.state != FM_CARDIO_BUSY && job.status == FM_CARDIO_CANCELED);
    assert(FM_Cardio_write(&job, FM_CardioCurrentMedium(), "FUJIMOD", "B.BIN", buffer, 10) == 0);
    assert(FM_CardioXpp_openExecuting((const void *)open_callback) == 1); /* unchecked write */
    assert(FM_cardioExecChecks == checks + 1);
}

#ifdef XPP_CARDIO_READ_STREAM
static void start_parked_read(struct FM_CardioJob *job, char *buffer, int final)
{
    reset();
    buffer[8] = '!';
    assert(FM_Cardio_supports(FM_CARDIO_SEQUENTIAL_READS));
    assert(!FM_Cardio_supports(FM_CARDIO_SEQUENTIAL_WRITES));
    assert(FM_Cardio_streamReadStart(job, "DCIM", "A.JPG", buffer, 8, 0, final) == 0);
    assert(opens == 1 && open_mode == 0 && reads == 0);
    open_callback(0, next_token);
    (void)FM_Cardio_busy();
    assert(reads == 1 && read_handle == next_token && FM_Cardio_transferPending());
}

static void test_parked_read(void)
{
    struct FM_CardioJob job = {0};
    struct FM_CardioStats before, after;
    static char buffer[64] __attribute__((aligned(64)));
    FM_CardioXpp_getStats(&before);
    start_parked_read(&job, buffer, 0);
    read_callback(0, 8);
    (void)FM_Cardio_busy();
    assert(job.state == FM_CARDIO_DONE && job.length == 8 && !job.status);
    assert(FM_Cardio_streamOpen(&job) && !closes && !FM_Cardio_transferPending());
    assert(buffer[8] == '!' && completions == 1);
    assert(FM_Cardio_streamRead(&job, buffer, 8, 1) == 0);
    assert(opens == 1 && reads == 2 && !seeks && !FM_Cardio_streamOpen(&job));
    read_callback(0, 8);
    (void)FM_Cardio_busy();
    assert(job.state == FM_CARDIO_BUSY && closes == 1 && close_handle == next_token);
    close_callback(0);
    (void)FM_Cardio_busy();
    assert(job.state == FM_CARDIO_DONE && job.length == 8 && completions == 2);
    assert(!FM_Cardio_sessionRetained(&job) && buffer[8] == '!');
    FM_CardioXpp_getStats(&after);
    assert(after.read_bytes - before.read_bytes == 16);
}

static void test_parked_read_failure(int removed)
{
    struct FM_CardioJob job = {0};
    static char buffer[64] __attribute__((aligned(64)));
    start_parked_read(&job, buffer, !removed);
    if (removed) device[0x114 / 4] = -1;
    read_callback(0, removed ? 8 : 7);
    (void)FM_Cardio_busy();
    if (removed) {
        assert(closes == 0 && job.state == FM_CARDIO_FAILED && job.status == FM_CARDIO_MEDIUM_CHANGED);
    } else {
        /* Cardio reports EOF; known-size SELPHY sources reject short windows. */
        assert(closes == 1 && close_handle == next_token);
        close_callback(0);
        (void)FM_Cardio_busy();
        assert(job.state == FM_CARDIO_DONE && !job.status && job.length == 7);
    }
    assert(!FM_Cardio_streamOpen(&job));
    assert(buffer[8] == '!' && completions == 1 && !FM_Cardio_transferPending());
}

static void test_parked_open_replaced(int late)
{
    struct FM_CardioJob job = {0};
    static char buffer[64] __attribute__((aligned(64)));
    reset();
    assert(!FM_Cardio_streamReadStart(&job, "DCIM", "A.JPG", buffer, 8, 0, 0));
    if (late) FM_Cardio_abandon(&job);
    device[0x114 / 4] = -1;
    assert(!FM_Cardio_ready());
    device[0x114 / 4] = 1;
    assert(FM_Cardio_ready() && FM_Cardio_mediaEpoch() == 1);
    open_callback(0, next_token);
    (void)FM_Cardio_busy();
    /* The replacement SD card may already own this numeric handle. */
    assert(job.state == FM_CARDIO_FAILED);
    assert(job.status == (late ? FM_CARDIO_REFUSED : FM_CARDIO_MEDIUM_CHANGED));
    assert(!FM_Cardio_streamOpen(&job) && !reads && !closes);
}

static void test_parked_late_read_replaced(void)
{
    struct FM_CardioJob job = {0};
    static char buffer[64] __attribute__((aligned(64)));
    start_parked_read(&job, buffer, 0);
    FM_Cardio_abandon(&job);
    assert(job.state == FM_CARDIO_FAILED && FM_Cardio_sessionRetained(&job));
    assert(FM_Cardio_transferPending());
    device[0x114 / 4] = -1;
    assert(!FM_Cardio_ready());
    device[0x114 / 4] = 1;
    assert(FM_Cardio_ready() && FM_Cardio_mediaEpoch() == 1);
    read_callback(0, 8);
    (void)FM_Cardio_busy();
    assert(!closes && !FM_Cardio_transferPending() && !FM_Cardio_sessionRetained(&job));
    assert(job.status == FM_CARDIO_REFUSED && !FM_Cardio_streamOpen(&job));
}

static void test_parked_read_close_removed(void)
{
    struct FM_CardioJob job = {0};
    static char buffer[64] __attribute__((aligned(64)));
    start_parked_read(&job, buffer, 0);
    read_callback(0, 8);
    (void)FM_Cardio_busy();
    assert(FM_Cardio_streamOpen(&job));
    device[0x114 / 4] = -1;
    assert(FM_Cardio_streamClose(&job) == 0);
    assert(job.state == FM_CARDIO_FAILED && job.status == FM_CARDIO_MEDIUM_CHANGED);
    assert(!FM_Cardio_sessionRetained(&job) && !closes && opens == 1 && reads == 1);
}
#endif

#ifdef XPP_CARDIO_SESSIONS
#include "session_check.h"
#include "session_race_check.h"
#endif

int main(int argc, char **argv)
{
    device = calloc(1, 0x200);
    assert(device);
    if (argc != 2) return 2;
    if (strcmp(argv[1], "task-issue") == 0) test_task_issue();
    else if (strcmp(argv[1], "zero-handle") == 0) test_zero_handle();
    else if (strcmp(argv[1], "foreign-handle") == 0) test_foreign_handle();
    else if (strcmp(argv[1], "zero-budget") == 0) test_zero_open_budget();
    else if (strcmp(argv[1], "many-completed") == 0) test_many_completed_jobs();
#ifdef XPP_CARDIO_WORKER
    else if (strcmp(argv[1], "blocked-worker") == 0) test_blocked_worker_leaves_timer_poll_bounded();
    else if (strcmp(argv[1], "queued-abandon") == 0) test_abandon_before_worker_open();
    else if (strcmp(argv[1], "queued-media-replaced") == 0) test_media_replaced_before_worker_write();
    else if (strcmp(argv[1], "submitted-abandon") == 0) test_unchecked_write_rejected_at_execution(0);
    else if (strcmp(argv[1], "submitted-media-replaced") == 0) test_unchecked_write_rejected_at_execution(1);
#ifdef XPP_CARDIO_DELETE
    else if (strcmp(argv[1], "delete-worker") == 0) test_delete_worker();
    else if (strcmp(argv[1], "delete-queued-abandon") == 0) test_delete_canceled_before_issue(0);
    else if (strcmp(argv[1], "delete-queued-media-replaced") == 0) test_delete_canceled_before_issue(1);
    else if (strcmp(argv[1], "delete-submitted-abandon") == 0) test_delete_canceled_before_execution(0, 0);
    else if (strcmp(argv[1], "delete-submitted-media-replaced") == 0) test_delete_canceled_before_execution(1, 1);
    else if (strcmp(argv[1], "delete-submitted-media-absent") == 0) test_delete_canceled_before_execution(1, 0);
    else if (strcmp(argv[1], "delete-timeout") == 0) test_delete_timeout();
#endif
#endif
#ifdef XPP_CARDIO_READ_STREAM
    else if (strcmp(argv[1], "parked-read") == 0) test_parked_read();
    else if (strcmp(argv[1], "parked-read-short") == 0) test_parked_read_failure(0);
    else if (strcmp(argv[1], "parked-read-removed") == 0) test_parked_read_failure(1);
    else if (strcmp(argv[1], "parked-open-replaced") == 0) test_parked_open_replaced(0);
    else if (strcmp(argv[1], "parked-read-close-removed") == 0) test_parked_read_close_removed();
    else if (strcmp(argv[1], "parked-late-open-replaced") == 0) test_parked_open_replaced(1);
    else if (strcmp(argv[1], "parked-late-read-replaced") == 0) test_parked_late_read_replaced();
#endif
    else if (strcmp(argv[1], "lost-open") == 0) test_lost_open_restarts();
    else if (strcmp(argv[1], "gates") == 0) test_stock_and_drive_gates();
#ifdef XPP_CARDIO_BATCH
    else if (strcmp(argv[1], "owned-batch") == 0) test_batch_uses_only_owned_media_activity();
    else if (strcmp(argv[1], "range-batch") == 0) test_batch_range_read();
    else if (strcmp(argv[1], "global-continuation") == 0) test_global_continuation();
#ifdef XPP_CARDIO_READONLY_REQUEST
    else if (strcmp(argv[1], "protect-continuation") == 0) test_protect_continuation();
#endif
#ifdef XPP_CARDIO_SETTLED_QUIET_MS
    else if (strcmp(argv[1], "settled-quiet") == 0) test_settled_quiet();
#endif
    else if (strcmp(argv[1], "continuation-idle-stale") == 0) test_continuation_foreign_idle(0);
    else if (strcmp(argv[1], "continuation-idle-malformed") == 0) test_continuation_foreign_idle(1);
    else if (strcmp(argv[1], "continuation-active-unknown") == 0) test_continuation_unknown_active(0);
    else if (strcmp(argv[1], "continuation-active-malformed") == 0) test_continuation_unknown_active(1);
    else if (strcmp(argv[1], "continuation-predecessor") == 0) test_continuation_predecessor();
    else if (strcmp(argv[1], "continuation-stamp-order") == 0) test_continuation_native_stamp_after_callback();
    else if (strcmp(argv[1], "continuation-failure") == 0) test_continuation_failure();
    else if (strcmp(argv[1], "continuation-absent") == 0) test_continuation_absent();
    else if (strcmp(argv[1], "continuation-unobserved") == 0) test_continuation_unobserved();
    else if (strcmp(argv[1], "continuation-lost-restart") == 0) test_continuation_lost_restart();
    else if (strcmp(argv[1], "continuation-epoch") == 0) test_continuation_epoch();
    else if (strcmp(argv[1], "continuation-admission-race") == 0) test_continuation_admission_race();
    else if (strcmp(argv[1], "continuation-other-gates") == 0) test_continuation_other_gates();
    else if (strcmp(argv[1], "continuation-competing-admission") == 0) test_continuation_competing_admission();
#ifdef XPP_CARDIO_OTA_BATCH
    else if (strcmp(argv[1], "ota-batch") == 0) test_ota_batch();
#endif
#endif
#ifdef XPP_CARDIO_SHOT_QUIET_MS
    else if (strcmp(argv[1], "shot-window") == 0) test_shot_window();
#endif
#ifdef XPP_CARDIO_NO_LIST
    else if (strcmp(argv[1], "no-list") == 0) test_no_list();
#endif
#ifndef XPP_CARDIO_NO_LIST
    else if (strcmp(argv[1], "list-times") == 0) test_list_times();
    else if (strcmp(argv[1], "list-plain-guard") == 0) test_list_plain_leaves_no_time();
    else if (strcmp(argv[1], "list-restart") == 0) test_list_restart_keeps_times();
    else if (strcmp(argv[1], "list-folders") == 0) test_list_all_folders_then_files();
    else if (strcmp(argv[1], "list-folder-selection") == 0) test_list_folder_pass_selection();
    else if (strcmp(argv[1], "list-skip-metadata") == 0) test_list_skips_hidden_and_dotfiles();
#ifdef XPP_MEDIA_FIND_FOLDER_FIRST
    else if (strcmp(argv[1], "list-folder-capacity") == 0) test_list_folder_capacity();
#endif
#endif
#ifdef XPP_CARDIO_SHOT_QUIET_MS
    else if (strcmp(argv[1], "s1-pin") == 0) test_s1_pin();
#endif
#ifdef XPP_CARDIO_SHOT_QUIET_MS
    else if (strcmp(argv[1], "still-open") == 0) test_still_open();
#endif
    else if (strcmp(argv[1], "lost-latch") == 0) test_lost_latch();
    else if (strcmp(argv[1], "checked-write") == 0) test_checked_write();
    else if (strcmp(argv[1], "append-probe-reopen") == 0) test_append_probe_reopen();
    else if (strcmp(argv[1], "exec-gate") == 0) test_exec_gate();
#ifdef XPP_CARDIO_SESSIONS
    else if (strcmp(argv[1], "session-write") == 0) FM_test_session_write();
    else if (strcmp(argv[1], "session-read") == 0) FM_test_session_read();
    else if (strcmp(argv[1], "session-checkpoint") == 0) FM_test_session_checkpoint();
    else if (strcmp(argv[1], "session-checkpoint-foreign") == 0) FM_test_session_checkpoint_foreign();
    else if (strcmp(argv[1], "session-bulk") == 0) FM_test_session_bulk();
    else if (strcmp(argv[1], "session-foreign") == 0) FM_test_session_foreign();
    else if (strcmp(argv[1], "session-medium") == 0) FM_test_session_medium();
    else if (strcmp(argv[1], "session-quiesce") == 0) FM_test_session_quiesce();
    else if (strcmp(argv[1], "session-close-budget") == 0) FM_test_session_close_budget();
    else if (strcmp(argv[1], "session-lost-dma") == 0) FM_test_session_lost_dma();
    else if (strcmp(argv[1], "session-short-first") == 0) FM_test_session_short_first();
    else if (strcmp(argv[1], "session-lost-seek") == 0) FM_test_session_lost_seek();
    else if (strcmp(argv[1], "session-parked-abandon") == 0) FM_test_session_parked_abandon();
    else if (strcmp(argv[1], "session-running-abandon") == 0) FM_test_session_running_abandon();
    else if (strcmp(argv[1], "session-queued-resume-abandon") == 0) FM_test_session_queued_resume_abandon();
    else if (strcmp(argv[1], "session-stale-resume") == 0) FM_test_session_stale_resume();
    else if (strcmp(argv[1], "session-lost-close") == 0) FM_test_session_lost_close();
#endif
    else return 2;
    free(device);
    return 0;
}

