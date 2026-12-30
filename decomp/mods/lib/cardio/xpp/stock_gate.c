/* Whether stock's storage is busy, and whose work the media task runs. */
#include "include/fm_cardio_xpp_state.h"

#ifdef XPP_CARDIO_STOCK_GATE
/* Target switch (x100f-212): a job starts only while stock does no card I/O, the X70 1.10 pump's
 * stock gates (../exr2/stock-busy) found on this body (static, storage module = unit 3 at 0x950400):
 * - the per-open-file completion tokens (16 words, nonzero from an open request, before it is
 *   queued, until its close; the X70's completion_token_slots), so a photo being saved is never
 *   queued behind a mod request;
 * - the media task inside a request (its loop sets the word on receipt and clears it after the
 *   handler and callback return), and stock's own media-idle test: 2 s since the last request
 *   finished (the only stock caller, 0xc7a294, requires dispatch_elapsed_milliseconds >= 2000);
 * - requests the mediamsg task is holding back, and a pending format (StorageContext +0x18c).
 * Our own job holds a token too, so this is checked only here, before a job's first request. */
X70_SHARED volatile unsigned int FM_cardioStockWaits;
#ifndef XPP_CARDIO_BATCH
/* Targets without the qualified dequeue observer keep the existing timestamp
 * shortcut. Observed targets use request provenance, including foreign traffic
 * while no Cardio job is active, instead of guessing from equal timestamps. */
X70_SHARED static volatile unsigned int own_media_last;
X70_SHARED static volatile int own_media_valid;
#endif
#ifdef XPP_CARDIO_SETTLED_QUIET_MS
/* Target switch (xt20-211): the caller of FM_Cardio_stockSettled knows that stock's own chain of card
 * requests has ended (in PLAY: its entry job has shown the picture). A listing or read then starts after
 * this shorter quiet time. The other gates stay, and writes and deletes keep the full quiet time. */
static X70_SHARED volatile int stock_settled;
void FM_Cardio_stockSettled(int settled)
{
    stock_settled = settled != 0;
}
int FM_CardioXpp_settledOperation(int op)
{
    return READ(stock_settled) &&
           (op == FM_CARDIO_LIST || op == FM_CARDIO_READ || op == FM_CARDIO_READ_AT);
}
static unsigned int media_quiet_ms(int settled)
{
    return settled ? XPP_CARDIO_SETTLED_QUIET_MS : XPP_CARDIO_MEDIA_QUIET_MS;
}
#else
int FM_CardioXpp_settledOperation(int op) { (void)op; return 0; }
#define media_quiet_ms(settled) ((void)(settled), (unsigned int)XPP_CARDIO_MEDIA_QUIET_MS)
#endif
int FM_CardioXpp_stockGate(int skip_quiet, int strict_quiet, int settled)
{
    const volatile unsigned int *tokens = (const volatile unsigned int *)XPP_CARDIO_STOCK_TOKENS;
    const volatile unsigned char *context = (const volatile unsigned char *)READ(storage_context_slot);
    int i;
    for (i = 0; i < 16; i++)
#ifdef XPP_CARDIO_REQUEST_TIMEOUT_MS
        if (tokens[i] && !FM_CardioXpp_isLeaked((int)tokens[i])
            && !FM_CardioXpp_sessionOwnsToken((int)tokens[i]))
#else
        if (tokens[i])
#endif
            return 1;
    if (*(const volatile unsigned int *)XPP_CARDIO_MEDIA_BUSY ||
        *(const volatile unsigned int *)XPP_CARDIO_MEDIA_HELD)
        return 1;
    {
        unsigned int last = *(const volatile unsigned int *)XPP_CARDIO_MEDIA_LAST;
        /* A batch continues its own media work. */
#ifdef XPP_CARDIO_BATCH
        int own_quiet = 0;
        (void)strict_quiet;
#else
        int own_quiet = !strict_quiet && READ(own_media_valid) && last == READ(own_media_last);
#endif
        if (!skip_quiet && !own_quiet &&
            dispatch_elapsed_milliseconds((int)last) < (int)media_quiet_ms(settled))
            return 1;
    }
    if (context && context[0x18c] != 0)
        return 1;
    if (FM_CardioXpp_shotOrScan())
        return 1;
#ifdef XPP_CARDIO_REC_INIT_GATE
    if (FM_Cardio_recSettling())
        return 1;
#endif
    return 0;
}
int FM_Cardio_stockBusyBesides(const struct FM_CardioJob *job)
{
    /* Continuation belongs to the serialized scheduler, so another client does
     * not lose a proven own window. */
    (void)job;
    return FM_Cardio_stockBusy();
}
int FM_Cardio_stockBusy(void)
{
#ifdef XPP_CARDIO_BATCH
    unsigned int revision = FM_CardioXpp_foreignRevision();
    int busy = FM_CardioXpp_stockGate(FM_CardioXpp_continuing(revision, 0), 1, 0);
    return busy || revision != FM_CardioXpp_foreignRevision();
#else
    return FM_CardioXpp_stockGate(0, 0, 0);
#endif
}
#endif

#ifdef XPP_CARDIO_BATCH
X70_SHARED struct FM_CardioJob *volatile FM_cardio_batch_job;
/* The dequeue observer remains active between jobs and explicit batches.
 * A grant is valid only after one completely attributed successful operation
 * or the open of a file that is not there;
 * any foreign/unknown packet or media replacement invalidates it. */
static X70_SHARED unsigned int foreign_revision;
static X70_SHARED unsigned int owned_generation, owned_revision, owned_epoch, owned_media_tick;
static X70_SHARED struct FM_CardioJob *owned_job;
static X70_SHARED int owned_check_predecessor, owned_seen, owned_admission_proven;
static X70_SHARED unsigned int continuation_revision, continuation_epoch;
static X70_SHARED int continuation_valid;
/* A series admitted after the settled quiet time only, and the tick of stock's last request before it:
 * reads continue at once, everything else once stock has been quiet for the full time. */
static X70_SHARED int owned_settled, continuation_settled;
static X70_SHARED unsigned int owned_stock_tick, continuation_stock_tick;
static X70_SHARED unsigned int batch_transition;

int FM_CardioXpp_batchOperation(int op)
{
#ifdef XPP_CARDIO_SESSIONS
    if (op == FM_CARDIO_STREAM_WRITE || op == FM_CARDIO_STREAM_READ) return 1;
#endif
#ifdef XPP_CARDIO_SEEK_REQUEST
    if (op == FM_CARDIO_READ_AT || op == FM_CARDIO_WRITE_AT) return 1;
#endif
#ifdef XPP_CARDIO_OTA_BATCH
    if (op == FM_CARDIO_LIST) return 1;
#endif
#ifdef XPP_CARDIO_READONLY_REQUEST
    if (op == FM_CARDIO_READ_ONLY) return 1;
#endif
    return op == FM_CARDIO_READ || op == FM_CARDIO_WRITE || op == FM_CARDIO_DELETE;
}

static int batch_owns_request(int bank, int op, unsigned int code, unsigned int callback)
{
    unsigned long expected;
    int reading = op == FM_CARDIO_READ || op == FM_CARDIO_READ_AT;
    int writing = op == FM_CARDIO_WRITE || op == FM_CARDIO_WRITE_AT;
#ifdef XPP_CARDIO_SESSIONS
    reading |= op == FM_CARDIO_STREAM_READ;
    writing |= op == FM_CARDIO_STREAM_WRITE;
#endif
    if (!FM_CardioXpp_batchOperation(op)) return 0;
    switch (code) {
    case XPP_CARDIO_OPEN_REQUEST:
        if (callback == XPP_CARDIO_MEDIAMSG_OPEN_DONE)
            callback = *(const volatile unsigned int *)XPP_CARDIO_MEDIAMSG_CALLBACK;
        if (!reading && !writing) return 0;
        expected = reading ? (unsigned long)FM_cardioOpenedRead[bank] : (unsigned long)FM_cardioOpenedWrite[bank];
        break;
    case XPP_CARDIO_READ_REQUEST:
        if (!reading) return 0;
        expected = op == FM_CARDIO_READ ? (unsigned long)FM_cardioReadWhole[bank] : (unsigned long)FM_cardioReadRange[bank];
        break;
    case XPP_CARDIO_WRITE_REQUEST:
        if (!writing) return 0;
        expected = (unsigned long)FM_cardioWrote[bank];
        break;
#ifdef XPP_CARDIO_SEEK_REQUEST
    case XPP_CARDIO_SEEK_REQUEST:
        if (writing && op != FM_CARDIO_WRITE && callback == (unsigned int)(unsigned long)FM_cardioProbedWrite[bank])
            return 1;
        if (reading && op != FM_CARDIO_READ)
            expected = (unsigned long)FM_cardioSoughtRead[bank];
        else if (writing && op != FM_CARDIO_WRITE)
            expected = (unsigned long)FM_cardioSoughtWrite[bank];
        else
            return 0;
        break;
#endif
    case XPP_CARDIO_CLOSE_REQUEST:
    case XPP_CARDIO_CLOSE_SIZED_REQUEST:
        if (!reading && !writing) return 0;
#ifdef XPP_CARDIO_SEEK_REQUEST
        if (writing && op != FM_CARDIO_WRITE && callback == (unsigned int)(unsigned long)FM_cardioReopensWrite[bank])
            return 1;
#endif
        expected = reading ? (unsigned long)FM_cardioClosedRead[bank] : (unsigned long)FM_cardioClosedWrite[bank];
        break;
    case XPP_CARDIO_DELETE_REQUEST:
        return op == FM_CARDIO_DELETE && FM_CardioXpp_deleteCallback(bank, callback);
#ifdef XPP_CARDIO_READONLY_REQUEST
    case XPP_CARDIO_READONLY_REQUEST:
        if (op != FM_CARDIO_READ_ONLY) return 0;
        expected = (unsigned long)FM_cardioXppDeleted[bank];
        break;
#endif
#ifdef XPP_CARDIO_OTA_BATCH
    case XPP_MEDIA_FIND_FIRST:
    case XPP_MEDIA_FIND_NEXT:
#ifdef XPP_MEDIA_FIND_FOLDER_FIRST
    /* list_all's folder pass runs first, with the same callback. */
    case XPP_MEDIA_FIND_FOLDER_FIRST:
    case XPP_MEDIA_FIND_FOLDER_NEXT:
#endif
        if (op != FM_CARDIO_LIST) return 0;
        expected = (unsigned long)FM_cardioXppListed[bank];
        break;
#endif
    default:
        return 0;
    }
    return callback == (unsigned int)expected;
}

unsigned int FM_CardioXpp_foreignRevision(void)
{
    return __atomic_load_n(&foreign_revision, __ATOMIC_ACQUIRE);
}

static void media_foreign(void)
{
    __atomic_add_fetch(&foreign_revision, 1, __ATOMIC_RELEASE);
    __atomic_store_n(&continuation_valid, 0, __ATOMIC_RELEASE);
}

static int stock_quiet_since(unsigned int tick)
{
    return dispatch_elapsed_milliseconds((int)tick) >= XPP_CARDIO_MEDIA_QUIET_MS;
}

int FM_CardioXpp_continuing(unsigned int revision, int settled)
{
    return __atomic_load_n(&continuation_valid, __ATOMIC_ACQUIRE) &&
           revision == READ(continuation_revision) && Q.media_epoch == READ(continuation_epoch) &&
           (settled || !READ(continuation_settled) || stock_quiet_since(READ(continuation_stock_tick)));
}

/* Call after reserving the active job and assigning its new generation, before
 * issuing any request. Session resumes use the same admission snapshot and
 * helper as an ordinary start. */
void FM_CardioXpp_continuationStarted(struct FM_CardioJob *job, const struct FM_CardioAdmission *seen)
{
    __atomic_store_n(&continuation_valid, 0, __ATOMIC_RELEASE);
    owned_job = job;
    owned_generation = job->generation;
    owned_revision = seen->revision;
    owned_epoch = seen->epoch;
    owned_media_tick = seen->tick;
    owned_check_predecessor = !seen->continuing;
    owned_seen = 0;
    /* A boot-specific quiet bypass may still admit a job, but cannot prove
     * that a predecessor predates the quiet window. Do not grant from it. */
    owned_admission_proven = seen->continuing ||
        dispatch_elapsed_milliseconds((int)seen->tick) >= (int)media_quiet_ms(seen->settled);
    owned_stock_tick = seen->continuing ? READ(continuation_stock_tick) : seen->tick;
    owned_settled = (!seen->continuing || READ(continuation_settled)) && !stock_quiet_since(owned_stock_tick);
}

/* Stock's answer to the open of a file that is not there (6, as a listing's
 * end). The request is answered and nothing is open: the operation is as
 * complete as a successful one. Other errors leave the card's state unknown. */
static int media_absent(const struct FM_CardioJob *job, int status)
{
    return status == 6 && !job->handle &&
           (job->op == FM_CARDIO_READ || job->op == FM_CARDIO_READ_AT);
}

void FM_CardioXpp_mediaFinished(const struct FM_CardioJob *job, int bank, int status)
{
    if (READ(owned_job) != job || READ(owned_generation) != job->generation) return;
    if (bank < 0 || (status != 0 && !media_absent(job, status)) || job->lost || Q.abandoned[bank] ||
        !READ(owned_admission_proven) || !__atomic_load_n(&owned_seen, __ATOMIC_ACQUIRE) ||
        READ(owned_check_predecessor) || READ(owned_epoch) != Q.media_epoch ||
        READ(owned_revision) != FM_CardioXpp_foreignRevision()) return;
    continuation_revision = READ(owned_revision);
    continuation_epoch = READ(owned_epoch);
    continuation_settled = READ(owned_settled);
    continuation_stock_tick = READ(owned_stock_tick);
    /* The native handler can stamp MEDIA_LAST after our callback and even
     * after this completion. Its observed ownership, not that store's timing,
     * proves the grant. Busy/held/token gates still apply to every admission. */
    __atomic_store_n(&continuation_valid, 1, __ATOMIC_RELEASE);
}

void FM_CardioXpp_noteMediaMessage(unsigned int queue, const unsigned int *packet)
{
    struct FM_CardioJob *job;
    int bank;
    if (queue != *(const volatile unsigned char *)XPP_CARDIO_MEDIA_QUEUE) return;
    job = __atomic_load_n(&FM_cardioActive, __ATOMIC_ACQUIRE);
    bank = job ? FM_CardioQueue_bank(job) : -1;
    if (!packet || bank < 0 || Q.abandoned[bank] || READ(owned_job) != job ||
        READ(owned_generation) != job->generation || packet[1] < sizeof(unsigned int) ||
        !batch_owns_request(bank, job->op, packet[0] & 0xffff, packet[2])) {
        media_foreign();
        return;
    }
    if (__atomic_exchange_n(&owned_check_predecessor, 0, __ATOMIC_ACQ_REL)) {
        /* A packet can have left the queue before monitoring began but not
         * yet have set media_busy. Its completion must precede this dequeue.
         * The admission sampled a timestamp older than its quiet time. */
        if (*(const volatile unsigned int *)XPP_CARDIO_MEDIA_LAST != READ(owned_media_tick))
            media_foreign();
    }
    __atomic_store_n(&owned_seen, 1, __ATOMIC_RELEASE);
}

static void begin_batch(struct FM_CardioJob *job)
{
    if (READ(FM_cardio_batch_job) || !__sync_bool_compare_and_swap(&batch_transition, 0, 1))
        return;
    if (!READ(FM_cardio_batch_job)) {
        __atomic_store_n(&FM_cardio_batch_job, job, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&batch_transition, 0, __ATOMIC_RELEASE);
}

/* The dequeue observer lets successful attributed jobs share continuation
 * across all clients, including clients that do not mark a batch. Foreign or
 * unknown traffic, failures, lost requests and replacement media restore the
 * ordinary quiet gate. Token, busy, held and format gates always apply. */
void FM_CardioProvider_batch(struct FM_CardioJob *job, int begins)
{
    if (begins) begin_batch(job);
    else (void)__sync_bool_compare_and_swap(&FM_cardio_batch_job, job, 0);
}
#else
void FM_CardioProvider_batch(struct FM_CardioJob *job, int begins) { (void)job; (void)begins; }
unsigned int FM_CardioXpp_foreignRevision(void) { return 0; }
int FM_CardioXpp_continuing(unsigned int revision, int settled) { (void)revision; (void)settled; return 0; }
void FM_CardioXpp_continuationStarted(struct FM_CardioJob *job, const struct FM_CardioAdmission *seen)
{ (void)job; (void)seen; }
void FM_CardioXpp_mediaFinished(const struct FM_CardioJob *job, int bank, int status)
{
#ifdef XPP_CARDIO_STOCK_GATE
    own_media_last = *(const volatile unsigned int *)XPP_CARDIO_MEDIA_LAST;
    own_media_valid = status == 0 && !job->lost && bank >= 0 && !Q.abandoned[bank];
#else
    (void)job; (void)bank; (void)status;
#endif
}
#endif
#ifndef XPP_CARDIO_STOCK_GATE
int FM_CardioXpp_stockGate(int skip_quiet, int strict_quiet, int settled)
{ (void)skip_quiet; (void)strict_quiet; (void)settled; return 0; }
int FM_CardioXpp_settledOperation(int op) { (void)op; return 0; }
#endif
