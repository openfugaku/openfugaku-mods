/* A session's write handle belongs to the SD card it was opened on: once that
 * one is out of the slot, or another is in, no request may reach storage. The
 * real files.c runs on a storage that answers each request at once. */
#include <assert.h>
#include <string.h>

#include "fm_cardio.h"
#include "x70_directory.h"
#include "x70_session_files.h"

enum { READ_OPEN = 1, READ, CLOSE, ABORT, UPDATE, WRITE, DELETE, CREATE = 9, SEEK = 11, TRUNCATE };
enum { HANDLE = 5 };

unsigned char x70_file_buf[64];
const unsigned int x70_file_capacity = sizeof x70_file_buf;
static FM_CardioMount mount = 1;
static unsigned int requests, callbacks;
static void (*between)(void);           /* runs before storage answers */

FM_CardioMount FM_CardioCurrentMount(void) { return mount; }
void x70_callback_issued(void) { ++callbacks; }
void x70_callback_returned(void) { --callbacks; }
int storage_current_drive_wrapper(void) { return 'A'; }
int dispatch_current_task(void) { return 7; }

static void arrive(void)
{
    void (*happens)(void) = between;
    ++requests;
    between = 0;
    if (happens) happens();
}
int storage_open_file_async(void (*callback)(int, int), const char *path, int mode)
{ (void)path; (void)mode; arrive(); callback(0, HANDLE); return 0; }
int storage_read_async_wrapper(void (*callback)(int, int), int handle, int size, void *buffer)
{ assert(handle == HANDLE); (void)buffer; arrive(); callback(0, size); return 0; }
int storage_write_file_async(void (*callback)(int, int), int handle, int size, const void *buffer)
{ assert(handle == HANDLE); (void)buffer; arrive(); callback(0, size); return 0; }
int storage_entry_async(void (*callback)(int), int handle, unsigned int limit, int timestamp)
{ assert(handle == HANDLE); (void)limit; (void)timestamp; arrive(); callback(0); return 0; }
int storage_submit_handle(void (*callback)(int), int handle) { return storage_entry_async(callback, handle, 0, 0); }
void storage_seek_async(void (*callback)(int), int handle, unsigned int low, int high, int origin)
{ assert(handle == HANDLE); (void)low; (void)high; (void)origin; arrive(); callback(0); }
int storage_send_request_packet(void *packet) { (void)packet; arrive(); return -1; }
int x70_directory_first(struct x70_directory_scan *scan, const char *folder, const char *pattern,
                        unsigned int filter, void (*callback)(int))
{ (void)scan; (void)folder; (void)pattern; (void)filter; arrive(); callback(6); return 0; }
int x70_directory_next(struct x70_directory_scan *scan, void (*callback)(int))
{ (void)scan; (void)callback; return 0; }
void x70_directory_entry_name(const unsigned char *details, char *out) { (void)details; *out = 0; }

static void operation(unsigned int op, unsigned int size)
{
    const unsigned int limit = 4;
    strcpy(x70_file_path, "C:\\NOTE.TXT");
    memcpy(x70_file_buf, &limit, sizeof limit);
    x70_file(op | size << 8);
    assert(!callbacks);
}
static void works(unsigned int op, unsigned int size)
{
    const unsigned int before = requests;
    operation(op, size);
    assert(x70_file_state == X70_FILE_DONE && !x70_file_status && requests > before);
}
static void refused(unsigned int op)
{
    const unsigned int before = requests;
    const int handle = x70_file_handle;
    operation(op, 4);
    assert(x70_file_state == X70_FILE_FAILED && x70_file_status == FM_CARDIO_WRITES_REFUSED);
    assert(requests == before && x70_file_handle == handle);
}
static void swap(void) { ++mount; }

/* Without an SD card nothing is changed; the next one reads and writes. */
static void removed(void)
{
    mount = 0;
    refused(UPDATE);
    refused(DELETE);
    refused(CREATE);
    mount = 2;
    works(READ_OPEN, 0);
    works(READ, 12);
    works(CLOSE, 0);
    works(CREATE, 0);
    works(WRITE, 4);
    works(CLOSE, 0);
}

/* A close could flush the old file's data onto the next SD card. */
static void old_handle(void)
{
    static const unsigned int each[] = {CLOSE, ABORT, WRITE, SEEK, TRUNCATE};
    works(UPDATE, 0);
    swap();
    for (unsigned int i = 0; i < sizeof each / sizeof *each; i++) refused(each[i]);
}

/* Another file needs the old one closed, and asking for it must not make the
 * old handle one of the next SD card. */
static void old_handle_kept_out(void)
{
    static const unsigned int each[] = {UPDATE, DELETE, CREATE};
    works(UPDATE, 0);
    swap();
    for (unsigned int i = 0; i < sizeof each / sizeof *each; i++) {
        const unsigned int before = requests;
        operation(each[i], 0);
        assert(x70_file_state == X70_FILE_FAILED && x70_file_status == -16);
        assert(requests == before && x70_file_handle == HANDLE);
        refused(WRITE);
        refused(CLOSE);
    }
}

/* The swap comes while storage holds the request: the answer is a refusal. */
static void swapped_in_flight(void)
{
    static const unsigned int each[] = {WRITE, SEEK, CLOSE};
    for (unsigned int i = 0; i < sizeof each / sizeof *each; i++) {
        x70_file_handle = -1;
        works(UPDATE, 0);
        between = swap;
        operation(each[i], 4);
        assert(x70_file_state == X70_FILE_FAILED && x70_file_status == FM_CARDIO_WRITES_REFUSED);
    }
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    if (!strcmp(argv[1], "removed")) removed();
    else if (!strcmp(argv[1], "old-handle")) old_handle();
    else if (!strcmp(argv[1], "old-handle-kept-out")) old_handle_kept_out();
    else if (!strcmp(argv[1], "swapped-in-flight")) swapped_in_flight();
    else return 2;
    return 0;
}
