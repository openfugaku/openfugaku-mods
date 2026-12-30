/* X-Processor Pro and 4: stock's storage requests, with what each body needs beside them. The target
 * header's XPP_CARDIO_* switches say what that is (include/fm_cardio_xpp_state.h). */
#include "include/fm_cardio_xpp_state.h"
#include "../include/fm_cardio_callbacks.h"

int storage_read_async_wrapper(FM_CardioValueCallback callback, int handle, int size, void *buffer);
int storage_write_file_async(FM_CardioValueCallback callback, int handle, int size, const void *buffer);
/* The close takes the handle, a final size (0 keeps the stream's) and a timestamp; a failed request's
 * handle is closed with it too. x100f-212: the close handler 0x966f70 sends a close with a size or a
 * timestamp to 0x969018 (set size/time), which commits the slot's directory entry as the slot holds it; a
 * close with neither goes to 0x968e40, which clears the entry's byte 0x0C first. */
int storage_entry_async(FM_CardioStatusCallback callback, int handle, int size, int timestamp);
void storage_seek_async(FM_CardioStatusCallback callback, void *handle, unsigned int low, int high, int origin);

FM_CARDIO_QUEUE_DEFINE(X70_SHARED);
X70_SHARED struct FM_CardioXppBanks FM_cardioXppBanks;
X70_SHARED volatile struct FM_CardioStats FM_cardioStats;

/* ---- the callbacks ---- */

static void count(volatile unsigned int *bytes, int bank, int status, int moved)
{
    if (!status && moved > 0 && FM_CardioBankOwnsJob(Q.state[bank])) *bytes += (unsigned int)moved;
}
static void read_whole(int bank, int status, int bytes)
{
    count(&FM_cardioStats.read_bytes, bank, status, bytes);
    FM_CardioStep_readWhole(bank, status, bytes);
}
static void read_range(int bank, int status, int bytes)
{
    count(&FM_cardioStats.read_bytes, bank, status, bytes);
    FM_CardioStep_readRange(bank, status, bytes);
}
static void wrote(int bank, int status, int bytes)
{
    count(&FM_cardioStats.written_bytes, bank, status, bytes);
    FM_CardioStep_wrote(bank, status, bytes);
}
FM_CARDIO_FILE_CALLBACKS(read_whole, read_range, wrote);
FM_CARDIO_STATUS_CALLBACKS(FM_cardioXppDeleted, FM_CardioStep_answered);

/* ---- requests ---- */

void FM_CardioXpp_stage(int k, int stage)
{
    XB.stage[k] = stage;
    XB.quiet[k] = 0;
}

unsigned int FM_CardioXpp_issuing(int k, int stage)
{
    unsigned int now = 0;
    FM_CardioXpp_stage(k, stage);
#ifdef XPP_CARDIO_WORKER
    now = MS() | 1u;
    if (XB.queued_at[k]) {
        unsigned int delay = now - XB.queued_at[k];
        if (delay > FM_cardioStats.queue_wait_ms_max) FM_cardioStats.queue_wait_ms_max = delay;
        XB.queued_at[k] = 0;
    }
    XB.request_at[k] = now;
#endif
    return now;
}

void FM_CardioXpp_issued(unsigned int start)
{
#ifdef XPP_CARDIO_WORKER
    unsigned int elapsed = (MS() | 1u) - start;
    if (elapsed > FM_cardioStats.issue_ms_max) FM_cardioStats.issue_ms_max = elapsed;
#else
    (void)start;
#endif
}

void FM_CardioProvider_read(int k, FM_CardioValueCallback callback, int handle, int size, void *buffer)
{
    const unsigned int start = FM_CardioXpp_issuing(k, FM_CARDIO_REQUEST_TRANSFER);
    ++FM_cardioStats.reads;
    ISSUE storage_read_async_wrapper(callback, handle, size, buffer);
    FM_CardioXpp_issued(start);
}

void FM_CardioProvider_write(int k, FM_CardioValueCallback callback, int handle, int size, const void *buffer)
{
    const unsigned int start = FM_CardioXpp_issuing(k, FM_CARDIO_REQUEST_TRANSFER);
    ++FM_cardioStats.writes;
    ISSUE storage_write_file_async(callback, handle, size, buffer);
    FM_CardioXpp_issued(start);
}

void FM_CardioProvider_seek(int k, FM_CardioStatusCallback callback, int handle, unsigned int offset)
{
    const unsigned int start = FM_CardioXpp_issuing(k, FM_CARDIO_REQUEST_TRANSFER);
    ++FM_cardioStats.seeks;
    ISSUE storage_seek_async(callback, (void *)(unsigned long)handle, offset, 0, 0);
    FM_CardioXpp_issued(start);
}

void FM_CardioProvider_close(int k, FM_CardioStatusCallback callback, int handle, int size)
{
    const unsigned int start = FM_CardioXpp_issuing(k, FM_CARDIO_REQUEST_CLOSE);
    ++FM_cardioStats.closes;
    ISSUE storage_entry_async(callback, handle, size == FM_CARDIO_CLOSE_FAILED ? 0 : size, 0);
    FM_CardioXpp_issued(start);
}

/* An open for writing creates the folders of its path. */
int FM_CardioProvider_makeFolder(int k, const char *path) { (void)k; (void)path; return -1; }
int FM_CardioProvider_makeFolderNow(const char *path) { (void)path; return -1; }

#ifdef XPP_CARDIO_ASYNC_OPEN
/* Target-selected volume open (XPP_CARDIO_ASYNC_OPEN). The X100F stock stub blocks its caller until the
 * media task has opened the file (its builder takes the stub's leftover r3 as "wait"), and our
 * opens run on stock's shared software-timer thread. This is the stub (0xcc901c) with the wait
 * argument 0, without its two `b .` traps and without its write-mode DCF bookkeeping:
 * - the stub's trap on a path without a drive letter, and on a drive with no index (-1), becomes a
 *   callback with status 8 (the builder's own "bad drive" status), so the job ends normally;
 * - after a successful write-mode open (mode & ~2 == 1) the stub parses the path as a DCF name
 *   (0xcc82e8 against the "\DCIM\XXX..." template) and moves stock's tracked folder/file numbers
 *   (0xcc70ac / 0xcc7000) towards it. A FUJIMOD path never matches the template (it parses as 0/0),
 *   and mods never write DCIM files, so skipping it only removes a pointless update of stock's
 *   numbering with zeros.
 * Every other stock call below is already asynchronous on this body (x100f-212.h). The callback runs
 * on the media task, exactly as before (and synchronously, in this call, on the builder's early
 * error paths: no card, bad drive), and it is the only source of the handle.
 * On X-T20 the volume thunk already fixes wait=0. Calling it directly also
 * skips the outer wrapper's FRAME NO. counter updates for non-DCF paths. */
typedef int (*xpp_open_export)(FM_CardioValueCallback callback, const char *path, int mode, int wait);
int FM_CardioXpp_open(void (*callback)(int status, int handle), const char *path, int mode)
{
    const volatile int *index = (const volatile int *)XPP_CARDIO_DRIVE_INDEX;
    const volatile unsigned long *exports = (const volatile unsigned long *)XPP_CARDIO_DRIVE_EXPORTS;
    unsigned int letter = (unsigned char)path[0];
    unsigned long table;
    int drive;
    if (letter - 'a' < 26u) letter -= 32;
    if (path[1] != ':' || letter - 'A' >= 26u ||
        (drive = index[letter - 'A']) < 0 || (table = exports[drive]) == 0) {
        callback(8, 0);
        return 0;
    }
    return (*(const xpp_open_export *)(table + XPP_CARDIO_OPEN_EXPORT))(callback, path, mode, 0);
}
#endif

/* ---- the drive ---- */

#ifdef XPP_CARDIO_DRIVE_INDEX
/* Target switch (x100f-212.h XPP_CARDIO_DRIVE_INDEX): the drive guard before every stock storage
 * stub call. The path stubs (open 0xcc901c, delete 0xcc9260, find 0xcc9484/0xcc94dc) spin `b .`
 * (0xcc9044/0xcc9108, 0xcc9280/0xcc92bc, ...) when the letter's entry in the index table 0x111b0d8 is
 * -1, and the handle stubs (read 0xcc9118, write 0xcc9148, close 0xcc9178, seek 0xcc91ec) call
 * through *0x111a26c (drive 0's export table) unchecked. So a request is sent only while A:'s index
 * is a drive, that drive's export table is set and so is *0x111a26c; otherwise nothing is called and
 * the job fails FM_CARDIO_NO_DRIVE (a new job is refused until the drive is back). */
X70_SHARED volatile unsigned int FM_cardioDriveRefusals;
int FM_CardioProvider_driveReady(void)
{
    const volatile int *index = (const volatile int *)XPP_CARDIO_DRIVE_INDEX;
    const volatile unsigned long *exports = (const volatile unsigned long *)XPP_CARDIO_DRIVE_EXPORTS;
    int drive = index[0];
    if (drive >= 0 && drive < 26 && exports[drive] != 0 && exports[0] != 0)
        return 1;
    FM_cardioDriveRefusals++;
    return 0;
}
#else
int FM_CardioProvider_driveReady(void) { return 1; }
#endif

/* The one SD card volume is drive A; stock opens of DCIM files and of its own FFDB folder name it so
 * (emulator traces of fs_open_async, 2026-10-31). There is no current-drive wrapper here. */
char FM_CardioProvider_drive(void) { return 'A'; }

/* ---- buffers ---- */

#ifdef XPP_CARDIO_DMA_SAFE
/* Target switch (x100f-212): stock's file read may DMA whole sectors straight into the destination
 * and its write may DMA from the source (fm_cardio.h), but this body's mod memory
 * (X70_SHARED included) is cached and its 0x40000000 alias is read-only. So every destination and
 * source range is cleaned and invalidated to the point of coherency (DCCIMVAC, Cortex-A7 MPCore:
 * broadcast, through the L2) before its request, and a read destination again after the DMA,
 * before the CPU touches it: no dirty line can be written back over the card's data and no stale
 * line can hide it. */
void FM_CardioProvider_syncBuffer(const void *start, int bytes)
{
    static unsigned int step;
    unsigned long a, end;
    if (!bytes) return;
    if (!step) { unsigned int ctr; __asm__ volatile("mrc p15, 0, %0, c0, c0, 1" : "=r"(ctr)); step = 4u << ((ctr >> 16) & 0xfu); }
    a = (unsigned long)start & ~(unsigned long)(step - 1u);
    end = (unsigned long)start + (unsigned long)bytes;
    __asm__ volatile("dsb" ::: "memory");
    for (; a < end; a += step) __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" :: "r"(a) : "memory");
    __asm__ volatile("dsb" ::: "memory");
}
/* The buffer rule: a read destination starts on a 64-byte line (the
 * Cortex-A7's; the stock driver itself asserts 32) and covers whole lines, so no other variable
 * shares a line the DMA writes and the cleans and invalidates above touch; a write source starts on a
 * line. A buffer that breaks it is refused (the job is not begun). */
#define DMA_LINE 64u
X70_SHARED volatile unsigned int FM_cardioDmaRefusals;
int FM_CardioProvider_bufferOk(const void *buffer, unsigned int bytes, int reading)
{
    if ((((unsigned long)buffer) | (reading ? (unsigned long)bytes : 0)) % DMA_LINE == 0) return 1;
    FM_cardioDmaRefusals++;
    return 0;
}
int FM_CardioProvider_holdsTransfer(int k) { return Q.transfer[k]; }
#else
int FM_CardioProvider_bufferOk(const void *buffer, unsigned int bytes, int reading)
{ (void)buffer; (void)bytes; (void)reading; return 1; }
void FM_CardioProvider_syncBuffer(const void *buffer, int bytes) { (void)buffer; (void)bytes; }
/* A lost sequential transfer keeps the queue too: session ownership is
 * independent of whether the target needs explicit cache maintenance. */
int FM_CardioProvider_holdsTransfer(int k) { return Q.transfer[k] && Q.stream[k]; }
#endif

/* ---- the queue's questions ---- */

#ifdef XPP_CARDIO_WATCHDOG
unsigned int FM_CardioProvider_milliseconds(void) { return MS(); }
#else
/* The queue reads the time only for the watchdog, which FM_CardioProvider_watches turns down here. No body without one
 * needs its stock clock located. */
unsigned int FM_CardioProvider_milliseconds(void) { return 0; }
#endif
int FM_CardioProvider_reportsRemovals(void) { return 0; }
FM_CardState FM_cardState(void) { return FM_CardioQueue_sampledState(); }

void FM_CardioProvider_poll(void)
{
    FM_CardioXpp_sampleShot();
    FM_CardioXpp_runRecorded();
}

int FM_CardioProvider_watches(void)
{
#ifdef XPP_CARDIO_WORKER
    /* Only the owner mutates request timeout state. A producer cannot race a
     * completion releasing and reusing the same bank. */
    if (!FM_CardioWorker_owner()) {
        FM_CardioWorker_wake();
        return 0;
    }
#endif
#ifdef XPP_CARDIO_WATCHDOG
    return 1;
#else
    return 0;
#endif
}

int FM_CardioProvider_watch(int k, int state, unsigned int now)
{
#ifdef XPP_CARDIO_WORKER
    /* The worker may be inside a native wait before issue returns. Its
     * bank and path must remain owned; timers cannot revoke that call. */
    if (ISSUING(k)) return 1;
#endif
#ifdef XPP_CARDIO_REQUEST_TIMEOUT_MS
    if (state == FM_CARDIO_BANK_LIVE && !XB.quarantine[k]) {
        unsigned int quiet = XB.quiet[k];
        /* Restart the request clock while stock's media layer works or holds requests back
         * (ours may be queued behind them), and while its callback waits to be run here. */
        if (!quiet || *(const volatile unsigned int *)XPP_CARDIO_MEDIA_BUSY ||
            *(const volatile unsigned int *)XPP_CARDIO_MEDIA_HELD || XB.deferred[k])
            XB.quiet[k] = now;
        else if (now - quiet >= XPP_CARDIO_REQUEST_TIMEOUT_MS) {
            FM_CardioXpp_requestLost(k, now);
            return 1;
        }
    }
#endif
    /* No job timeout while a chain waits on purpose, so a long S1 hold never ends a write between its
     * open and its close. */
    if (state == FM_CARDIO_BANK_LIVE && FM_CardioXpp_paused(k)) {
        Q.since[k] = now;
        return 1;
    }
    return 0;
}

/* Callbacks carry no job identity, so an old request that answers after its bank was freed and reused
 * would be taken as the new job's step. A request taken as lost may still be queued in stock (its token
 * is presumed held, the leak cap keeps new jobs from starting once 4 are lost), and one stock is still
 * working on is not lost: keep the bank reserved in both cases. A deletion or protect request can have
 * been accepted by stock without owning a token: only its callback can release an orphaned bank. */
int FM_CardioProvider_mayFree(int k)
{
    return !XB.listing[k] && XB.stage[k] != FM_CARDIO_REQUEST_DELETE && XB.stage[k] != FM_CARDIO_REQUEST_READONLY &&
        !(XB.stage[k] & FM_CARDIO_REQUEST_LOST) && !FM_CardioXpp_stockGate(0, 0, 0);
}

int FM_CardioProvider_enter(void)
{
#ifdef XPP_CARDIO_WORKER
    return FM_CardioWorker_enter();
#else
    return 1;
#endif
}

int FM_CardioProvider_present(void)
{
    return FM_CardioXpp_selected() && FM_CardioXpp_driveMounted();
}

void FM_CardioProvider_leave(void)
{
#ifdef XPP_CARDIO_WORKER
    FM_CardioWorker_leave();
#endif
}

#ifdef XPP_CARDIO_WORKER
static int is_listing(int op)
{
    return op == FM_CARDIO_LIST || op == FM_CARDIO_LIST_FOLDERS;
}

/* A listing keeps its payload and the volume's cursor until its last callback. */
static int listing_under_way(void)
{
    int k;
    for (k = 0; k < FM_CARDIO_BANKS; k++)
        if (Q.state[k] != FM_CARDIO_BANK_FREE && XB.listing[k]) return 1;
    return 0;
}
#endif

static int budget_left(int op)
{
#ifdef XPP_CARDIO_REQUEST_TIMEOUT_MS
    if (FM_CardioXpp_lostTokens() + FM_CardioXpp_sessions() >= XPP_CARDIO_MAX_LEAKS) return 0;
#endif
    /* One session: it keeps one of the four callback identities and leaves three for ordinary requests
     * and late completion cleanup. */
    return !((op == FM_CARDIO_STREAM_WRITE || op == FM_CARDIO_STREAM_READ) && FM_CardioXpp_sessions());
}

int FM_CardioProvider_admit(struct FM_CardioJob *job, int op, struct FM_CardioAdmission *seen)
{
#ifdef XPP_CARDIO_WORKER
    if (!FM_CardioWorker_ready() || (is_listing(op) && listing_under_way())) return 0;
#endif
    if (FM_CardioXpp_sessionBank(job) >= 0 || FM_cardioHalted || !budget_left(op)) return 0;
#ifdef XPP_CARDIO_STOCK_GATE
    seen->revision = FM_CardioXpp_foreignRevision();
    seen->tick = *(const volatile unsigned int *)XPP_CARDIO_MEDIA_LAST;
    seen->epoch = Q.media_epoch;
    seen->generation = FM_cardioGeneration;
    seen->settled = FM_CardioXpp_settledOperation(op);
#ifdef XPP_CARDIO_BATCH
    seen->continuing = FM_CardioXpp_batchOperation(op) && FM_CardioXpp_continuing(seen->revision, seen->settled);
    if (FM_CardioXpp_stockGate(seen->continuing, 1, seen->settled)) { FM_cardioStockWaits++; return 0; }
    if (seen->revision != FM_CardioXpp_foreignRevision()) return 0;
#else
    if (FM_CardioXpp_stockGate(0, 0, seen->settled)) { FM_cardioStockWaits++; return 0; }
#endif
#else
    (void)seen;
#endif
    return FM_CardioProvider_driveReady();     /* deferred: the caller tries again later */
}

int FM_CardioProvider_confirm(struct FM_CardioJob *job, int op, const struct FM_CardioAdmission *seen)
{
    (void)job; (void)op; (void)seen;
#ifdef XPP_CARDIO_BATCH
    /* Do not absorb a foreign dequeue or SD card replacement that raced the
     * gate into the new job's attribution snapshot. */
    if (seen->revision != FM_CardioXpp_foreignRevision() || seen->epoch != Q.media_epoch ||
        seen->generation != FM_cardioGeneration ||
        (seen->continuing && !FM_CardioXpp_continuing(seen->revision, seen->settled))) return 0;
#endif
#ifdef XPP_CARDIO_WORKER
    /* The first check could precede a different producer's entire listing, or
     * a session start it completed. Recheck while the queue is held. */
    if ((is_listing(op) && listing_under_way()) || !budget_left(op)) return 0;
#endif
    return 1;
}

void FM_CardioProvider_began(int k, struct FM_CardioJob *job, const struct FM_CardioAdmission *seen)
{
    FM_CardioXpp_continuationStarted(job, seen);
    XB.session_pending[k] = 0;
    XB.session_generation[k] = job->generation;
    XB.session_cancel[k] = 0;
#ifdef XPP_CARDIO_WORKER
    XB.queued_at[k] = MS() | 1u;
    XB.listing[k] = (unsigned char)is_listing(job->op);
    /* Protect the producer's operation-specific initialization until its
     * initial request is published and the owner has issued it. */
    XB.issuing[k] = 1;
#endif
    XB.retry[k] = 0;
    XB.token[k] = 0;
    /* The request clock starts clear (x100f-p4fix): a job that ended without a callback (an open the
     * exec gate canceled) left its last stamp, and the watchdog took the bank's next job as lost (5 s of "quiet" since
     * that stamp) before its first request: a RAW CROP FILE sidecar after a shot was failed TIMED_OUT and halted. */
    FM_CardioXpp_stage(k, FM_CARDIO_REQUEST_NONE);
    XB.checked[k] = 0;
    XB.exec_cancel[k] = 0;
}

void FM_CardioProvider_returned(int k, int claimed)
{
#ifdef XPP_CARDIO_WORKER
    if (XB.request_at[k]) {
        unsigned int elapsed = (MS() | 1u) - XB.request_at[k];
        if (elapsed > FM_cardioStats.request_ms_max) FM_cardioStats.request_ms_max = elapsed;
        XB.request_at[k] = 0;
    }
#endif
    if (XB.quarantine[k]) XB.quarantine[k] = 0;
    if (claimed) {
        /* A request taken as lost answered after all: its token is ours again. */
        const int stage = XB.stage[k];
        if (stage & FM_CARDIO_REQUEST_LOST)
            FM_CardioXpp_unleak((stage & ~FM_CARDIO_REQUEST_LOST) == FM_CARDIO_REQUEST_OPEN ? XB.token[k] : Q.handle[k]);
        FM_CardioXpp_stage(k, FM_CARDIO_REQUEST_NONE);
    }
}

void FM_CardioProvider_released(int k)
{
    XB.session_pending[k] = 0;
    XB.session_cancel[k] = 0;
    XB.queued_at[k] = 0;
}

int FM_CardioProvider_parks(int k, struct FM_CardioJob *job, int status)
{
    FM_CardioXpp_mediaFinished(job, k, status);
    if (FM_CARDIO_SESSIONS_IN_JOB || k < 0 || Q.abandoned[k] || status || !Q.stream[k]) return 0;
    if (!Q.handle[k]) {
        if (Q.stream[k] == FM_CARDIO_WRITES) ++FM_cardioStats.checkpoints;
        return 0;
    }
    /* The request and its DMA have returned. Retain the callback identity and
     * validated token, but release the global queue. */
    XB.stage[k] = FM_CARDIO_REQUEST_NONE;
    Q.since[k] = 0;
    __sync_synchronize();
    (void)FM_CardioQueue_change(k, FM_CARDIO_BANK_PARK);
    return 1;
}

void FM_CardioProvider_abandoning(int k, struct FM_CardioJob *job)
{
    FM_CardioProvider_batch(job, 0);
#ifdef XPP_CARDIO_SESSIONS
    if (job->op == FM_CARDIO_STREAM_WRITE || job->op == FM_CARDIO_STREAM_READ) {
        const int session = k >= 0 ? k : FM_CardioXpp_sessionBank(job);
        if (session >= 0 && Q.stream[session]) {
            /* A void abandon cannot drop a close request when another client
             * owns the queue. The owner retries this latched cleanup. */
            __atomic_store_n(&XB.session_cancel[session], 1u, __ATOMIC_RELEASE);
            FM_CardioWorker_wake();
        }
    }
#else
    (void)k;
#endif
}

void FM_CardioProvider_recovered(int handle) { FM_CardioXpp_unleak(handle); }
void FM_CardioProvider_lostHandle(int handle) { FM_CardioXpp_leak(handle); }

unsigned int FM_CardioProvider_capabilities(void)
{
    return FM_CARDIO_SENSED_PRESENCE | FM_CARDIO_RANGE_READS | FM_CARDIO_RANGE_WRITES | FM_CARDIO_CLOSING_WRITES
#ifndef XPP_CARDIO_NO_LIST
        | FM_CARDIO_LISTING
#if defined(XPP_MEDIA_FIND_FIRST_DIRECTORY) || !defined(XPP_MEDIA_FIND_FIRST)
        | FM_CARDIO_FOLDER_LISTING
#endif
#endif
#ifdef XPP_MEDIA_FIND_FOLDER_FIRST
        | FM_CARDIO_LISTED_FOLDERS
#endif
#ifdef XPP_CARDIO_EXEC_GATE
        | FM_CARDIO_CHECKED_WRITES
#endif
#ifdef XPP_CARDIO_SESSIONS
        | FM_CARDIO_SEQUENTIAL_READS | FM_CARDIO_SEQUENTIAL_WRITES | FM_CARDIO_SEQUENTIAL_OFFSETS
#elif defined(XPP_CARDIO_READ_STREAM)
        | FM_CARDIO_SEQUENTIAL_READS
#endif
#ifdef XPP_CARDIO_DELETE
        | FM_CARDIO_DELETES
#endif
#ifdef XPP_CARDIO_READONLY
        | FM_CARDIO_READ_ONLY_ATTRIBUTE
#endif
#ifdef XPP_CARDIO_WATCHDOG
        | FM_CARDIO_WATCHDOG
#endif
        ;
}

/* These bodies have no selected log provider for lib/cardio. */
void FM_CardioProvider_logStarted(const struct FM_CardioJob *job) { (void)job; }
void FM_CardioProvider_logEnded(const struct FM_CardioJob *job, int status, unsigned int bytes)
{ (void)job; (void)status; (void)bytes; }
void FM_CardioProvider_logTurn(enum FM_CardioTurn turn, unsigned int value) { (void)turn; (void)value; }

void FM_CardioXpp_getStats(struct FM_CardioStats *out)
{
    if (out) *out = FM_cardioStats;
}
