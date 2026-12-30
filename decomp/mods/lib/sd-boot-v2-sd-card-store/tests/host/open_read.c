/* Reading a file through the release store is one stock request.
 *
 * store_open used to list the directory for the file's size and then read
 * it. On the X-E2S each list took 60 to 350 ms after start-up, three times a
 * boot. The stock read reports a missing file itself, and a file that fills
 * the buffer is refused as too large. */
#include <assert.h>
#include <string.h>
#include "x70_cardio_store.h"

static int lists, reads, read_status, read_length;
static const char *seen_folder, *seen_name;

int FM_Cardio_busy(void) { return 0; }
int FM_Cardio_ready(void) { return 1; }
int x70_lifetime_stopping(void) { return 0; }
bool FM_Tasks_park(FM_TaskId task, uint32_t milliseconds) { (void)task; (void)milliseconds; return true; }
FM_CardioMedium FM_CardioCurrentMedium(void) { return 1; }
void FM_Cardio_abandon(struct FM_CardioJob *job) { job->state = FM_CARDIO_FAILED; }

int FM_Cardio_list(struct FM_CardioJob *job, const char *folder, const char *pattern,
                    struct FM_CardioEntry *entries, int capacity)
{
    (void)folder; (void)pattern; (void)entries; (void)capacity;
    ++lists;
    job->state = FM_CARDIO_DONE; job->status = 0; job->count = 0;
    return 0;
}

int FM_Cardio_read(struct FM_CardioJob *job, const char *folder, const char *name,
                    char *buffer, int size)
{
    ++reads;
    seen_folder = folder; seen_name = name;
    assert(size == X70_CARDIO_STORE_BUFFER);
    job->status = read_status;
    job->state = read_status ? FM_CARDIO_FAILED : FM_CARDIO_DONE;
    if (!read_status) {
        memset(buffer, 'x', (size_t)read_length);
        job->length = read_length;
    }
    return 0;
}

int FM_Cardio_write(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                     char *buffer, int length)
{ (void)medium; (void)job; (void)folder; (void)name; (void)buffer; (void)length; assert(0); return -1; }
int FM_Cardio_writeAt(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name,
                        char *buffer, int length, unsigned int offset)
{ (void)medium; (void)job; (void)folder; (void)name; (void)buffer; (void)length; (void)offset; assert(0); return -1; }
int FM_Cardio_delete(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name)
{ (void)medium; (void)job; (void)folder; (void)name; assert(0); return -1; }

static struct x70_cardio_store store;

static int open_read(int status, int length, void **file)
{
    const struct x70_ota_file_ops *ops = x70_cardio_store_ops(&store);
    lists = reads = 0;
    read_status = status; read_length = length;
    return ops->open(ops->context, "/FUJIMOD/SYSTEM/XE2S-111/STATE.JSN", X70_OTA_OPEN_READ, file);
}

int main(void)
{
    const struct x70_ota_file_ops *ops;
    void *file = 0;
    char text[64];
    int status;
    x70_cardio_store_init(&store, 1);
    ops = x70_cardio_store_ops(&store);

    /* A present file: one read, no directory list, its bytes served. */
    assert(open_read(0, 488, &file) == 0);
    assert(reads == 1 && lists == 0);
    assert(!strcmp(seen_name, "STATE.JSN") && strstr(seen_folder, "XE2S-111"));
    assert(ops->read(ops->context, file, text, sizeof text) == (int)sizeof text && text[0] == 'x');
    assert(ops->close(ops->context, file) == 0);

    /* Stock's three missing-entry statuses: missing, still one request. */
    for (status = 6; status <= 8; ++status) {
        assert(open_read(status, 0, &file) == X70_OTA_ERROR_MISSING);
        assert(reads == 1 && lists == 0);
    }
    /* Any other failure is an I/O error, not a missing file. */
    assert(open_read(5, 0, &file) == X70_OTA_ERROR_IO);

    /* A file that fills the buffer may be longer: refused, as before. */
    assert(open_read(0, X70_CARDIO_STORE_BUFFER, &file) == X70_OTA_ERROR_SPACE);
    assert(open_read(0, X70_CARDIO_STORE_BUFFER - 1, &file) == 0);
    assert(ops->close(ops->context, file) == 0);

    /* No handle leaked by the refusals: all four slots still open. */
    {
        void *files[X70_CARDIO_STORE_FILES];
        int index;
        for (index = 0; index < X70_CARDIO_STORE_FILES; ++index)
            assert(open_read(0, 16, &files[index]) == 0);
        assert(open_read(0, 16, &file) == X70_OTA_ERROR_SPACE);
    }
    return 0;
}
