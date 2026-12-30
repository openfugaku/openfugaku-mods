/* The operations and the steps of a file job: open, seek, transfer, close.
 * Each step is a callback of the request before it. */
#include "include/fm_cardio_provider.h"

#define Q FM_cardioQueue

/* ---- requests ----
 * Every request that takes a handle passes here. A handle reaches stock only
 * when it is valid and the one its bank's open reported: some stubs never
 * return from a bad one. */

int FM_CardioQueue_handleOk(int handle, int expect)
{
    if (handle != 0 && (unsigned int)handle < FM_CARDIO_HANDLE_LIMIT && handle == expect)
        return 1;
    FM_cardioBadHandles++;
    return 0;
}

/* 0: the caller sends its request, then leaves the gate. */
static int refusal(int k, int handle, int closes)
{
    if (!closes && FM_CardioProvider_canceled(k)) return FM_CARDIO_REFUSED_CANCELED;
    if (!FM_CardioQueue_sessionCurrent(k)) return FM_CARDIO_REFUSED_MEDIUM;
    if (!FM_CardioQueue_handleOk(handle, Q.handle[k])) return FM_CARDIO_REFUSED_HANDLE;
    if (!FM_CardioProvider_driveReady()) return FM_CARDIO_REFUSED_DRIVE;
    if (!FM_CardioProvider_enterGate()) return FM_CARDIO_REFUSED_CLOSING;
    return 0;
}

/* A step's request ends the step: its bank is handed back so that the callback
 * can claim it. Where the callback can run inside the request that happens
 * before it, with the transfer already marked. A start's bank is live. */
static int hand_back_before(int k, int transfer)
{
    const int step = Q.state[k] == FM_CARDIO_BANK_RUNNING;
    Q.transfer[k] = transfer;
    __sync_synchronize();
    if (step && FM_CARDIO_CALLS_BACK_INSIDE)
        FM_CardioQueue_unclaim(k);
    return step && !FM_CARDIO_CALLS_BACK_INSIDE;
}

int FM_CardioQueue_read(int k, FM_CardioValueCallback callback, int handle, int size, void *buffer)
{
    const int refused = refusal(k, handle, 0);
    if (refused) return refused;
    const int step = hand_back_before(k, 1);
    FM_CardioProvider_read(k, callback, handle, size, buffer);
    FM_CardioProvider_leaveGate();
    if (step) FM_CardioQueue_unclaim(k);
    return 0;
}

int FM_CardioQueue_write(int k, FM_CardioValueCallback callback, int handle, int size, const void *buffer)
{
    const int refused = refusal(k, handle, 0);
    if (refused) return refused;
    const int step = hand_back_before(k, 1);
    FM_CardioProvider_write(k, callback, handle, size, buffer);
    FM_CardioProvider_leaveGate();
    if (step) FM_CardioQueue_unclaim(k);
    return 0;
}

static int seek(int k, FM_CardioStatusCallback callback, int handle, unsigned int offset)
{
    const int refused = refusal(k, handle, 0);
    if (refused) return refused;
    const int step = hand_back_before(k, 0);
    FM_CardioProvider_seek(k, callback, handle, offset);
    FM_CardioProvider_leaveGate();
    if (step) FM_CardioQueue_unclaim(k);
    return 0;
}

int FM_CardioQueue_close(int k, FM_CardioStatusCallback callback, int handle, int size)
{
    const int refused = refusal(k, handle, 1);
    if (refused) return refused;
    const int step = hand_back_before(k, 0);
    FM_CardioProvider_close(k, callback, handle, size);
    FM_CardioProvider_leaveGate();
    if (step) FM_CardioQueue_unclaim(k);
    return 0;
}

void FM_CardioQueue_open(int k, FM_CardioValueCallback callback, const char *path, int mode)
{
    if (!FM_CardioProvider_enterGate()) {
        FM_CardioQueue_refuse(k, Q.job[k], FM_CARDIO_REFUSED_CLOSING);
        return;
    }
    const int step = hand_back_before(k, 0);
    FM_CardioProvider_open(k, callback, path, mode);
    FM_CardioProvider_leaveGate();
    if (step) FM_CardioQueue_unclaim(k);
}

static void open_file(int k, struct FM_CardioJob *job, FM_CardioValueCallback callback, int mode)
{
    char path[64];
    FM_CardioQueue_path(job, path, 0, 1);
    FM_CardioQueue_open(k, callback, path, mode);
}

static const FM_CardioStatusCallback *closed(int k, int writing)
{
    return writing ? &FM_cardioClosedWrite[k] : &FM_cardioClosedRead[k];
}

void FM_CardioQueue_refuse(int k, struct FM_CardioJob *job, int refused)
{
    if (refused == FM_CARDIO_REFUSED_CANCELED && Q.handle[k]) {
        const int writing = Q.stream[k] == FM_CARDIO_WRITES;
        job->status = FM_CARDIO_CANCELED;
        refused = FM_CardioQueue_close(k, *closed(k, writing), Q.handle[k],
                                       writing ? (int)job->offset : FM_CARDIO_CLOSE_PLAIN);
        if (!refused) return;
    }
    /* No close can be sent: the handle stays open in stock. */
    if (refused == FM_CARDIO_REFUSED_DRIVE) FM_CardioProvider_lostHandle(Q.handle[k]);
    Q.handle[k] = 0;
    FM_CardioQueue_finish(job, refused == FM_CARDIO_REFUSED_CANCELED ? FM_CARDIO_CANCELED :
                          refused == FM_CARDIO_REFUSED_MEDIUM ? FM_CARDIO_MEDIUM_CHANGED :
                          refused == FM_CARDIO_REFUSED_DRIVE ? FM_CARDIO_NO_DRIVE :
                          refused == FM_CARDIO_REFUSED_CLOSING ? FM_CARDIO_INTERRUPTED : FM_CARDIO_BAD_HANDLE);
}

/* A late callback of an old job that leaves a handle open: close it, whatever
 * became of the bank. A bank the watchdog already freed is reserved again, so
 * no new job takes it while the close is in flight; one a new job holds never
 * gets here, since that job claims the callback. The write handle of another
 * medium or storage session is not closed: the close can flush onto another SD
 * card. */
void FM_CardioQueue_closeLate(int k, int handle, int writing)
{
    const int state = Q.state[k];
    const int prefix = writing ? Q.prefix[k] : 0;
    int refused;
    FM_CardioQueue_returned(k);
    if (!handle || (writing && ((void)FM_CardioQueue_look(), FM_CardioQueue_writeRefusal(k))) ||
        (!writing && (!FM_CARDIO_CLOSES_LATE_READS || Q.stream[k] == FM_CARDIO_READS) &&
         (!FM_CardioQueue_look() || Q.mount[k] != Q.mount_epoch)) ||
        (state != FM_CARDIO_BANK_ORPHAN && !FM_CardioQueue_change(k, FM_CARDIO_BANK_RESERVE_LATE_CLOSE))) {
        FM_CardioQueue_drop(k);
        return;
    }
    Q.since[k] = 0;
    FM_CardioProvider_recovered(handle);
    Q.handle[k] = handle;
    refused = FM_CardioQueue_close(k, *closed(k, writing), handle,
                                   prefix < 0 ? FM_CARDIO_CLOSE_FAILED : prefix);
    Q.handle[k] = 0;
    if (refused) {
        if (refused == FM_CARDIO_REFUSED_DRIVE) FM_CardioProvider_lostHandle(handle);
        FM_CardioQueue_drop(k);
        return;
    }
    FM_cardioStale++;
}

/* ---- reading ---- */

/* An abandoned session, or one whose SD card went, says so. */
static int session_status(int k, int status)
{
    if (!FM_CardioQueue_sessionCurrent(k)) return FM_CARDIO_MEDIUM_CHANGED;
    return FM_CardioProvider_canceled(k) ? FM_CARDIO_CANCELED : status;
}

void FM_CardioStep_closedRead(int k, int status)
{
    struct FM_CardioJob *job = FM_CardioQueue_claim(k);
    if (!job) { FM_CardioQueue_drop(k); return; }
    status = session_status(k, status);
    Q.handle[k] = 0;
    if (job->op == FM_CARDIO_STREAM_READ) job->handle = 0;
    FM_CardioQueue_finish(job, job->status != 0 ? job->status : status);
}

static void close_read(int k, struct FM_CardioJob *job, int failed)
{
    const int refused = FM_CardioQueue_close(k, FM_cardioClosedRead[k], job->handle,
                                             failed ? FM_CARDIO_CLOSE_FAILED : FM_CARDIO_CLOSE_PLAIN);
    if (refused) FM_CardioQueue_refuse(k, job, refused);
}

void FM_CardioStep_readWhole(int k, int status, int bytes)
{
    struct FM_CardioJob *job = FM_CardioQueue_claim(k);
    if (!job) { FM_CardioQueue_closeLate(k, Q.handle[k], 0); return; }
    FM_CardioProvider_syncBuffer(job->buffer, job->size);
    bytes = FM_CardioReadLength(bytes, job->size - 1);
    job->length = bytes;
    job->buffer[bytes] = 0;
    job->status = status;
    close_read(k, job, status != 0);
}

void FM_CardioStep_readRange(int k, int status, int bytes)
{
    struct FM_CardioJob *job = FM_CardioQueue_claim(k);
    if (!job) { FM_CardioQueue_closeLate(k, Q.handle[k], 0); return; }
    FM_CardioProvider_syncBuffer(job->buffer, job->length);
    if (job->op == FM_CARDIO_STREAM_READ && !status && (bytes < 0 || bytes > job->length)) status = -2;
    bytes = FM_CardioReadLength(bytes, job->length);
    job->length = bytes;
    job->status = status;
    if (job->op == FM_CARDIO_STREAM_READ) {
        if (!FM_CardioQueue_sessionCurrent(k)) {
            job->handle = 0;
            FM_CardioQueue_finish(job, FM_CARDIO_MEDIUM_CHANGED);
            return;
        }
        if (job->lost) job->status = FM_CARDIO_TIMED_OUT;
        if (FM_CardioProvider_canceled(k)) job->status = FM_CARDIO_CANCELED;
        if (!job->status) {
            job->offset += (unsigned int)bytes;
            if (!job->size) { FM_CardioQueue_finish(job, 0); return; }
        }
    }
    close_read(k, job, status != 0);
}

void FM_CardioStep_soughtRead(int k, int status)
{
    struct FM_CardioJob *job = FM_CardioQueue_claim(k);
    int refused;
    if (!job) { FM_CardioQueue_closeLate(k, Q.handle[k], 0); return; }
    if (status != 0) {
        job->status = status;
        close_read(k, job, 1);
        return;
    }
    refused = FM_CardioQueue_read(k, FM_cardioReadRange[k], job->handle, job->length, job->buffer);
    if (refused) FM_CardioQueue_refuse(k, job, refused);
}

void FM_CardioStep_openedRead(int k, int status, int handle)
{
    struct FM_CardioJob *job = FM_CardioQueue_claim(k);
    int refused;
    if (!job) {
        if (status == 0) FM_CardioQueue_closeLate(k, handle, 0);
        else FM_CardioQueue_drop(k);
        return;
    }
    if (FM_CardioProvider_openRejected(k, job, status, 0)) return;
    if (status != 0) {
        FM_CardioQueue_finish(job, status);
        return;
    }
    if (!FM_CardioProvider_openedHandle(k, handle)) {
        FM_CardioQueue_refuse(k, job, FM_CARDIO_REFUSED_HANDLE);
        return;
    }
    job->handle = handle;
    Q.handle[k] = handle;
    refused = job->op == FM_CARDIO_READ_AT || (job->op == FM_CARDIO_STREAM_READ && job->offset) ?
        seek(k, FM_cardioSoughtRead[k], handle, job->offset) :
        job->op == FM_CARDIO_STREAM_READ ?
        FM_CardioQueue_read(k, FM_cardioReadRange[k], handle, job->length, job->buffer) :
        FM_CardioQueue_read(k, FM_cardioReadWhole[k], handle, job->size - 1, job->buffer);
    if (refused) FM_CardioQueue_refuse(k, job, refused);
}

/* A start: the bank, with the provider entered, or FM_CARDIO_REFUSED. */
static int start(struct FM_CardioJob *job, int op, FM_CardioMedium medium, const char *folder, const char *name)
{
    int k;
    if (!FM_CardioProvider_enter()) return FM_CARDIO_REFUSED;
    k = FM_CardioQueue_begin(job, op, medium, folder, name);
    if (k < 0) FM_CardioProvider_leave();
    return k;
}

static int started(void)
{
    FM_CardioProvider_leave();
    return FM_CARDIO_STARTED;
}

int FM_Cardio_read(struct FM_CardioJob *job, const char *folder, const char *name, char *buffer, int size)
{
    int k;
    if (size < 2 || !FM_CardioProvider_bufferOk(buffer, (unsigned int)size, 1) ||
        (k = start(job, FM_CARDIO_READ, 0, folder, name)) < 0)
        return FM_CARDIO_REFUSED;
    job->buffer = buffer;
    job->size = size;
    buffer[0] = 0;
    FM_CardioProvider_syncBuffer(buffer, size);
    open_file(k, job, FM_cardioOpenedRead[k], 0);
    return started();
}

static int read_range(struct FM_CardioJob *job, int op, const char *folder, const char *name,
                      char *buffer, int length, unsigned int offset, int final)
{
    int k;
    if (length <= 0 || (unsigned int)length > 0xffffffffu - offset ||
        !FM_CardioProvider_bufferOk(buffer, (unsigned int)length, 1) ||
        (k = start(job, op, 0, folder, name)) < 0)
        return FM_CARDIO_REFUSED;
    job->buffer = buffer;
    job->length = length;
    job->offset = offset;
    job->size = final;
    if (op == FM_CARDIO_STREAM_READ && FM_CARDIO_SESSIONS_IN_JOB) Q.prefix[k] = -1;
    FM_CardioProvider_syncBuffer(buffer, length);
    open_file(k, job, FM_cardioOpenedRead[k], 0);
    return started();
}

int FM_Cardio_readAt(struct FM_CardioJob *job, const char *folder, const char *name,
                     char *buffer, int length, unsigned int offset)
{
    return read_range(job, FM_CARDIO_READ_AT, folder, name, buffer, length, offset, 0);
}

int FM_Cardio_streamReadStart(struct FM_CardioJob *job, const char *folder, const char *name,
                              char *buffer, int length, unsigned int offset, int final)
{
    if (!FM_Cardio_supports(FM_CARDIO_SEQUENTIAL_READS)) return FM_CARDIO_UNSUPPORTED;
    if (!job || !buffer || length <= 0 || offset > 0x7fffffffu || (unsigned int)length > 0x7fffffffu - offset)
        return FM_CARDIO_REFUSED;
    return read_range(job, FM_CARDIO_STREAM_READ, folder, name, buffer, length, offset, final);
}

/* ---- writing ---- */

static int in_place(int op)
{
    return op == FM_CARDIO_WRITE_AT || op == FM_CARDIO_STREAM_WRITE;
}

/* What a write is putting in the file. */
enum { WRITES_NEW, WRITES_NEW_AGAIN, WRITES_PREVIOUS };

/* The SD card refused a write since this job last looked. */
static int was_refused(void)
{
    const unsigned int count = FM_CardioProvider_refusedWrites();
    const int refused = FM_CARDIO_HIDES_REFUSED_WRITES && count != Q.refused_writes;
    Q.refused_writes = count;
    return refused;
}

static int puts_back(void)
{
    return FM_CARDIO_HIDES_REFUSED_WRITES && Q.write_pass == WRITES_PREVIOUS;
}

/* After a refused write: the new text once more, then the previous text. A
 * refused sector never changed, so writing the previous text over the others
 * leaves the whole previous file. 0 when nothing is left to try. */
static int next_pass(const struct FM_CardioJob *job)
{
    if (job->op == FM_CARDIO_STREAM_WRITE) return 0;
    if (Q.write_pass == WRITES_NEW) Q.write_pass = WRITES_NEW_AGAIN;
    else if (Q.write_pass == WRITES_NEW_AGAIN && job->previous) Q.write_pass = WRITES_PREVIOUS;
    else return 0;
    return 1;
}

static int write_pass(int k, const struct FM_CardioJob *job)
{
    return puts_back() ?
        FM_CardioQueue_write(k, FM_cardioWrote[k], job->handle, job->previous_length, job->previous) :
        FM_CardioQueue_write(k, FM_cardioWrote[k], job->handle, job->length, job->buffer);
}

void FM_CardioStep_closedWrite(int k, int status)
{
    struct FM_CardioJob *job = FM_CardioQueue_claim(k);
    if (!job) { FM_CardioQueue_drop(k); return; }
    if (FM_CardioProvider_canceled(k)) status = FM_CARDIO_CANCELED;
    Q.handle[k] = 0;
    if (job->op == FM_CARDIO_STREAM_WRITE) job->handle = 0;
    if (FM_CardioQueue_refuseWrite(job)) return;
    /* The close writes the directory entry and the FAT. */
    if (was_refused() && !status && !job->status) {
        if (next_pass(job)) {
            job->open_mode = in_place(job->op) ? 2 : 1;
            open_file(k, job, FM_cardioOpenedWrite[k], job->open_mode);
            return;
        }
        status = FM_CARDIO_WRITE_FAILED;
    }
    if (puts_back()) status = FM_CARDIO_WRITE_FAILED;
    FM_CardioQueue_finish(job, job->status != 0 ? job->status : status);
}

static void close_write(int k, struct FM_CardioJob *job, int size)
{
    const int refused = FM_CardioQueue_close(k, FM_cardioClosedWrite[k], job->handle, size);
    if (refused) FM_CardioQueue_refuse(k, job, refused);
}

void FM_CardioStep_wrote(int k, int status, int bytes)
{
    struct FM_CardioJob *job = FM_CardioQueue_claim(k);
    if (!job) { FM_CardioQueue_closeLate(k, Q.handle[k], 1); return; }
    if (FM_CardioQueue_refuseWrite(job)) return;
    Q.written = bytes < 0 ? 0 : (unsigned int)bytes;
    if (was_refused() && !status) {
        if (next_pass(job)) {
            const int refused = seek(k, FM_cardioSoughtWrite[k], job->handle, job->offset);
            if (refused) FM_CardioQueue_refuse(k, job, refused);
            return;
        }
        status = FM_CARDIO_WRITE_FAILED;
    }
    if (puts_back()) {
        job->status = status ? status : FM_CARDIO_WRITE_FAILED;
        close_write(k, job, job->previous_length);
        return;
    }
    job->status = status != 0 ? status : (bytes == job->length ? 0 : -2);
    if (job->op == FM_CARDIO_STREAM_WRITE) {
        if (job->lost) job->status = FM_CARDIO_TIMED_OUT;
        if (FM_CardioProvider_canceled(k)) job->status = FM_CARDIO_CANCELED;
        if (!job->status) {
            job->offset += (unsigned int)bytes;
            Q.prefix[k] = (int)job->offset;
            if (!job->size) { FM_CardioQueue_finish(job, 0); return; }
        }
        /* Close at the last acknowledged byte and drop a short write's tail; a
         * new file without one is given up. A complete file needs no size where
         * its session is parked in the job. */
        close_write(k, job, job->offset && (job->status || !FM_CARDIO_SESSIONS_IN_JOB) ? (int)job->offset :
                    job->status ? FM_CARDIO_CLOSE_FAILED : FM_CARDIO_CLOSE_PLAIN);
        return;
    }
    if (job->status == 0 && job->closing) {
        job->closing(job);
        close_write(k, job, job->length);
    } else {
        close_write(k, job, status != 0 ? FM_CARDIO_CLOSE_FAILED : FM_CARDIO_CLOSE_PLAIN);
    }
}

void FM_CardioStep_soughtWrite(int k, int status)
{
    struct FM_CardioJob *job = FM_CardioQueue_claim(k);
    int refused;
    if (!job) { FM_CardioQueue_closeLate(k, Q.handle[k], 1); return; }
    if (FM_CardioQueue_refuseWrite(job)) return;
    if (status) {
        job->status = status;
        close_write(k, job, FM_CARDIO_CLOSE_FAILED);
        return;
    }
    refused = write_pass(k, job);
    if (refused) FM_CardioQueue_refuse(k, job, refused);
}

/* Set by a write into a file: an image without one does not link its steps. */
static int (*write_at_probe)(int k, int handle);

void FM_CardioStep_openedWrite(int k, int status, int handle)
{
    struct FM_CardioJob *job = FM_CardioQueue_claim(k);
    int refused;
    if (!job) {
        if (status == 0) FM_CardioQueue_closeLate(k, handle, 1);
        else FM_CardioQueue_drop(k);
        return;
    }
    if (FM_CardioProvider_openRejected(k, job, status, 1) || FM_CardioQueue_refuseWrite(job)) return;
    if (status == FM_CARDIO_MISSING && in_place(job->op) && job->offset == 0 && job->open_mode == 2) {
        /* Append mode keeps what the file holds and allows a later seek. It
         * cannot create a missing file; use write mode only in that case. */
        job->open_mode = 1;
        open_file(k, job, FM_cardioOpenedWrite[k], job->open_mode);
        return;
    }
    if (status != 0) {
        FM_CardioQueue_finish(job, status);
        return;
    }
    if (!FM_CardioProvider_openedHandle(k, handle)) {
        FM_CardioQueue_refuse(k, job, FM_CARDIO_REFUSED_HANDLE);
        return;
    }
    job->handle = handle;
    Q.handle[k] = handle;
    /* Stock's append-open of a file with no cluster records cluster 0 as its
     * tail, and the first write then links the new cluster through reserved
     * FAT entry 0, threading every such file onto one chain. Append mode
     * admits seeks only up to the entry's size, so a seek to offset 1 fails
     * exactly for an empty file. A write-mode file starts at offset 0; seeking
     * an empty one would record cluster 0 in its allocation list. */
    refused = in_place(job->op) && job->open_mode == 2 ? write_at_probe(k, handle) :
        write_pass(k, job);
    if (refused) FM_CardioQueue_refuse(k, job, refused);
}

static int probe_empty(int k, int handle)
{
    return seek(k, FM_cardioProbedWrite[k], handle, 1);
}

void FM_CardioStep_probedWrite(int k, int status)
{
    struct FM_CardioJob *job = FM_CardioQueue_claim(k);
    int refused;
    if (!job) { FM_CardioQueue_closeLate(k, Q.handle[k], 1); return; }
    if (FM_CardioQueue_refuseWrite(job)) return;
    if (status == 0) {
        refused = seek(k, FM_cardioSoughtWrite[k], job->handle, job->offset);
    } else if (job->offset != 0) {
        /* An empty file has no bytes before a nonzero offset to keep. */
        job->status = status;
        refused = FM_CardioQueue_close(k, FM_cardioClosedWrite[k], job->handle, FM_CARDIO_CLOSE_FAILED);
    } else {
        /* Nothing was written through the append handle, so closing it links
         * no cluster. Write mode then gives the file a fresh chain. */
        refused = FM_CardioQueue_close(k, FM_cardioReopensWrite[k], job->handle, FM_CARDIO_CLOSE_PLAIN);
    }
    if (refused) FM_CardioQueue_refuse(k, job, refused);
}

void FM_CardioStep_reopensWrite(int k, int status)
{
    struct FM_CardioJob *job = FM_CardioQueue_claim(k);
    if (!job) { FM_CardioQueue_drop(k); return; }
    Q.handle[k] = 0;
    if (FM_CardioQueue_refuseWrite(job)) return;
    if (status != 0) {
        FM_CardioQueue_finish(job, status);
        return;
    }
    job->open_mode = 1;
    open_file(k, job, FM_cardioOpenedWrite[k], job->open_mode);
}

/* The caller's `proceed`: 1 when it ended the job. */
static int stopped(struct FM_CardioJob *job)
{
    if (!job->proceed || job->proceed(job)) return 0;
    FM_CardioQueue_finish(job, FM_CARDIO_CANCELED);
    return 1;
}

/* One folder request; 0 when it was sent, else the job has ended. */
static int make_folder(int k, struct FM_CardioJob *job, const char *path)
{
    int refused;
    if (!FM_CardioProvider_enterGate()) {
        FM_CardioQueue_refuse(k, job, FM_CARDIO_REFUSED_CLOSING);
        return -1;
    }
    refused = FM_CardioProvider_makeFolder(k, path);
    FM_CardioProvider_leaveGate();
    if (refused) FM_CardioQueue_finish(job, 0xb);
    return refused;
}

void FM_CardioStep_folderMade(int k, int status)
{
    struct FM_CardioJob *job = FM_CardioQueue_claim(k);
    char path[64];
    if (!job) { FM_CardioQueue_drop(k); return; }
    if (FM_CardioQueue_refuseWrite(job)) return;
    if (status != 0) {                  /* never open for writing on a missing path */
        FM_CardioQueue_finish(job, status);
        return;
    }
    job->step += 1;
    while (job->step < FM_CardioFolderLevels(job->folder)) {
        if (FM_CardioQueue_refuseWrite(job) || stopped(job)) return;
        FM_CardioQueue_path(job, path, job->step + 1, 0);
        if (strlen(path) < 32) {
            if (make_folder(k, job, path) == 0)
                FM_CardioQueue_unclaim(k);
            return;
        }
        /* Too long for the request's name. This is the storage task, after
         * its last folder request returned: use the same operation directly. */
        if (FM_CardioProvider_makeFolderNow(path) != 0) {
            FM_CardioQueue_finish(job, 0xb);
            return;
        }
        ++job->step;
    }
    if (FM_CardioQueue_refuseWrite(job) || stopped(job)) return;
    open_file(k, job, FM_cardioOpenedWrite[k], job->open_mode);
}

/* The first request of a write: its folders, or the open. */
static void begin_write(int k, struct FM_CardioJob *job)
{
    char path[64];
    if (FM_CARDIO_OPEN_MAKES_FOLDERS || !job->folder[0]) {
        open_file(k, job, FM_cardioOpenedWrite[k], job->open_mode);
        return;
    }
    FM_CardioQueue_path(job, path, 1, 0);
    (void)make_folder(k, job, path);
}

int FM_Cardio_writeChecked(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder,
                           const char *name, char *buffer, int length, int (*proceed)(struct FM_CardioJob *),
                           void (*closing)(struct FM_CardioJob *))
{
    int k;
    if ((proceed && !FM_Cardio_supports(FM_CARDIO_CHECKED_WRITES)) ||
        (closing && !FM_Cardio_supports(FM_CARDIO_CLOSING_WRITES)))
        return FM_CARDIO_UNSUPPORTED;
    if (length <= 0 || !FM_CardioProvider_bufferOk(buffer, (unsigned int)length, 0) ||
        (k = start(job, FM_CARDIO_WRITE, medium, folder, name)) < 0)
        return FM_CARDIO_REFUSED;
    job->proceed = proceed;
    job->closing = closing;
    job->buffer = buffer;
    job->length = length;
    job->open_mode = 1;
    if (FM_CardioQueue_refuseWrite(job) || stopped(job)) return started();
    FM_CardioProvider_checkOpen(k, proceed != 0);
    FM_CardioProvider_syncBuffer(buffer, length);
    begin_write(k, job);
    return started();
}

int FM_Cardio_write(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                    char *buffer, int length)
{
    return FM_Cardio_writeChecked(job, medium, folder, name, buffer, length, 0, 0);
}

static int write_range(struct FM_CardioJob *job, int op, FM_CardioMedium medium, const char *folder,
                       const char *name, char *buffer, int length, unsigned int offset, int final,
                       const char *previous, int previous_length)
{
    int k;
    if (length <= 0 || (unsigned int)length > 0xffffffffu - offset ||
        !FM_CardioProvider_bufferOk(buffer, (unsigned int)length, 0) ||
        (k = start(job, op, medium, folder, name)) < 0)
        return FM_CARDIO_REFUSED;
    if (FM_CardioQueue_refuseWrite(job)) return started();
    if (op == FM_CARDIO_STREAM_WRITE) Q.prefix[k] = offset ? (int)offset : -1;
    job->buffer = buffer;
    job->length = length;
    job->offset = offset;
    job->size = final;
    job->previous = previous_length > 0 ? previous : 0;
    job->previous_length = previous_length;
    job->open_mode = 2;
    write_at_probe = probe_empty;
    FM_CardioProvider_syncBuffer(buffer, length);
    begin_write(k, job);
    return started();
}

int FM_Cardio_writeAt(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder,
                      const char *name, char *buffer, int length, unsigned int offset)
{
    if (offset && !FM_Cardio_supports(FM_CARDIO_RANGE_WRITES)) return FM_CARDIO_UNSUPPORTED;
    return write_range(job, FM_CARDIO_WRITE_AT, medium, folder, name, buffer, length, offset, 0, 0, 0);
}

int FM_Cardio_replace(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                      char *buffer, int length, const char *previous, int previous_length)
{
    if (FM_CARDIO_HIDES_REFUSED_WRITES && previous_length > 0 &&
        !FM_CardioProvider_bufferOk(previous, (unsigned int)previous_length, 0))
        return FM_CARDIO_REFUSED;
    return write_range(job, FM_CARDIO_WRITE_AT, medium, folder, name, buffer, length, 0, 0, previous, previous_length);
}

int FM_Cardio_streamStartAt(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder,
                            const char *name, char *buffer, int length, unsigned int offset, int final)
{
    if (!FM_Cardio_supports(offset ? FM_CARDIO_SEQUENTIAL_OFFSETS : FM_CARDIO_SEQUENTIAL_WRITES))
        return FM_CARDIO_UNSUPPORTED;
    if (!job || !buffer || length <= 0 || offset > 0x7fffffffu || (unsigned int)length > 0x7fffffffu - offset)
        return FM_CARDIO_REFUSED;
    return write_range(job, FM_CARDIO_STREAM_WRITE, medium, folder, name, buffer, length, offset, final, 0, 0);
}

int FM_Cardio_streamStart(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder,
                          const char *name, char *buffer, int length, int final)
{
    return FM_Cardio_streamStartAt(job, medium, folder, name, buffer, length, 0, final);
}

/* ---- sessions ---- */

int FM_Cardio_streamOpen(const struct FM_CardioJob *job)
{
    return job && FM_CardioProvider_streamOpen(job);
}

int FM_Cardio_sessionRetained(const struct FM_CardioJob *job)
{
    return job && FM_CardioProvider_sessionRetained(job);
}

static int next_chunk(struct FM_CardioJob *job, char *buffer, int length, int final, int op)
{
    if (!FM_Cardio_supports(op == FM_CARDIO_STREAM_READ ? FM_CARDIO_SEQUENTIAL_READS : FM_CARDIO_SEQUENTIAL_WRITES))
        return FM_CARDIO_UNSUPPORTED;
    if (!FM_Cardio_streamOpen(job) || job->op != op || !buffer || length <= 0 || job->offset > 0x7fffffffu ||
        (unsigned int)length > 0x7fffffffu - job->offset ||
        !FM_CardioProvider_bufferOk(buffer, (unsigned int)length, op == FM_CARDIO_STREAM_READ))
        return FM_CARDIO_REFUSED;
    return FM_CardioProvider_resume(job, buffer, length, final);
}

int FM_Cardio_streamWrite(struct FM_CardioJob *job, char *buffer, int length, int final)
{
    return next_chunk(job, buffer, length, final, FM_CARDIO_STREAM_WRITE);
}

int FM_Cardio_streamRead(struct FM_CardioJob *job, char *buffer, int length, int final)
{
    return next_chunk(job, buffer, length, final, FM_CARDIO_STREAM_READ);
}

int FM_Cardio_streamClose(struct FM_CardioJob *job)
{
    if (!FM_Cardio_streamOpen(job)) return FM_CARDIO_REFUSED;
    return FM_CardioProvider_resume(job, 0, 0, 1);
}

int FM_CardioStream_open(const struct FM_CardioJob *job)
{
    return job->state == FM_CARDIO_DONE && job->handle > 0 &&
        (job->op == FM_CARDIO_STREAM_WRITE || job->op == FM_CARDIO_STREAM_READ);
}

int FM_CardioStream_retained(const struct FM_CardioJob *job)
{
    return (job->op == FM_CARDIO_STREAM_WRITE || job->op == FM_CARDIO_STREAM_READ) &&
        (job->state == FM_CARDIO_BUSY || job->handle != 0);
}

/* Move the parked handle from the job to a bank again. Only a callback that is
 * not the last one moves it back, before it publishes DONE. */
int FM_CardioStream_resume(struct FM_CardioJob *job, char *buffer, int length, int final)
{
    const int handle = job->handle, writing = job->op == FM_CARDIO_STREAM_WRITE;
    const unsigned int offset = job->offset;
    const int k = FM_CardioQueue_beginResumed(job);
    int refused;
    if (k < 0) return FM_CARDIO_REFUSED;
    if (writing && FM_CardioQueue_refuseWrite(job)) return FM_CARDIO_STARTED;
    if (!FM_CardioQueue_sessionCurrent(k)) {
        FM_CardioQueue_finish(job, FM_CARDIO_MEDIUM_CHANGED);
        return FM_CARDIO_STARTED;
    }
    job->handle = Q.handle[k] = handle;
    job->offset = offset;
    job->size = final;
    job->length = length;
    job->buffer = buffer;
    Q.prefix[k] = writing && offset ? (int)offset : -1;
    FM_CardioProvider_syncBuffer(buffer, length);
    refused = !length ? FM_CardioQueue_close(k, *closed(k, writing), handle, FM_CARDIO_CLOSE_PLAIN) :
        writing ? FM_CardioQueue_write(k, FM_cardioWrote[k], handle, length, buffer) :
        FM_CardioQueue_read(k, FM_cardioReadRange[k], handle, length, buffer);
    if (refused) FM_CardioQueue_refuse(k, job, refused);
    return FM_CARDIO_STARTED;
}

void FM_Cardio_beginBatch(struct FM_CardioJob *job) { FM_CardioProvider_batch(job, 1); }
void FM_Cardio_endBatch(struct FM_CardioJob *job) { FM_CardioProvider_batch(job, 0); }

/* ---- folders and names ---- */

/* Entries macOS and stock keep for themselves (hidden, system, volume, "._*")
 * take no place in the caller's list and are not counted. */
int FM_CardioQueue_lists(const char *name, unsigned int attributes)
{
    return !(attributes & 0x0eu) && name[0] && name[0] != '.';
}

/* A timed listing's records are 24 bytes, others 20. */
void FM_CardioQueue_listed(struct FM_CardioJob *job, const char *name, unsigned int attributes,
                           unsigned int bytes, unsigned int written)
{
    const unsigned int size = job->size ? sizeof(struct FM_CardioTimedEntry) : sizeof(struct FM_CardioEntry);
    struct FM_CardioTimedEntry *record;
    if (!FM_CardioQueue_lists(name, attributes)) return;
    job->seen += 1;
    if (job->count >= job->capacity) return;
    record = (struct FM_CardioTimedEntry *)(void *)
        ((unsigned char *)(void *)job->entries + (unsigned int)job->count * size);
    (void)FM_CardioCopyName(record->entry.name, sizeof record->entry.name, name);
    record->entry.attributes = (unsigned char)attributes;
    record->entry.bytes = bytes;
    if (job->size) record->written = written;
    job->count += 1;
}

static int list(struct FM_CardioJob *job, const char *folder, const char *pattern,
                struct FM_CardioEntry *entries, int capacity, enum FM_CardioListing listing, int timed)
{
    int k;
    if (!FM_Cardio_supports(listing == FM_CARDIO_FOLDERS ? FM_CARDIO_FOLDER_LISTING : FM_CARDIO_LISTING))
        return FM_CARDIO_UNSUPPORTED;
    if (capacity <= 0 || !FM_CardioCopyName(job->pattern, sizeof job->pattern, pattern) ||
        (k = start(job, listing == FM_CARDIO_FOLDERS ? FM_CARDIO_LIST_FOLDERS : FM_CARDIO_LIST, 0, folder, 0)) < 0)
        return FM_CARDIO_REFUSED;
    job->entries = entries;
    job->capacity = capacity;
    job->size = timed;
    FM_CardioProvider_list(k, job, listing);
    return started();
}

int FM_Cardio_list(struct FM_CardioJob *job, const char *folder, const char *pattern,
                   struct FM_CardioEntry *entries, int capacity)
{
    return list(job, folder, pattern, entries, capacity, FM_CARDIO_FILES, 0);
}

int FM_Cardio_listAll(struct FM_CardioJob *job, const char *folder, const char *pattern,
                      struct FM_CardioEntry *entries, int capacity)
{
    return list(job, folder, pattern, entries, capacity, FM_CARDIO_FILES_AND_FOLDERS, 0);
}

int FM_Cardio_listAllTimed(struct FM_CardioJob *job, const char *folder, const char *pattern,
                           struct FM_CardioTimedEntry *entries, int capacity)
{
    return list(job, folder, pattern, (struct FM_CardioEntry *)(void *)entries, capacity,
                FM_CARDIO_FILES_AND_FOLDERS, 1);
}

int FM_Cardio_listFolders(struct FM_CardioJob *job, const char *folder,
                          struct FM_CardioEntry *entries, int capacity)
{
    return list(job, folder, "*", entries, capacity, FM_CARDIO_FOLDERS, 0);
}

/* One file in a folder: never a pattern, never a path. */
static int names_one_file(const char *folder, const char *name)
{
    if (!folder || !name || !name[0] || !strcmp(name, ".") || !strcmp(name, "..")) return 0;
    for (; *name; ++name)
        if (*name == '*' || *name == '?' || *name == '\\' || *name == '/' || *name == ':') return 0;
    for (; *folder; ++folder)
        if (*folder == '*' || *folder == '?' || *folder == '/' || *folder == ':') return 0;
    return 1;
}

void FM_CardioStep_answered(int k, int status)
{
    struct FM_CardioJob *job = FM_CardioQueue_claim(k);
    if (!job) { FM_CardioQueue_drop(k); return; }
    if (!status && FM_CardioQueue_changesMedium(job->op) && FM_CardioQueue_refuseWrite(job)) return;
    FM_CardioQueue_finish(job, status);
}

int FM_Cardio_delete(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name)
{
    char path[64];
    int k;
    if (!FM_Cardio_supports(FM_CARDIO_DELETES)) return FM_CARDIO_UNSUPPORTED;
    if (!names_one_file(folder, name) || (k = start(job, FM_CARDIO_DELETE, medium, folder, name)) < 0)
        return FM_CARDIO_REFUSED;
    if (FM_CardioQueue_refuseWrite(job)) return started();
    memset(path, 0, sizeof path);
    FM_CardioQueue_path(job, path, 0, 1);
    if (!FM_CardioProvider_enterGate()) {
        FM_CardioQueue_refuse(k, job, FM_CARDIO_REFUSED_CLOSING);
        return started();
    }
    FM_CardioProvider_delete(k, job, path);
    FM_CardioProvider_leaveGate();
    return started();
}

int FM_Cardio_setReadOnly(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                          int option)
{
    char path[64];
    int k;
    if (!FM_Cardio_supports(FM_CARDIO_READ_ONLY_ATTRIBUTE)) return FM_CARDIO_UNSUPPORTED;
    if (!names_one_file(folder, name) || option < 0 || option > 1 ||
        (k = start(job, FM_CARDIO_READ_ONLY, medium, folder, name)) < 0)
        return FM_CARDIO_REFUSED;
    if (FM_CardioQueue_refuseWrite(job)) return started();
    memset(path, 0, sizeof path);
    FM_CardioQueue_path(job, path, 0, 1);
    FM_CardioProvider_setReadOnly(k, job, path, option);
    return started();
}
