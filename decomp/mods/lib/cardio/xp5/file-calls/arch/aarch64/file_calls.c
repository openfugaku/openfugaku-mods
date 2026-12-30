/* The worker as a ThreadX thread that calls stock's file functions itself. */
#include "x70mod.h"
#include "api.h"
#include "../../../include/fm_cardio_xp5_storage.h"

void FM_CardioXp5_run(struct request *r)
{
    int status, fd = r->handle - 1;
    unsigned int done = 0;
    switch (r->op) {
    case OP_OPEN:
        status = fs_file_open(r->path, r->mode, &fd);
        /* cardio creates a file it is told is missing: be sure before an append. */
        if (status && r->mode != 1 && FM_CardioXp5_missing(r->path, r->mode == 2)) status = FM_CARDIO_MISSING;
        ((FM_CardioValueCallback)r->callback)(status, status == 0 ? fd + 1 : 0);
        break;
    case OP_READ:
        status = fs_file_read(fd, (unsigned int)r->size, r->buffer, &done);
        ((FM_CardioValueCallback)r->callback)(status, (int)done);
        break;
    case OP_WRITE:
        status = fs_file_write(fd, (unsigned int)r->size, r->buffer, &done);
        ((FM_CardioValueCallback)r->callback)(status, (int)done);
        break;
    case OP_CLOSE:
        ((FM_CardioStatusCallback)r->callback)(fs_file_close(fd));
        break;
    case OP_SEEK:
        ((FM_CardioStatusCallback)r->callback)(fs_file_seek(fd, r->offset, r->mode));
        break;
    case OP_MKDIR:
        ((FM_CardioStatusCallback)r->callback)(FM_CardioXp5_makeFolder(r->path));
        break;
    case OP_LIST:
        ((FM_CardioStatusCallback)r->callback)(FM_CardioXp5_list(r->path, r->mode, r->buffer));
        break;
    case OP_UNLINK:
        status = fs_path_unlink(r->path);
        if (status && FM_CardioXp5_missing(r->path, 0)) status = FM_CARDIO_MISSING;
        ((FM_CardioStatusCallback)r->callback)(status);
        break;
    }
}

X70_SHARED static void (*thread_entry)(unsigned long long);

static void entered(u32 argument)
{
    thread_entry(argument);
}

int FM_CardioXp5_startThread(struct FM_CardioXp5Thread *thread, void (*entry)(unsigned long long), u32 argument)
{
    thread_entry = entry;
    return tx_thread_create(thread->control, "fujimod cardio", entered, argument, thread->stack,
                            WORKER_STACK_BYTES, WORKER_PRIORITY, WORKER_PRIORITY, 0, 1) != 0;
}

void FM_CardioXp5_stopThread(struct FM_CardioXp5Thread *thread)
{
    (void)tx_thread_terminate(thread->control);
    (void)tx_thread_delete(thread->control);
}

unsigned int FM_CardioXp5_capabilities(void)
{
    return FM_CARDIO_RANGE_WRITES | FM_CARDIO_SEQUENTIAL_WRITES;
}

/* Nothing here reads stock's open files: nothing is held. */
int FM_CardioXp5_stockHolds(unsigned int now) { (void)now; return 0; }
int FM_CardioXp5_stockWatched(void) { return 0; }
void FM_CardioXp5_captureHold(int on, unsigned int now) { (void)on; (void)now; }
int FM_CardioXp5_captureHeld(unsigned int now) { (void)now; return 0; }
