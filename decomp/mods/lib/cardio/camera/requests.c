/* Stock's asynchronous file requests by their names in the X70 firmware. Their
 * callbacks run on the storage task and take the job's next step there. Each
 * counts as outstanding (x70_lifetime.h) from its issue until its step, and any
 * request the step makes, is done. The X-Processor 5 part answers the same
 * names over a worker thread (../xp5/arch/aarch64/storage.c). */
#include "../include/fm_cardio_provider.h"
#include "x70mod.h"
#include "x70_lifetime.h"
#include "fm_log.h"

int storage_open_file_async(FM_CardioValueCallback callback, const char *path, int mode);
int storage_read_async_wrapper(FM_CardioValueCallback callback, int handle, int size, void *buffer);
int storage_write_file_async(FM_CardioValueCallback callback, int handle, int size, const void *buffer);
int storage_entry_async(FM_CardioStatusCallback callback, int handle, int size, int timestamp);
int storage_submit_handle(FM_CardioStatusCallback callback, int handle);
void storage_seek_async(FM_CardioStatusCallback callback, void *handle, unsigned int low, int high, int origin);
int storage_current_drive_wrapper(void);
int dispatch_elapsed_milliseconds(int start_ticks);

FM_CARDIO_QUEUE_DEFINE(X70_SHARED);

#define FM_CARDIO_DELIVER(bank, step, a, b) do { step(bank, a, b); x70_callback_returned(); } while (0)
#include "../include/fm_cardio_callbacks.h"
FM_CARDIO_FILE_CALLBACKS(FM_CardioStep_readWhole, FM_CardioStep_readRange, FM_CardioStep_wrote);

unsigned int FM_CardioProvider_milliseconds(void)
{
    return (unsigned int)dispatch_elapsed_milliseconds(0);
}

char FM_CardioProvider_drive(void)
{
    return (char)storage_current_drive_wrapper();
}

void FM_CardioProvider_open(int bank, FM_CardioValueCallback callback, const char *path, int mode)
{
    (void)bank;
    x70_callback_issued();
    (void)storage_open_file_async(callback, path, mode);
}

void FM_CardioProvider_read(int bank, FM_CardioValueCallback callback, int handle, int size, void *buffer)
{
    (void)bank;
    x70_callback_issued();
    (void)storage_read_async_wrapper(callback, handle, size, buffer);
}

void FM_CardioProvider_write(int bank, FM_CardioValueCallback callback, int handle, int size, const void *buffer)
{
    (void)bank;
    x70_callback_issued();
    (void)storage_write_file_async(callback, handle, size, buffer);
}

void FM_CardioProvider_seek(int bank, FM_CardioStatusCallback callback, int handle, unsigned int offset)
{
    (void)bank;
    x70_callback_issued();
    storage_seek_async(callback, (void *)(unsigned long)handle, offset, 0, 0);
}

/* After a failed request stock's own path flushes the handle instead. */
void FM_CardioProvider_close(int bank, FM_CardioStatusCallback callback, int handle, int size)
{
    (void)bank;
    x70_callback_issued();
    if (size == FM_CARDIO_CLOSE_FAILED)
        (void)storage_submit_handle(callback, handle);
    else
        (void)storage_entry_async(callback, handle, size, 0);
}

void FM_CardioProvider_setReadOnly(int bank, struct FM_CardioJob *job, const char *path, int option)
{
    (void)bank; (void)path; (void)option;
    FM_CardioQueue_finish(job, FM_CARDIO_UNSUPPORTED);
}

/* ---- the log ---- */

X70_SHARED static unsigned int invocation;

static unsigned int log_event(int op, int end)
{
    unsigned int event = op == FM_CARDIO_READ || op == FM_CARDIO_STREAM_READ ? FileRead_Begin :
        op == FM_CARDIO_WRITE || op == FM_CARDIO_WRITE_AT || op == FM_CARDIO_STREAM_WRITE ? FileWrite_Begin :
        op == FM_CARDIO_DELETE ? FileDelete_Begin :
        op == FM_CARDIO_LIST || op == FM_CARDIO_LIST_FOLDERS ? DirectoryList_Begin : DirectoryCreate_Begin;
    return event + !!end;
}

void FM_CardioProvider_logStarted(const struct FM_CardioJob *job)
{
    invocation = FM_LOG(log_event(job->op, 0), job, 0, 0);
    FM_Log_path(invocation, job->folder,
                job->op == FM_CARDIO_LIST || job->op == FM_CARDIO_LIST_FOLDERS ? job->pattern : job->name);
}

void FM_CardioProvider_logEnded(const struct FM_CardioJob *job, int status, unsigned int bytes)
{
    FM_Log_write(log_event(job->op, 1), FM_LOG_PTR(job), (unsigned int)status, bytes, 0, invocation);
}

void FM_CardioProvider_logTurn(enum FM_CardioTurn turn, unsigned int value)
{
    switch (turn) {
    case FM_CARDIO_TURN_LATE: FM_LOG_TEXT("cardio: stale callback dropped", value); break;
    case FM_CARDIO_TURN_TIMED_OUT: FM_LOG_TEXT("cardio: watchdog failed a job", value); break;
    case FM_CARDIO_TURN_HOLD_ENDED: FM_LOG_TEXT("cardio: abandoned job never returned; queue freed", value); break;
    case FM_CARDIO_TURN_BANK_FREED: FM_LOG_TEXT("cardio: orphaned request never returned; bank freed", value); break;
    }
}
