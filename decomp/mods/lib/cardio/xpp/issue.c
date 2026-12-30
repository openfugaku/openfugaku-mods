/* Opens, deletes and protect requests: issued at once, or queued for the worker that owns every native
 * request (XPP_CARDIO_WORKER). */
#include "include/fm_cardio_xpp_state.h"

int storage_open_file_async(FM_CardioValueCallback callback, const char *path, int mode);
#ifdef XPP_CARDIO_DELETE
/* Unit 5 stub, beyond a BL's reach of the mod region on some layouts: a long call. X100F 2.12 0xcc9260: the
 * stub the playback DPOF code calls to remove A:\MISC\AUTPRINT.MRK. It calls the drive's storage export
 * +0x90, whose builder clears the cancellation byte (device + 0x18a), copies the path into a 56-byte payload
 * {callback, path} and posts media request 0x1371 (the X-T20's 0x1374). Its handler answers 0xb when
 * canceled, else the operation's status (0 done). With the SD card not ready the builder calls back at once
 * with the media status. */
FAR void storage_request_delete_path(FM_CardioStatusCallback callback, const char *path);
#endif
#ifdef XPP_CARDIO_READONLY
/* Stock's protect request (the target names the drive export and its media request), the one stock's playback
 * protect uses. Option 0 clears and 1 sets the directory entry's FAT read-only bit; the callback carries
 * stock's status. */
int storage_request_readonly_path(FM_CardioStatusCallback callback, const char *path, int option);
#endif
#ifdef XPP_CARDIO_ASYNC_OPEN
#define OPEN_FILE FM_CardioXpp_open
#else
#define OPEN_FILE storage_open_file_async
#endif

/* Every open: the bank's request is now the open. The export returns the handle its builder
 * allocated (X100F 0x9637f4 with wait 0), kept for the timeout. */
static void open_now(int k, FM_CardioValueCallback callback, const char *path, int mode)
{
    int token;
    unsigned int start;
#ifdef XPP_CARDIO_WORKER
    /* A queued write belongs to the medium it was issued for. Check that
     * again at execution, before stock can create or truncate a file. */
    if (mode != 0 && (!FM_CardioQueue_look() || FM_CardioQueue_writeRefusal(k))) {
        XB.issuing[k] = 0;
        ISSUE callback(FM_CARDIO_WRITES_REFUSED, 0);
        return;
    }
#endif
    FM_CardioXpp_stage(k, FM_CARDIO_REQUEST_OPEN);
    if (!FM_CardioXpp_driveMounted()) {
        FM_CardioQueue_refuse(k, Q.job[k], FM_CARDIO_REFUSED_DRIVE);
        return;
    }
#ifdef XPP_CARDIO_CLOSE_HOLD
    if (mode != 0 && FM_CardioXpp_closing()) {      /* stock is about to unmount it (close-hold) */
        FM_CardioQueue_refuse(k, Q.job[k], FM_CARDIO_REFUSED_DRIVE);
        return;
    }
#endif
    ++FM_cardioStats.opens;
    start = FM_CardioXpp_issuing(k, FM_CARDIO_REQUEST_OPEN);
#ifdef XPP_CARDIO_REQUEST_TIMEOUT_MS
    XB.token[k] = 0;
    XB.issuing[k] = 1;
    __sync_synchronize();
    token = (ISSUE OPEN_FILE(callback, path, mode));
    XB.token[k] = token;
    /* A builder can wait before it submits. Its response budget starts when
     * issue returns, rather than including time protected by ISSUING. */
    XB.quiet[k] = MS() | 1;
    __sync_synchronize();
    XB.issuing[k] = 0;
#else
    token = (ISSUE OPEN_FILE(callback, path, mode));
    (void)token;
#endif
    FM_CardioXpp_issued(start);
}

#ifdef XPP_CARDIO_WORKER
X70_SHARED static struct {
    volatile int ready;
    FM_CardioValueCallback callback;
    int mode;
    char path[48];
} pending_open[FM_CARDIO_BANKS];
#endif

void FM_CardioProvider_open(int k, FM_CardioValueCallback callback, const char *path, int mode)
{
#ifdef XPP_CARDIO_WORKER
    if (!FM_CardioWorker_owner()) {
        /* A bank cannot be reused while this queued or native issue owns it. */
        if (!__sync_bool_compare_and_swap(&pending_open[k].ready, 0, -1)) {
            ISSUE callback(8, 0);
            return;
        }
        FM_CardioXpp_stage(k, FM_CARDIO_REQUEST_OPEN);
        XB.issuing[k] = 1;
        XB.token[k] = 0;
        pending_open[k].callback = callback;
        pending_open[k].mode = mode;
        FM_CardioCopyName(pending_open[k].path, sizeof pending_open[k].path, path);
        __sync_synchronize();
        pending_open[k].ready = 1;
        FM_CardioWorker_wake();
        return;
    }
#endif
    open_now(k, callback, path, mode);
}

#ifdef XPP_CARDIO_WORKER
#ifdef XPP_CARDIO_READONLY
/* Stock's protect request, issued from the worker task like delete. One file per
 * request; option 1 sets the directory entry's FAT read-only bit, 0 clears it. */
X70_SHARED static struct {
    volatile int ready;
    FM_CardioStatusCallback callback;
    int option;
} pending_read_only[FM_CARDIO_BANKS];
/* The stock drive parser and request builder read this bounded path. */
X70_SHARED char FM_cardio_readonly_paths[FM_CARDIO_BANKS][48];

static void issue_read_only(int k, FM_CardioStatusCallback callback)
{
    int status = 0;
    int claimed = FM_CardioQueue_change(k, FM_CARDIO_BANK_CLAIM);
    if (!claimed || Q.abandoned[k]) status = FM_CARDIO_CANCELED;
    else if (!FM_CardioQueue_look() || FM_CardioQueue_writeRefusal(k)) status = FM_CARDIO_WRITES_REFUSED;
    else if (!FM_CardioProvider_driveReady()) status = FM_CARDIO_NO_DRIVE;
    if (status)
        ISSUE callback(status);
    else {
        FM_CardioXpp_stage(k, FM_CARDIO_REQUEST_READONLY);
        ISSUE storage_request_readonly_path(callback, FM_cardio_readonly_paths[k],
                                            pending_read_only[k].option);
    }
    XB.quiet[k] = MS() | 1;
    XB.issuing[k] = 0;
    if (claimed) FM_CardioQueue_unclaim(k);
}

void FM_CardioProvider_setReadOnly(int bank, struct FM_CardioJob *job, const char *path, int option)
{
    (void)job;
    strcpy(FM_cardio_readonly_paths[bank], path);
    pending_read_only[bank].option = option;
    pending_read_only[bank].callback = FM_cardioXppDeleted[bank];
    __sync_synchronize();
    pending_read_only[bank].ready = 1;
    FM_CardioWorker_wake();
}
#endif
#ifdef XPP_CARDIO_DELETE
X70_SHARED static struct {
    volatile int ready;
    FM_CardioStatusCallback volatile callback;
} pending_delete[FM_CARDIO_BANKS];
#ifdef XPP_CARDIO_BATCH
int FM_CardioXpp_deleteCallback(int bank, unsigned int callback)
{
    return XB.stage[bank] == FM_CARDIO_REQUEST_DELETE &&
           callback == (unsigned int)(unsigned long)READ(pending_delete[bank].callback);
}
#endif
/* The stock drive parser and delete builder read this bounded path. */
X70_SHARED char FM_cardio_delete_paths[FM_CARDIO_BANKS][48];

void FM_CardioProvider_delete(int bank, struct FM_CardioJob *job, const char *path)
{
    (void)job;
    FM_CardioXpp_stage(bank, FM_CARDIO_REQUEST_DELETE);
    strcpy(FM_cardio_delete_paths[bank], path);
    pending_delete[bank].callback = FM_cardioXppDeleted[bank];
    __sync_synchronize();
    pending_delete[bank].ready = 1;
    FM_CardioWorker_wake();
}

static void issue_delete(int bank, FM_CardioStatusCallback callback)
{
    int status = 0;
    int claimed = FM_CardioQueue_change(bank, FM_CARDIO_BANK_CLAIM);
    if (!claimed || Q.abandoned[bank]) status = FM_CARDIO_CANCELED;
    else if (!FM_CardioQueue_look() || FM_CardioQueue_writeRefusal(bank)) status = FM_CARDIO_WRITES_REFUSED;
    else if (!FM_CardioProvider_driveReady()) status = FM_CARDIO_NO_DRIVE;
    if (status)
        ISSUE callback(status);
    else
        ISSUE storage_request_delete_path(callback, FM_cardio_delete_paths[bank]);
    XB.quiet[bank] = MS() | 1;
    XB.issuing[bank] = 0;
    if (claimed) FM_CardioQueue_unclaim(bank);
}

/* The receiver still sees the original callback for this native request.
 * Keep callback identities after the worker has submitted the request. */
int FM_CardioXpp_deleteExecuting(const void *callback)
{
    int bank, state;
    if (!callback) return 1;
    for (bank = 0; bank < FM_CARDIO_BANKS; ++bank) {
        if ((const void *)READ(pending_delete[bank].callback) != callback) continue;
        state = Q.state[bank];
        if (XB.stage[bank] != FM_CARDIO_REQUEST_DELETE || !FM_CardioBankOwnsJob(state))
            return 0;
        if (!READ(pending_delete[bank].ready) && !Q.abandoned[bank] &&
            !FM_CardioQueue_writeRefusal(bank) && FM_CardioProvider_present())
            return 1;
        return 0;
    }
    return 1;
}

#endif

#ifndef XPP_CARDIO_NO_LIST
X70_SHARED static struct {
    volatile int ready;
    int bank;
    unsigned int code, size;
    const void *payload;
} pending_find;

int FM_CardioXpp_queueFind(unsigned int code, const void *payload, unsigned int size)
{
    if (!__sync_bool_compare_and_swap(&pending_find.ready, 0, -1)) return -16;
    pending_find.code = code;
    pending_find.size = size;
    pending_find.payload = payload;
    pending_find.bank = FM_CardioQueue_bank(FM_cardioActive);
    if (pending_find.bank < 0) {
        pending_find.ready = 0;
        return -16;
    }
    XB.issuing[pending_find.bank] = 1;
    __sync_synchronize();
    pending_find.ready = 1;
    FM_CardioWorker_wake();
    return 0;
}
#endif

int FM_CardioXpp_queued(void)
{
    int k;
    for (k = 0; k < FM_CARDIO_BANKS; k++) {
#ifdef XPP_CARDIO_DELETE
        if (READ(pending_delete[k].ready)) return 1;
#endif
#ifdef XPP_CARDIO_READONLY
        if (READ(pending_read_only[k].ready)) return 1;
#endif
        if (READ(pending_open[k].ready) == 1) return 1;
        if (XB.session_pending[k]) return 1;
    }
    if (FM_CardioXpp_recordedWaiting()) return 1;
#ifndef XPP_CARDIO_NO_LIST
    if (READ(pending_find.ready) == 1) return 1;
#endif
    return 0;
}

void FM_CardioWorker_drain(void)
{
    int k;
    if (!FM_CardioWorker_owner()) return;
    if (FM_CardioXpp_shotHoldsIssue()) return;
#ifdef XPP_CARDIO_DELETE
    for (k = 0; k < FM_CARDIO_BANKS; k++) {
        if (!READ(pending_delete[k].ready)) continue;
        __sync_synchronize();
        pending_delete[k].ready = 0;
        issue_delete(k, READ(pending_delete[k].callback));
    }
#endif
#ifdef XPP_CARDIO_READONLY
    for (k = 0; k < FM_CARDIO_BANKS; k++) {
        if (!READ(pending_read_only[k].ready)) continue;
        __sync_synchronize();
        pending_read_only[k].ready = 0;
        issue_read_only(k, READ(pending_read_only[k].callback));
    }
#endif
    for (k = 0; k < FM_CARDIO_BANKS; k++) {
        if (READ(pending_open[k].ready) != 1) continue;
        pending_open[k].ready = 0;
        __sync_synchronize();
        if (!FM_CardioQueue_change(k, FM_CARDIO_BANK_CLAIM)) {
            XB.issuing[k] = 0;
            ISSUE pending_open[k].callback(8, 0);
        } else {
            open_now(k, pending_open[k].callback,
                              pending_open[k].path, pending_open[k].mode);
            FM_CardioQueue_unclaim(k);
        }
    }
#ifndef XPP_CARDIO_NO_LIST
    if (READ(pending_find.ready) == 1) {
        __sync_synchronize();
        const void *payload = pending_find.payload;
        unsigned int code = pending_find.code, size = pending_find.size;
        int bank = pending_find.bank;
        pending_find.ready = 0;
        __sync_synchronize();
        if (Q.state[bank] == FM_CARDIO_BANK_ORPHAN || FM_CardioXpp_sendFind(code, payload, size) != 0) {
            FM_CardioStatusCallback callback = *(const FM_CardioStatusCallback *)payload;
            ISSUE callback(8);
        }
        XB.issuing[bank] = 0;
    }
#endif
    FM_CardioXpp_runRecorded();
    FM_CardioXpp_sessionDrain();
    FM_CardioQueue_watch();
}

/* A bounded revisit observes native busy/held state while a request is
 * outstanding. Idle workers have no periodic timer. Callbacks always wake
 * immediately; the revisit also releases a step held by a capture gate. */
unsigned int FM_CardioWorker_next_wake_ms(void)
{
    unsigned int now = MS() | 1u;
    unsigned int next = 0;
    if (FM_CardioXpp_queued()) return 100u;
    for (int k = 0; k < FM_CARDIO_BANKS; ++k) {
        int state = Q.state[k];
        unsigned int delay, age;
        if (state == FM_CARDIO_BANK_LIVE) return 100u;
        if (state != FM_CARDIO_BANK_ORPHAN || ISSUING(k)) continue;
        age = now - Q.since[k];
        if (FM_cardioHold == k + 1 && !FM_CardioProvider_holdsTransfer(k))
            delay = age < FM_CARDIO_HOLD_TIMEOUT_MS ? FM_CARDIO_HOLD_TIMEOUT_MS - age : 1u;
        else if (!(XB.stage[k] & FM_CARDIO_REQUEST_LOST) && !Q.transfer[k] &&
                 !Q.prefix[k] && !XB.listing[k]
#ifdef XPP_CARDIO_DELETE
                 && XB.stage[k] != FM_CARDIO_REQUEST_DELETE
#endif
                 )
            delay = age < FM_CARDIO_ORPHAN_TIMEOUT_MS ? FM_CARDIO_ORPHAN_TIMEOUT_MS - age : 100u;
        else continue; /* Only a callback can release this native owner. */
        if (!next || delay < next) next = delay;
    }
    return next;
}

int FM_CardioWorker_idle(void)
{
    int k;
    if (FM_cardioActive || FM_cardioHold || FM_CardioXpp_queued()) return 0;
    for (k = 0; k < FM_CARDIO_BANKS; k++)
        if (Q.state[k] != FM_CARDIO_BANK_FREE) return 0;
    return 1;
}
#elif defined(XPP_CARDIO_DELETE)
void FM_CardioProvider_delete(int bank, struct FM_CardioJob *job, const char *path)
{
    int status = storage_media_ready(0);
    if (status) { FM_CardioQueue_finish(job, status); return; }
    /* The stub spins `b .` (0xcc9280 / 0xcc92bc) on an unregistered drive letter. */
    if (!FM_CardioProvider_driveReady()) { FM_CardioQueue_finish(job, FM_CARDIO_NO_DRIVE); return; }
    ISSUE storage_request_delete_path(FM_cardioXppDeleted[bank], path);
}
#endif
#ifndef XPP_CARDIO_DELETE
void FM_CardioProvider_delete(int bank, struct FM_CardioJob *job, const char *path)
{ (void)bank; (void)path; FM_CardioQueue_finish(job, FM_CARDIO_UNSUPPORTED); }
#endif
#if !defined(XPP_CARDIO_WORKER) || !defined(XPP_CARDIO_DELETE)
int FM_CardioXpp_deleteCallback(int bank, unsigned int callback) { (void)bank; (void)callback; return 0; }
#endif
#ifndef XPP_CARDIO_READONLY
void FM_CardioProvider_setReadOnly(int bank, struct FM_CardioJob *job, const char *path, int option)
{ (void)bank; (void)path; (void)option; FM_CardioQueue_finish(job, FM_CARDIO_UNSUPPORTED); }
#endif
