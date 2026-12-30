#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "../../xpp/backup.c"
#include "block.h"

enum { BLOCK_BYTES = 128 * 1024, BLOCK_COUNT = 512, POLL_MS = 5, CHECKPOINT_BLOCKS = 32 };
enum { REQUEST_LIST, REQUEST_WRITE, REQUEST_STREAM, REQUEST_CLOSE, REQUEST_RECEIPT };
/* The end of the window that this build's target says stock does not read, and the first byte of it in the last block. */
#ifdef FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES
enum { TAIL_BYTES = FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES, FULL_CRC32 = 0x587d8c90 };
#else
enum { TAIL_BYTES = 0, FULL_CRC32 = 0x66ac130b };
#endif
enum { TAIL_START = BLOCK_BYTES - TAIL_BYTES };
static unsigned int tail_cleans;
static struct x70_lifetime_drain *drain;
static void (*timer_callback)(void), (*ui_callback)(void);
static struct FM_CardioJob *pending, *session;
static const char *payload;
static unsigned int polls_left, reads, writes, lists, takes, frees, abandons;
#ifdef XPP_CARDIO_NO_LIST
static int probe_result, probe_lost, probe_handle, probe_full;
static unsigned int probe_refusals;
#endif
static unsigned int callbacks, refused_submissions, last_label_state;
static unsigned int power_takes, power_gives, power_held;
static int simulate_wrap;
static unsigned int receipt_writes;
static char receipt_name_seen[16];
static char receipt_body_seen[512];
static unsigned int session_starts, session_writes, closes, close_attempts, explicit_closes;
static unsigned int fallback_writes, checkpoint_closes, acknowledged, durable_bytes, capability_queries;
#define MEDIUM 3u
static unsigned int request, request_final, close_refusals, swapped, swap_after_write;
static int in_ui, read_error, write_error, close_error, stall_write, stall_close;
static unsigned int read_error_at, write_error_at;
static int sessions_supported = 1, use_sessions = 1, stopping, close_status;
static int transition_gap, unrelated_dma;
volatile unsigned char ui_mode = 3;

int FM_PowerHold_take(void) { ++power_takes; ++power_held; return 0; }
void FM_PowerHold_give(void) { assert(power_held); --power_held; ++power_gives; }
void x70_callback_issued(void) { ++callbacks; }
void x70_callback_returned(void) { assert(callbacks); --callbacks; }

void block_taken(void) { assert(in_ui); ++takes; }
void block_released(void) { assert(in_ui && !pending && !session); ++frees; }

void block_cleaned(const void *storage, unsigned int bytes)
{
    const unsigned char *tail = storage;
    assert(in_ui && !pending && TAIL_BYTES != 0 && reads == BLOCK_COUNT);
    assert(storage == block_address() + TAIL_START && bytes == TAIL_BYTES);
    for (unsigned int i = 0; i < bytes; ++i) assert(tail[i] == 0xa5);
    ++tail_cleans;
}

int x70_lifetime_drain_register(struct x70_lifetime_drain *record)
{
    assert(!drain);
    drain = record;
    return 0;
}

int x70_lifetime_stopping(void) { return stopping; }

int x70_timer_start(struct x70_timer *timer, unsigned int id, unsigned int ms,
                    void (*callback)(void))
{
    (void)timer;
    assert(in_ui && id == X70_TIMER_PERIODIC && ms == POLL_MS && !timer_callback);
    timer_callback = callback;
    return 0;
}

int x70_timer_stop(struct x70_timer *timer)
{
    (void)timer;
    assert(in_ui);
    timer_callback = NULL;
    return 0;
}

int x70_menu_post(void (*callback)(void))
{
    assert(!in_ui && !ui_callback);
    ui_callback = callback;
    return 0;
}

int xpp_menu_post_pending(void (*callback)(void)) { return ui_callback == callback; }
void x70_menu_redraw(void) { assert(in_ui); }
void xpp_menu_labels_changed(void)
{
    assert(in_ui);
    last_label_state = FM_InternalBackup_status.state;
}

static unsigned char pattern(unsigned int block, unsigned int byte)
{
    return (unsigned char)(byte ^ (byte >> 8) ^ block ^ (block >> 8));
}

/* The file's bytes: the window's, with 0xa5 where the target says it is not read. */
static unsigned char expected(unsigned int block, unsigned int byte)
{
    if (block == BLOCK_COUNT - 1 && byte >= TAIL_START) return 0xa5;
    return pattern(simulate_wrap ? block & 0x7fu : block, byte); /* wrap at 16 MiB (128 blocks) */
}

int flash_read_wait(void *data, unsigned int address, unsigned int bytes, unsigned int mode)
{
    unsigned char *out = data;
    assert(in_ui && !pending && !mode);
    assert(address == FM_INTERNAL_STORAGE_BASE + reads * BLOCK_BYTES);
    assert((uintptr_t)data % 64 == 0 && data == block_address());
    assert(reads < BLOCK_COUNT);
    ++reads;
    if (read_error && reads == read_error_at) return read_error;
    /* A body with an unread tail has a stock reader that refuses a request ending at the window's end. */
    if (TAIL_BYTES != 0 && address + bytes >= FM_INTERNAL_STORAGE_BASE + FM_INTERNAL_STORAGE_BYTES) return -30;
    assert(bytes == (unsigned int)(reads == BLOCK_COUNT ? TAIL_START : BLOCK_BYTES));
    memset(out, 0xee, BLOCK_BYTES);
    unsigned int block_id = reads - 1;
    if (simulate_wrap) block_id &= 0x7fu; /* wrap at 16 MiB (128 blocks) */
    for (unsigned int i = 0; i < bytes; ++i) out[i] = pattern(block_id, i);
    return 0;
}

int FM_Cardio_ready(void) { return 1; }
FM_CardioMedium FM_CardioCurrentMedium(void) { return MEDIUM + swapped; }
enum FM_CardioMediumStatus FM_CardioCheckMedium(FM_CardioMedium medium)
{
    return medium == MEDIUM + swapped ? FM_CARDIO_MEDIUM_OK : FM_CARDIO_STALE_MEDIUM;
}
int FM_Cardio_transferPending(void) { return (pending && payload) || unrelated_dma; }
bool FM_Cardio_supports(enum FM_CardioCapability capability)
{
    ++capability_queries;
    return capability == FM_CARDIO_SEQUENTIAL_OFFSETS && sessions_supported;
}
int FM_Cardio_sessionRetained(const struct FM_CardioJob *job) { return job == session; }
int FM_Cardio_streamOpen(const struct FM_CardioJob *job)
{
    /* The real API reports only parked DONE ownership, never an in-flight close. */
    return job == session && job->state == FM_CARDIO_DONE && !pending && !transition_gap;
}

static void submit(struct FM_CardioJob *job, unsigned int kind)
{
    assert(in_ui && !pending);
    pending = job;
    request = kind;
    polls_left = 2;
    job->state = FM_CARDIO_BUSY;
    job->status = job->lost = 0;
}

static void queue_close(struct FM_CardioJob *job, int status)
{
    assert(session == job);
    payload = NULL;
    if (!pending) submit(job, REQUEST_CLOSE);
    else {
        assert(pending == job);
        request = REQUEST_CLOSE;
        polls_left = 2;
    }
    close_status = status;
    ++closes;
}

int FM_Cardio_busy(void)
{
    int result = 0;
    if (!pending || !in_ui) return pending != NULL;
    if ((payload && stall_write) || (request == REQUEST_CLOSE && stall_close) || --polls_left) return 1;
    if (payload) {
        /* Delay reading the submitted bytes until the native transfer ends. */
        for (unsigned int i = 0; i < BLOCK_BYTES; ++i)
            assert((unsigned char)payload[i] == expected(writes - 1, i));
        if (write_error && writes == write_error_at) result = write_error;
        if (request == REQUEST_STREAM) {
            if (!result) {
                acknowledged += BLOCK_BYTES;
                pending->offset = acknowledged;
                if (swap_after_write == writes) swapped = 1;
            }
            if (result || request_final) {
                if (request_final && !result) ++checkpoint_closes;
                queue_close(pending, result);
                return 1;
            }
        } else {
            assert(request == REQUEST_WRITE);
            ++closes;
            if (!result) durable_bytes = writes * BLOCK_BYTES;
        }
    } else if (request == REQUEST_CLOSE) {
        assert(session == pending);
        if (!close_error) durable_bytes = acknowledged;
        result = close_error ? close_error : close_status;
        session = NULL;
        pending->handle = 0;
        /* A different client's transfer cannot retain this closed buffer. */
        if (writes == BLOCK_COUNT) unrelated_dma = 1;
    }
#ifdef XPP_CARDIO_NO_LIST
    if (request == REQUEST_LIST) {
        result = probe_result;
        pending->handle = probe_handle;
        pending->lost = probe_lost;
    }
#endif
    pending->status = result;
    pending->state = result ? FM_CARDIO_FAILED : FM_CARDIO_DONE;
    pending = NULL;
    payload = NULL;
    return 0;
}

#ifdef XPP_CARDIO_NO_LIST
int FM_Cardio_read(struct FM_CardioJob *job, const char *folder, const char *name, char *buffer, int size)
{
    /* 001 contains an empty image, 002 an orphan receipt, 003 is free. */
    const char *paths[] = {"X10F_001.IMG", "X10F_002.IMG", "X10F_002.TXT", "X10F_003.IMG", "X10F_003.TXT"};
    assert(!strcmp(folder, "BACKUP") && buffer == block_address() && size == 64);
    if (probe_full) {
        assert(lists < 999);
        if (lists == 998) assert(!strcmp(name, "X10F_999.IMG"));
        probe_result = 0;
    } else {
        assert(lists < 5 && !strcmp(name, paths[lists]));
        if (probe_refusals && (lists == 2 || lists == 4)) {
            --probe_refusals;
            return -1;
        }
        probe_result = lists == 0 || lists == 2 ? 0 : 6;
    }
    ++lists;
    job->op = FM_CARDIO_READ;
    job->length = 0;
    submit(job, REQUEST_LIST);
    return 0;
}
#else
int FM_Cardio_list(struct FM_CardioJob *job, const char *folder, const char *filter,
                    struct FM_CardioEntry *entries, int capacity)
{
    const struct FM_CardioEntry names[] = {
        {.name = FM_INTERNAL_BACKUP_PREFIX "_002.IMG"}, {.name = FM_INTERNAL_BACKUP_PREFIX "_001.IMG"},
        {.name = "OTHER003.IMG"}, {.name = FM_INTERNAL_BACKUP_PREFIX "_003.TXT"},
    };
    assert(!strcmp(folder, "BACKUP") && !strcmp(filter, FM_INTERNAL_BACKUP_PREFIX "_???.IMG"));
    assert(capacity == 999 && (void *)entries == block_address());
    memcpy(entries, names, sizeof names);
    job->seen = job->count = sizeof names / sizeof names[0];
    ++lists;
    submit(job, REQUEST_LIST);
    return 0;
}
#endif

static int refuse(void)
{
    assert(!swapped);
    if (!refused_submissions) return 0;
    --refused_submissions;
    return 1;
}

static void check_range(const char *folder, const char *name, int length, unsigned int offset)
{
    assert(!strcmp(folder, "BACKUP") && !strcmp(name, FM_INTERNAL_BACKUP_PREFIX "_003.IMG"));
    assert(length == BLOCK_BYTES && offset == writes * BLOCK_BYTES && reads == writes + 1);
    assert(tail_cleans == (unsigned int)(TAIL_BYTES != 0 && reads == BLOCK_COUNT));
}

int FM_Cardio_writeAt(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                       char *buffer, int length, unsigned int offset)
{
    assert(!use_sessions && !session && medium == MEDIUM);
    check_range(folder, name, length, offset);
    if (refuse()) return -1;
    ++writes;
    ++fallback_writes;
    payload = buffer;
    submit(job, REQUEST_WRITE);
    return 0;
}

int FM_Cardio_streamStartAt(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                            char *buffer, int length, unsigned int offset, int final)
{
    assert(use_sessions && !session && !pending && medium == MEDIUM);
    check_range(folder, name, length, offset);
    assert(offset == session_starts * CHECKPOINT_BLOCKS * BLOCK_BYTES);
    assert(offset == durable_bytes && !final);
    if (refuse()) return -1;
    ++session_starts;
    session = job;
    job->handle = 42;
    job->offset = acknowledged = offset;
    ++writes;
    ++session_writes;
    payload = buffer;
    request_final = final;
    submit(job, REQUEST_STREAM);
    return 0;
}

int FM_Cardio_streamWrite(struct FM_CardioJob *job, char *buffer, int length, int final)
{
    assert(use_sessions && FM_Cardio_streamOpen(job));
    assert(length == BLOCK_BYTES && acknowledged == writes * BLOCK_BYTES && reads == writes + 1);
    assert(tail_cleans == (unsigned int)(TAIL_BYTES != 0 && reads == BLOCK_COUNT));
    assert(final == ((writes + 1u) % CHECKPOINT_BLOCKS == 0));
    if (refuse()) return -1;
    ++writes;
    ++session_writes;
    payload = buffer;
    request_final = final;
    submit(job, REQUEST_STREAM);
    return 0;
}

int FM_Cardio_streamClose(struct FM_CardioJob *job)
{
    assert(use_sessions && FM_Cardio_streamOpen(job) && !payload);
    ++close_attempts;
    if (close_refusals) {
        --close_refusals;
        return -1;
    }
    ++explicit_closes;
    queue_close(job, 0);
    return 0;
}

int FM_Cardio_write(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                     char *buffer, int length)
{
    assert(!strcmp(folder, "BACKUP") && !strcmp(name, FM_INTERNAL_BACKUP_PREFIX "_003.TXT"));
    assert(length > 0 && length < (int)sizeof receipt_body_seen && medium == MEDIUM);
    ++receipt_writes;
    strcpy(receipt_name_seen, name);
    memcpy(receipt_body_seen, buffer, (size_t)length);
    receipt_body_seen[length] = '\0';
    submit(job, REQUEST_RECEIPT);
    return 0;
}

void FM_Cardio_abandon(struct FM_CardioJob *job)
{
    assert(job == pending && in_ui);
    ++abandons;
    job->state = FM_CARDIO_FAILED;
    job->lost = 1;
    /* The native request may still access staging or own its close. */
}

static unsigned int completions;
static int completion_result;

static void completed(int result)
{
    assert(in_ui && !timer_callback);
    assert(FM_InternalBackup_status.state == (result ? FM_BACKUP_FAILED : FM_BACKUP_DONE));
    if (!FM_InternalBackup_status.poisoned) assert(!pending && !session && frees == 1);
    if (!result) assert(writes == BLOCK_COUNT && durable_bytes == BLOCK_COUNT * BLOCK_BYTES);
    ++completions;
    completion_result = result;
}

static int start(void)
{
    in_ui = 1;
    int result = FM_InternalBackup_start_notify(completed);
    in_ui = 0;
    return result;
}

static void step(void)
{
    unsigned int before_reads = reads;
    unsigned int before_writes = writes;
    assert(timer_callback && !ui_callback);
    timer_callback();
    timer_callback(); /* Repeated timer firings coalesce until UI runs. */
    assert(ui_callback && reads == before_reads && writes == before_writes);
    void (*callback)(void) = ui_callback;
    ui_callback = NULL;
    in_ui = 1;
    callback();
    in_ui = 0;
    assert(reads - before_reads <= 1 && writes - before_writes <= 1);
    assert(!callbacks);
    assert(FM_InternalBackup_status.committed_bytes <= durable_bytes);
}

static void run_to_completion(unsigned int limit)
{
    for (unsigned int i = 0; i < limit && timer_callback; ++i) step();
    assert(!timer_callback && !ui_callback);
    assert(completions == 1);
}

static int drain_status(void)
{
    assert(drain);
    return drain->drain(drain->context);
}

/* A drain closes admission for good. The next start here stands for one that no drain came before. */
static void reopen(void) { FM_gate &= ~FM_CLOSED; }

static void expect_end(int error, int poisoned)
{
    const struct FM_InternalBackupStatus *status = &FM_InternalBackup_status;
    assert(status->state == (error ? FM_BACKUP_FAILED : FM_BACKUP_DONE) && status->error == error);
    assert(last_label_state == status->state);
    assert(completions == 1 && completion_result == error);
    assert(status->poisoned == (unsigned int)poisoned && frees == (unsigned int)!poisoned);
    assert(power_takes == 1 && power_gives == 1 && !power_held);
    assert(drain_status() == (poisoned ? X70_LIFETIME_BUSY : 0));
    assert(block_held() == poisoned); /* A late native request may still own a poisoned job's block. */
}

int main(int argc, char **argv)
{
    struct FM_InternalBackupStatus *status = &FM_InternalBackup_status;
    assert(argc == 2);
    const char *scenario = argv[1];
    if (!strcmp(scenario, "allocation-failure")) {
        block_refuse(1);
        assert(start() == FM_BACKUP_MEMORY);
        assert(status->state == FM_BACKUP_FAILED && status->error == FM_BACKUP_MEMORY);
        assert(!takes && !lists && !reads && !writes && !frees);
        assert(!status->poisoned && !timer_callback && drain_status() == 0);
        assert(!completions && !power_takes && !power_gives);
        block_refuse(0);
        reopen();
        assert(!start() && takes == 1 && lists == 1);
        return 0;
    }

    if (!strcmp(scenario, "second-backup")) {
        for (unsigned int run = 1; run <= 2; ++run) {
            completions = reads = writes = closes = frees = power_takes = power_gives = 0;
            assert(!block_held() && !start() && takes == run && block_held());
            step();
            step();
            assert(reads == 1 && writes == 1 && !frees && block_held());
            FM_InternalBackup_cancel();
            run_to_completion(5);
            expect_end(FM_BACKUP_CANCELED, 0);
            assert(lists == run && closes == 1);
            session_starts = durable_bytes = 0;
            reopen();
        }
        return 0;
    }

#ifdef XPP_CARDIO_NO_LIST
    if (!strcmp(scenario, "probe-timeout")) {
        probe_refusals = FM_WAIT_POLLS + 1;
        assert(!start());
        run_to_completion(FM_WAIT_POLLS + 8);
        expect_end(-110, 0);
        assert(lists == 2 && !probe_refusals && !reads && !writes && !receipt_writes);
        return 0;
    }
    if (!strncmp(scenario, "probe-", 6)) {
        probe_full = !strcmp(scenario, "probe-full");
        assert(!start() && pending);
        int expected = 6;
        if (!strcmp(scenario, "probe-error")) expected = -19;
        if (!strcmp(scenario, "probe-handle")) probe_handle = 42;
        if (!strcmp(scenario, "probe-lost")) probe_lost = 1;
        probe_result = expected;
        if (!strcmp(scenario, "probe-cancel")) {
            FM_InternalBackup_cancel();
            expected = FM_BACKUP_CANCELED;
        }
        if (probe_full) { probe_result = 0; expected = FM_BACKUP_NAMES_FULL; }
        run_to_completion(2000);
        expect_end(expected, probe_lost);
        assert(lists == (probe_full ? 999u : 1u) && !reads && !writes && !receipt_writes);
        return 0;
    }
    probe_refusals = 2000 / FM_POLL_MS;
#endif
    use_sessions = strcmp(scenario, "fallback") && strcmp(scenario, "sd-failure-fallback");
    sessions_supported = use_sessions;
    assert(!start() && lists == 1 && pending && status->state == FM_BACKUP_LISTING);
    assert(power_takes == 1 && power_held == 1 && capability_queries == 1);
    /* Runtime capability is selected once, before the first payload. */
    sessions_supported = !use_sessions;
    if (!strcmp(scenario, "full-backup") || !strcmp(scenario, "fallback") || !strcmp(scenario, "wrap-detected")) {
        simulate_wrap = !strcmp(scenario, "wrap-detected");
        refused_submissions = simulate_wrap ? 0 : 2;
        run_to_completion(4 * BLOCK_COUNT + 16 + 2000 / FM_POLL_MS);
#ifdef XPP_CARDIO_NO_LIST
        assert(lists == 5 && !probe_refusals);
#endif
        expect_end(simulate_wrap ? FM_BACKUP_WRAP : 0, 0);
        assert(reads == BLOCK_COUNT && writes == BLOCK_COUNT && status->blocks == BLOCK_COUNT);
        assert(status->committed_bytes == BLOCK_COUNT * BLOCK_BYTES);
        assert(!strcmp(status->name, FM_INTERNAL_BACKUP_PREFIX "_003.IMG") && capability_queries == 1);
        assert(!explicit_closes && !close_attempts);
        assert(receipt_writes == 1 && !strcmp(receipt_name_seen, FM_INTERNAL_BACKUP_PREFIX "_003.TXT"));
        assert(strstr(receipt_body_seen, "FILE=" FM_INTERNAL_BACKUP_PREFIX "_003.IMG\r\n") != NULL);
        assert(strstr(receipt_body_seen, "BYTES=67108864\r\nBLOCKS=512\r\n") != NULL);
        assert(strstr(receipt_body_seen, "BLK0_CRC32=") != NULL);
        assert(strstr(receipt_body_seen, "BANK3_CRC32=") != NULL);
        /* The fixture window ends at 0x16000000. */
        assert((strstr(receipt_body_seen, "NOT_READ=") != NULL) == (TAIL_BYTES != 0));
        if (TAIL_BYTES != 0)
            assert(strstr(receipt_body_seen, "\r\nNOT_READ=0x15ff0000 (65536 bytes filled with 0xa5)\r\nCRC32=") != NULL);
        if (simulate_wrap) {
            assert(status->wrap_detected == 1);
            assert(strstr(receipt_body_seen, "WRAP_CHECK=FAIL\r\n") != NULL);
        } else {
            assert(status->wrap_detected == 0);
            assert(status->crc32 == (unsigned int)FULL_CRC32); /* Independently computed fixture CRC. */
            assert(strstr(receipt_body_seen, TAIL_BYTES != 0 ? "CRC32=587d8c90\r\n" : "CRC32=66ac130b\r\n") != NULL);
            assert(strstr(receipt_body_seen, "WRAP_CHECK=OK\r\n") != NULL);
        }
        if (use_sessions) {
            assert(session_starts == 16 && session_writes == 512 && !fallback_writes);
            assert(closes == 16 && checkpoint_closes == 16);
        } else {
            assert(!session_starts && !session_writes && fallback_writes == 512 && closes == 512);
        }
        return 0;
    }

    if (!strcmp(scenario, "read-failure")) { read_error = -7; read_error_at = 1; }
    step();
    assert(status->state == FM_BACKUP_LISTING && !reads && !writes && !frees);
    step();
    assert(reads == 1);
    if (read_error) {
        expect_end(read_error, 1);
        assert(!pending && !session && !writes);
        return 0;
    }
    assert(status->state == FM_BACKUP_WRITING && pending && writes == 1);

    if (!strcmp(scenario, "timeout")) {
        stall_write = 1;
        run_to_completion(60000 / POLL_MS + 2);
        expect_end(-110, 1);
        assert(abandons == 1 && pending && payload && session && writes == 1);
        assert(start() == FM_BACKUP_BUSY && takes == 1 && lists == 1);
        return 0;
    }
    if (!strcmp(scenario, "sd-failure-fallback")) {
        write_error = -28;
        write_error_at = 1;
        run_to_completion(2);
        expect_end(-28, 1);
        assert(!pending && !abandons && writes == 1);
        return 0;
    }
    if (!strcmp(scenario, "close-failure")) {
        close_error = -9;
        run_to_completion(4 * CHECKPOINT_BLOCKS + 2);
        expect_end(close_error, 0);
        assert(!pending && !session && writes == CHECKPOINT_BLOCKS && closes == 1);
        assert(status->committed_bytes == 0 && durable_bytes == 0);
        return 0;
    }
    if (!strcmp(scenario, "sd-failure")) {
        write_error = -28;
        write_error_at = 2;
        step();
        step();
        assert(writes == 2 && reads == 2 && status->blocks == 1 && !status->committed_bytes);
        step();
        step();
        assert(request == REQUEST_CLOSE && pending && !payload && !completions && !frees);
        run_to_completion(2);
        expect_end(-28, 0);
        assert(closes == 1 && durable_bytes == BLOCK_BYTES && !abandons);
        assert(status->committed_bytes == 0); /* Failed job does not claim a committed checkpoint. */
        return 0;
    }

    int read_failed = !strcmp(scenario, "read-failure-parked");
    int latch = !strcmp(scenario, "sd-card-changed");
    int parked = !strcmp(scenario, "cancel-parked") || !strcmp(scenario, "refused-timeout");
    int gap = !strcmp(scenario, "quiesce-close-transition");
    int quiesce = gap || !strcmp(scenario, "quiesce-close");
    int close_timeout = !strcmp(scenario, "close-timeout");
    int play = !strcmp(scenario, "play-during-write");
    if (read_failed) { read_error = -7; read_error_at = 2; }
    else if (latch) swap_after_write = 1;
    else if (parked) refused_submissions = FM_WAIT_POLLS + 1;
    else if (play) ui_mode = 4;
    else {
        assert(quiesce || close_timeout || !strcmp(scenario, "cancel"));
        FM_InternalBackup_cancel();
        assert(start() == FM_BACKUP_BUSY); /* Refused start preserves cancellation. */
    }
    if (quiesce) {
        stopping = 1;
        close_refusals = gap ? 0 : 2;
        transition_gap = gap;
        assert(drain_status() == X70_LIFETIME_BUSY);
    }
    step();
    assert(pending && !frees && !completions && reads == 1);
    step();
    assert(status->blocks == 1 && writes == 1 && !status->committed_bytes);
    if (parked) {
        assert(!pending && session && reads == 2 && status->state == FM_BACKUP_STAGED);
        if (!strcmp(scenario, "refused-timeout")) {
            run_to_completion(FM_WAIT_POLLS + 4);
            expect_end(-110, 0);
            assert(closes == 1 && explicit_closes == 1 && durable_bytes == BLOCK_BYTES);
            return 0;
        }
        FM_InternalBackup_cancel();
        step();
    }
    if (quiesce) {
        assert(!pending && session && close_attempts == (unsigned int)!gap && timer_callback && !completions && !frees);
        step();
        assert(close_attempts == (unsigned int)(gap ? 0 : 2) && !pending && session && !completions && !frees);
        assert(FM_job.state == FM_CARDIO_DONE && !status->committed_bytes);
        /* Public close remains refused during quiesce; the owner closes it. */
        transition_gap = 0;
        in_ui = 1;
        queue_close(session, 0);
        in_ui = 0;
    }
    assert(pending && request == REQUEST_CLOSE && !payload && session && !completions && !frees);
    assert(drain_status() == X70_LIFETIME_BUSY);
    if (close_timeout) {
        stall_close = 1;
        run_to_completion(FM_WAIT_POLLS + 2);
        expect_end(FM_BACKUP_CANCELED, 1);
        assert(abandons == 1 && pending && !payload && session);
        return 0;
    }
    run_to_completion(2);
    expect_end(read_failed ? -7 : latch ? FM_CARDIO_WRITES_REFUSED : FM_BACKUP_CANCELED, read_failed);
    assert(reads == (unsigned int)(read_failed || parked ? 2 : 1) && writes == 1);
    assert(!pending && !session && closes == 1 && durable_bytes == BLOCK_BYTES);
    assert(explicit_closes == (unsigned int)!quiesce);
    if (!read_failed) assert(status->committed_bytes == BLOCK_BYTES);
    return 0;
}

