#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fm_cardio.h"
#include "fm_cardio_events.h"
#include "x70_directory.h"
#include "fm_cardio_provider.h"

static unsigned int completion_count;
static int busy_at_completion;
static int now;
static struct FM_CardJobCompleted last_completion;
static void (*open_callback)(int, int);
static void (*read_callback)(int, int);
static void (*entry_callback)(int);
static void (*write_callback)(int, int);
static int open_mode, close_handle, close_size;
static int read_size, inline_error;
const volatile unsigned int completion_token_slots[16] = { [15] = 9 };
unsigned int storage_lookup_handle_mapping(unsigned int handle) { (void)handle; return 0; }
void storage_release_handle_mapping(unsigned int handle) { (void)handle; }
void storage_release_completion_token(unsigned int token) { (void)token; }
static int *device;
int *storage_context_slot;

void cardio_host_event(const void *payload)
{
    last_completion = *(const struct FM_CardJobCompleted *)payload;
    completion_count++;
    busy_at_completion = FM_Cardio_busy();
}

/* Presence on the host: the harness removes the SD card by clearing the slot, or, sensed, by `inserted`; a sensed SD card
 * that is still being compared does not count as present (cardio/exr2/medium). */
static int sensed, inserted, medium_decided = 1, owns_edges;
int FM_CardioProvider_present(void) { return sensed ? inserted && medium_decided : storage_context_slot != NULL; }
int FM_CardioProvider_reportsRemovals(void) { return owns_edges; }
int FM_CardioProvider_inspects(const struct FM_CardioJob *job) { (void)job; return 0; }
void FM_CardioProvider_watchFolder(struct FM_CardioFolder *folder) { (void)folder; }
void FM_CardioProvider_delete(int bank, struct FM_CardioJob *job, const char *path)
{ (void)bank; (void)job; (void)path; assert(0); }
void x70_callback_issued(void) {}
void x70_callback_returned(void) {}
int elapsed_from;
int dispatch_elapsed_milliseconds(int start_ticks) { elapsed_from = start_ticks; return now; }

int fs_open_or_create_directory(const char *path, void *info, int flag)
{ (void)path; (void)info; (void)flag; return -1; }

int storage_open_file_async(void (*callback)(int, int), const char *path, int mode)
{
    assert(path && mode >= 0 && mode <= 2);
    open_mode = mode;
    open_callback = callback;
    return 0;
}
int storage_read_async_wrapper(void (*callback)(int, int), int handle, int size, void *buffer)
{
    assert(handle == 9 && size > 0 && buffer);
    read_size = size;
    if (inline_error) { callback(inline_error, 0); return 0; }
    read_callback = callback;
    return 0;
}
int storage_entry_async(void (*callback)(int), int handle, int zero1, int zero2)
{
    assert((handle == 9 || handle == 7) && zero2 == 0);
    close_handle = handle;
    close_size = zero1;
    entry_callback = callback;
    return 0;
}
int storage_write_file_async(void (*callback)(int, int), int handle, int size, const void *buffer)
{
    assert(handle == 7 && size == 8 && buffer);
    write_callback = callback;
    return 0;
}
void storage_seek_async(void (*callback)(int), void *handle, unsigned int low, int high, int origin)
{ (void)callback; (void)handle; (void)low; (void)high; (void)origin; assert(0); }
int storage_submit_handle(void (*callback)(int), int handle)
{
    if (inline_error) { callback(inline_error); return 0; }
    return storage_entry_async(callback, handle, 0, 0);
}
int storage_current_drive_wrapper(void) { return 'A'; }

int x70_directory_first(struct x70_directory_scan *scan, const char *folder,
                        const char *pattern, unsigned int filter, void (*callback)(int))
{ (void)scan; (void)folder; (void)pattern; (void)filter; (void)callback; return -1; }
int x70_directory_next(struct x70_directory_scan *scan, void (*callback)(int))
{ (void)scan; (void)callback; return -1; }
void x70_directory_stop(struct x70_directory_scan *scan) { (void)scan; }
void x70_directory_entry_name(const unsigned char *details, char *out)
{ (void)details; (void)out; }
int x70_directory_create(struct x70_directory_create *request, const char *path, void (*callback)(int))
{ (void)request; (void)path; (void)callback; return -1; }

static void reset(void)
{
    memset(device, 0, 0x200);
    device[0x114 / 4] = 1;
    storage_context_slot = device;
    completion_count = 0;
    busy_at_completion = -1;
    now = 1;
    open_callback = 0;
    read_callback = 0;
    entry_callback = 0;
    write_callback = 0;
    open_mode = close_handle = close_size = -1;
}

static void test_success(void)
{
    struct FM_CardioJob job = {0};
    char buffer[16];
    reset();
    assert(FM_Cardio_read(&job, "TEST", "OK.TXT", buffer, sizeof buffer) == 0);
    assert(open_callback && completion_count == 0);
    open_callback(0, 9);
    assert(read_callback && read_size == 15 && completion_count == 0);
    memcpy(buffer, "hello", 5);
    read_callback(0, 5);
    assert(entry_callback && completion_count == 0);
    entry_callback(0);
    assert(job.state == FM_CARDIO_DONE && job.status == 0);
    assert(completion_count == 1 && busy_at_completion == 0);
    assert(last_completion.job == &job && last_completion.state == FM_CARDIO_DONE && last_completion.status == 0);
    assert(FM_Cardio_busy() == 0);
}

static void test_failure(void)
{
    struct FM_CardioJob job = {0};
    char buffer[16];
    reset();
    assert(FM_Cardio_read(&job, "TEST", "MISSING.TXT", buffer, sizeof buffer) == 0);
    open_callback(6, 0);
    assert(job.state == FM_CARDIO_FAILED && job.status == 6);
    assert(completion_count == 1 && busy_at_completion == 0);
    assert(last_completion.job == &job && last_completion.state == FM_CARDIO_FAILED && last_completion.status == 6);
    assert(FM_Cardio_busy() == 0);
}

static void test_abandoned_request_releases_queue(void)
{
    struct FM_CardioJob job = {0};
    char buffer[16];
    reset();
    assert(FM_Cardio_read(&job, "TEST", "LATE.TXT", buffer, sizeof buffer) == 0);
    FM_Cardio_abandon(&job);
    assert(job.state == FM_CARDIO_FAILED && FM_Cardio_busy());
    /* The job's own completion, while stock still holds the queue. */
    assert(completion_count == 1 && busy_at_completion == 1);
    assert(last_completion.job == &job && last_completion.status == FM_CARDIO_REFUSED);
    assert(last_completion.generation == job.generation);
    open_callback(6, 0);
    assert(FM_Cardio_busy() == 0);
    assert(completion_count == 2 && busy_at_completion == 0);
    assert(last_completion.job == 0 && last_completion.state == 0 && last_completion.status == 0);
    assert(!last_completion.generation);
}

static void test_abandoned_hold_timeout(void)
{
    struct FM_CardioJob job = {0};
    char buffer[16];
    reset();
    assert(FM_Cardio_read(&job, "TEST", "LATE.TXT", buffer, sizeof buffer) == 0);
    FM_Cardio_abandon(&job);
    assert(FM_Cardio_busy());
    now += 10002;
    assert(!FM_Cardio_busy());
    assert(completion_count == 2 && busy_at_completion == 0);
    assert(!last_completion.job && last_completion.state == 0 && last_completion.status == 0);
    open_callback(6, 0);
    assert(completion_count == 2);
}

static void start_stream(struct FM_CardioJob *job, char *data)
{
    entry_callback = 0;
    assert(FM_Cardio_streamStart(job, FM_CardioCurrentMedium(), "", "NAND.IMG", data, 8, 0) == 0);
    assert(open_mode == 2);
    open_callback(6, 0);
    assert(open_mode == 1);
    open_callback(0, 7);
    write_callback(0, 8);
    assert(FM_Cardio_streamOpen(job) && !entry_callback && !FM_Cardio_busy());
}

static void test_stream(void)
{
    struct FM_CardioJob job = {0}, reader = {0};
    char data[8] = {0};
    char read_buffer[16] = {0};
    reset();
    start_stream(&job, data);

    /* A second producer can open, read and close using its own handle. */
    assert(FM_Cardio_read(&reader, "", "MENU.TXT", read_buffer, sizeof read_buffer) == 0);
    assert(FM_Cardio_streamWrite(&job, data, 8, 0) == -1 && FM_Cardio_streamOpen(&job));
    open_callback(0, 9);
    read_callback(0, 0);
    assert(close_handle == 9 && close_size == 0);
    entry_callback(0);
    assert(reader.state == FM_CARDIO_DONE && FM_Cardio_streamOpen(&job));

    /* Cancel closes without another write. */
    assert(FM_Cardio_streamClose(&job) == 0);
    assert(job.state == FM_CARDIO_BUSY && close_handle == 7 && close_size == 0);
    entry_callback(0);
    assert(job.state == FM_CARDIO_DONE && !FM_Cardio_streamOpen(&job));

    /* The same job can be reopened, and a short write discards only its tail. */
    start_stream(&job, data);
    assert(FM_Cardio_streamWrite(&job, data, 8, 0) == 0);
    write_callback(0, 3);
    assert(job.state == FM_CARDIO_BUSY && close_handle == 7 && close_size == 8);
    entry_callback(0);
    assert(job.state == FM_CARDIO_FAILED && !FM_Cardio_streamOpen(&job));

    /* After a timeout a late write still owns the buffer and closes its own
     * handle at the acknowledged size. */
    start_stream(&job, data);
    assert(FM_Cardio_streamWrite(&job, data, 8, 0) == 0);
    assert(FM_Cardio_transferPending());
    FM_Cardio_abandon(&job);
    assert(job.state == FM_CARDIO_FAILED && FM_Cardio_transferPending());
    write_callback(0, 8);
    assert(close_handle == 7 && close_size == 8 && !FM_Cardio_transferPending());
    entry_callback(0);
    assert(job.state == FM_CARDIO_FAILED && !FM_Cardio_busy());

    start_stream(&job, data);
    assert(FM_Cardio_streamWrite(&job, data, 8, 1) == 0);
    write_callback(0, 8);
    assert(job.state == FM_CARDIO_BUSY && close_handle == 7 && close_size == 0);
    entry_callback(0);
    assert(job.state == FM_CARDIO_DONE && !FM_Cardio_streamOpen(&job));
}

static void park_read(struct FM_CardioJob *job, char *data)
{
    entry_callback = 0;
    read_callback = 0;
    data[8] = '!';
    assert(!FM_Cardio_streamOpen(job));
    assert(!FM_Cardio_streamReadStart(job, "DCIM", "A.JPG", data, 8, 0, 0));
    assert(open_mode == 0 && open_callback && !read_callback);
    open_callback(0, 9);
    open_callback = 0;
    assert(read_size == 8 && FM_Cardio_transferPending());
    read_callback(0, 8);
    read_callback = 0;
    assert(data[8] == '!' && job->length == 8 && !entry_callback);
    assert(job->state == FM_CARDIO_DONE && last_completion.job == job);
    assert(last_completion.generation == job->generation);
    assert(!busy_at_completion && !FM_Cardio_transferPending() && FM_Cardio_streamOpen(job));
}

static void test_read_stream(void)
{
    struct FM_CardioJob job = {0}, other = {0};
    char data[9], text[16];
    reset();
    assert(FM_Cardio_streamClose(&job) == FM_CARDIO_REFUSED);
    assert(FM_Cardio_streamReadStart(&job, "", "A.JPG", data, 0, 0, 0) == FM_CARDIO_REFUSED);
    park_read(&job, data);
    assert(completion_count == 1);
    unsigned int first = job.generation;

    /* Only this session can discount token 9. Pending stock work still wins. */
    assert(FM_Cardio_stockBusy() && FM_Cardio_stockBusyBesides(&other));
    assert(!FM_Cardio_stockBusyBesides(&job));
    ((unsigned char *)device)[0x1f7] = 1;
    assert(FM_Cardio_stockBusyBesides(&job));
    ((unsigned char *)device)[0x1f7] = 0;

    /* The session's job serves nothing else; another job runs while it is parked. */
    assert(FM_Cardio_read(&job, "", "MENU.TXT", text, sizeof text) == FM_CARDIO_REFUSED);
    assert(FM_Cardio_streamOpen(&job));
    assert(!FM_Cardio_read(&other, "", "MENU.TXT", text, sizeof text));
    assert(FM_Cardio_streamRead(&job, data, 1, 1) == FM_CARDIO_REFUSED);
    assert(FM_Cardio_streamClose(&job) == FM_CARDIO_REFUSED && FM_Cardio_streamOpen(&job));
    open_callback(6, 0);
    open_callback = 0;
    assert(other.generation != first && completion_count == 2);
    data[1] = '!';
    assert(!FM_Cardio_streamRead(&job, data, 1, 1));
    assert(job.generation != first && !open_callback && read_size == 1);
    assert(FM_Cardio_transferPending() && !FM_Cardio_streamOpen(&job) && FM_Cardio_sessionRetained(&job));
    read_callback(0, 1);
    assert(job.state == FM_CARDIO_BUSY && close_handle == 9 && completion_count == 2);
    entry_callback(0);
    assert(job.state == FM_CARDIO_DONE && job.length == 1 && job.offset == 9 && data[1] == '!');
    assert(last_completion.job == &job && completion_count == 3);
    assert(!FM_Cardio_streamOpen(&job) && !FM_Cardio_sessionRetained(&job));

    park_read(&job, data);
    first = job.generation;
    assert(!FM_Cardio_streamClose(&job));
    assert(!open_callback && !read_callback && entry_callback && close_handle == 9);
    assert(job.state == FM_CARDIO_BUSY && job.generation != first && !FM_Cardio_streamOpen(&job));
    entry_callback(0);
    assert(job.state == FM_CARDIO_DONE && !job.length && completion_count == 5);
}

static void test_read_stream_failures(void)
{
    struct FM_CardioJob job = {0};
    char data[9];
    reset();
    /* A short chunk is the end of the file: the caller reads `length`. */
    park_read(&job, data);
    assert(!FM_Cardio_streamRead(&job, data, 8, 0));
    read_callback(0, 7);
    assert(job.state == FM_CARDIO_DONE && job.length == 7 && FM_Cardio_streamOpen(&job));
    assert(!FM_Cardio_streamClose(&job));
    entry_callback(0);
    assert(job.state == FM_CARDIO_DONE && !FM_Cardio_streamOpen(&job));

    /* Stock can reject a transfer and its cleanup on the issuing stack. */
    inline_error = 5;
    assert(!FM_Cardio_streamReadStart(&job, "", "B.JPG", data, 8, 0, 1));
    open_callback(0, 9);
    inline_error = 0;
    assert(job.state == FM_CARDIO_FAILED && job.status == 5 && completion_count == 4);
    assert(!FM_Cardio_transferPending() && !FM_Cardio_busy());

    /* So can an ordinary read's. */
    char text[16];
    inline_error = 5;
    assert(!FM_Cardio_read(&job, "", "B.TXT", text, sizeof text));
    open_callback(0, 9);
    inline_error = 0;
    assert(job.state == FM_CARDIO_FAILED && job.status == 5 && completion_count == 5);

    park_read(&job, data);
    storage_context_slot = NULL;
    assert(!FM_Cardio_streamClose(&job));
    assert(job.state == FM_CARDIO_FAILED && job.status == FM_CARDIO_MEDIUM_CHANGED);
    assert(!FM_Cardio_streamOpen(&job) && !entry_callback && completion_count == 7);
}

static void test_read_stream_timeout(void)
{
    struct FM_CardioJob job = {0};
    char data[9], other[16];
    reset();
    park_read(&job, data);
    assert(!FM_Cardio_streamRead(&job, data, 8, 0));
    assert(FM_Cardio_busy());
    now += 40002;
    assert(!FM_Cardio_busy() && job.status == FM_CARDIO_TIMED_OUT);
    assert(completion_count == 2 && FM_Cardio_transferPending() && !FM_Cardio_streamOpen(&job));
    unsigned int expired = job.generation;
    assert(!FM_Cardio_read(&job, "", "MENU.TXT", other, sizeof other));
    assert(last_completion.generation == expired && job.generation != expired);
    read_callback(0, 8);
    assert(!FM_Cardio_transferPending() && entry_callback && close_handle == 9);
    entry_callback(0);
    assert(job.state == FM_CARDIO_BUSY && !FM_Cardio_streamOpen(&job) && completion_count == 2);
    open_callback(6, 0);
    assert(job.status == FM_CARDIO_MISSING && completion_count == 3);

    entry_callback = 0;
    assert(!FM_Cardio_streamReadStart(&job, "", "B.JPG", data, 8, 0, 0));
    FM_Cardio_abandon(&job);
    assert(job.state == FM_CARDIO_FAILED && !FM_Cardio_busy());
    open_callback(0, 9);
    assert(entry_callback && close_handle == 9);
    entry_callback(0);
    assert(!FM_Cardio_streamOpen(&job) && completion_count == 4);
}

static void test_read_stream_replacement(void)
{
    struct FM_CardioJob job = {0};
    char data[9], other[9];
    reset();
    park_read(&job, data);
    assert(!FM_Cardio_streamRead(&job, data, 8, 0));
    void (*late_read)(int, int) = read_callback;
    FM_Cardio_abandon(&job);
    assert(FM_Cardio_transferPending() && last_completion.generation == job.generation);

    /* Leave an open outstanding too, then reuse the job on a new SD
     * card with the same numeric handle. Neither orphan may close it. */
    assert(!FM_Cardio_streamReadStart(&job, "", "B.JPG", other, 8, 0, 0));
    void (*late_open)(int, int) = open_callback;
    FM_Cardio_abandon(&job);
    storage_context_slot = NULL;
    assert(!FM_Cardio_ready());
    storage_context_slot = device;
    assert(!FM_Cardio_streamReadStart(&job, "", "C.JPG", other, 8, 0, 0));
    open_callback(0, 9);
    assert(job.generation != last_completion.generation);
    late_read(0, 8);
    late_open(0, 9);
    assert(!entry_callback && job.state == FM_CARDIO_BUSY && completion_count == 3);
    read_callback(0, 8);
    assert(!FM_Cardio_transferPending() && FM_Cardio_streamOpen(&job));
    assert(last_completion.generation == job.generation && completion_count == 4);

    /* Orphans on the current medium still need normal cleanup. */
    assert(!FM_Cardio_streamRead(&job, other, 8, 0));
    FM_Cardio_abandon(&job);
    read_callback(0, 8);
    assert(entry_callback && close_handle == 9);
    entry_callback(0);
    assert(!FM_Cardio_transferPending() && !FM_Cardio_busy() && completion_count == 5);
}

/* One rule per medium: writes for the SD card in the camera go on, writes for
 * the one before are refused, with no power cycle in between. */
static void test_medium_binding(void)
{
    struct FM_CardioJob job = {0};
    char buffer[8] = "written";
    reset();
    storage_context_slot = NULL;
    assert(FM_CardioCurrentMedium() == 0);
    assert(FM_Cardio_write(&job, 0, "", "A.TXT", buffer, sizeof buffer) == -1);
    storage_context_slot = device;
    const FM_CardioMedium first = FM_CardioCurrentMedium();
    assert(first && FM_CardioCheckMedium(first) == FM_CARDIO_MEDIUM_OK);
    assert(FM_CardioCheckMedium(0) == FM_CARDIO_NO_MEDIUM);

    storage_context_slot = NULL;
    assert(FM_CardioCheckMedium(first) == FM_CARDIO_STALE_MEDIUM);
    storage_context_slot = device;
    const FM_CardioMedium second = FM_CardioCurrentMedium();
    assert(second && first != second);
    assert(FM_CardioCheckMedium(first) == FM_CARDIO_STALE_MEDIUM);
    assert(FM_CardioCheckMedium(second) == FM_CARDIO_MEDIUM_OK);

    assert(FM_Cardio_write(&job, first, "", "A.TXT", buffer, sizeof buffer) == 0);
    assert(!open_callback && job.state == FM_CARDIO_FAILED && job.status == FM_CARDIO_WRITES_REFUSED);
    assert(FM_Cardio_write(&job, second, "", "A.TXT", buffer, sizeof buffer) == 0);
    assert(open_callback && open_mode == 1);
    open_callback(0, 7);
    assert(write_callback);
    write_callback(0, sizeof buffer);
    entry_callback(0);
    assert(job.state == FM_CARDIO_DONE);
}


/* A removal reported by the target must not be counted a second time by polling, and an undecided medium is none. */
static void test_sensed_presence(int edges)
{
    reset();
    sensed = 1;
    owns_edges = edges;
    assert(!FM_Cardio_ready() && !FM_CardioCurrentMedium());
    inserted = 1;
    medium_decided = 0;
    assert(!FM_Cardio_ready());
    medium_decided = 1;
    const FM_CardioMedium first = FM_CardioCurrentMedium();
    const FM_CardioMount mount = FM_CardioCurrentMount();
    assert(first && mount && FM_Cardio_mediaEpoch() == 0);
    FM_CardioQueue_storageClosed();
    assert(FM_CardioCurrentMedium() == first);
    assert(FM_CardioCurrentMount() == mount + 1);
    inserted = 0;
    if (edges) FM_CardioQueue_removed();
    assert(!FM_Cardio_ready() && !FM_CardioCurrentMount());
    assert(FM_Cardio_mediaEpoch() == 1);
    assert(!FM_Cardio_ready() && FM_Cardio_mediaEpoch() == 1);
    inserted = 1;
    const FM_CardioMedium second = FM_CardioCurrentMedium();
    assert(second && second != first && FM_CardioCurrentMount() == mount + 2);
    assert(FM_CardioCheckMedium(first) == FM_CARDIO_STALE_MEDIUM);
    assert(FM_CardioCheckMedium(second) == FM_CARDIO_MEDIUM_OK);
    inserted = 0;
    if (edges) FM_CardioQueue_removed();
    assert(!FM_Cardio_ready() && FM_Cardio_mediaEpoch() == 2);
}

int main(int argc, char **argv)
{
    device = calloc(1, 0x200);
    assert(device);
    if (argc != 2) return 2;
    if (strcmp(argv[1], "success") == 0) test_success();
    else if (strcmp(argv[1], "failure") == 0) test_failure();
    else if (strcmp(argv[1], "abandoned") == 0) test_abandoned_request_releases_queue();
    else if (strcmp(argv[1], "hold-timeout") == 0) test_abandoned_hold_timeout();
    else if (strcmp(argv[1], "stream") == 0) test_stream();
    else if (strcmp(argv[1], "read-stream") == 0) test_read_stream();
    else if (strcmp(argv[1], "read-failures") == 0) test_read_stream_failures();
    else if (strcmp(argv[1], "read-timeout") == 0) test_read_stream_timeout();
    else if (strcmp(argv[1], "read-replacement") == 0) test_read_stream_replacement();
    else if (strcmp(argv[1], "medium-binding") == 0) test_medium_binding();
    else if (strcmp(argv[1], "sensed-polled") == 0) test_sensed_presence(0);
    else if (strcmp(argv[1], "sensed-edges") == 0) test_sensed_presence(1);
    else return 2;
    free(device);
    return 0;
}
