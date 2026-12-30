/* Run the production directory adapter over explicit asynchronous stock and
 * filesystem boundaries. A competing stock scan exhausts its global cursor
 * after our first row; the private cursor must still return the remaining rows. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "api.h"
#include "x70_directory.h"
#include "storage/fs/fs_directory_create.h"
#include "storage/fs/fs_directory_cursor.h"
#include "storage/fs/fs_volume_state.h"

static struct FsVolumeDescriptor volume;
struct FsControllerState fs_controller_state = {.volumes = &volume};
static struct x70_directory_scan scan, other;
static int pending, count, terminal, issued, returned, expected_filter;
static int unavailable_after_first;
static int foreign_exhausted, fail_at, find_status, path_status, volume_status, send_status, ready_status;
static const char *const names[] = {"CNDAILY JSN", "SUBDIR     ", "CNSOFT  JSN", "RADAILY JSN", "RASOFT  JSN"};

void x70_callback_issued(void) { ++issued; }
void x70_callback_returned(void) { ++returned; }
unsigned int dispatch_current_task(void) { return 7; }
int storage_check_media_ready(int drive) { assert(drive == 0); return ready_status; }
int storage_send_request_packet(struct StorageCommand *message)
{
    assert(!pending);
    if (send_status) return send_status;
    pending = *(const unsigned short *)message;
    assert(pending == 0x2c06 || pending == 0x2c07);
    return 0;
}
int fs_parse_directory_path(const unsigned char *path, struct FsDirectoryCreate *request, int wildcards, int directory)
{
    assert(!strcmp((const char *)path, "C:\\FUJIMOD\\CSETTING\\*.*"));
    assert(wildcards == 1 && directory == 0);
    request->device = 0;
    return path_status;
}
int fs_get_volume_write_state(int device) { assert(device == 0); return volume_status; }
int fs_find_fat_path(struct FsDirectoryCreate *request)
{
    struct FsDirectoryCursor *cursor = (void *)((unsigned char *)request + 0x44);
    if (find_status) return find_status;
    cursor->device = 0;
    cursor->entry_index = 0;
    return 0;
}
int fs_find_exfat_path(struct FsDirectoryCreate *request, int flag)
{ assert(flag == 0); return fs_find_fat_path(request); }
int storage_translate_file_status(unsigned short command, int status)
{ assert(command == 0x2c06); return status == 7 || status == 8 ? 6 : 5; }
int fs_scan_fat_directory(struct FsDirectoryCursor *cursor)
{
    assert((void *)cursor == scan.cursor + 0x44);
    assert(cursor->filter == expected_filter);
    if (expected_filter == 0 && cursor->entry_index == 1) ++cursor->entry_index;
    if ((int)cursor->entry_index == fail_at) return 0x104;
    if (cursor->entry_index >= 5) return 0x10a;
    memcpy(cursor->entry.name, names[cursor->entry_index], 11);
    cursor->entry.attributes = cursor->entry_index == 1 ? 0x10 : 0x20;
    cursor->entry.bytes = 123;
    cursor->entry.write_time = 1;
    cursor->entry.write_date = 2;
    return 0;
}
void storage_format_fat_timestamp(char *output, const void *timestamp, unsigned int subsecond)
{
    const unsigned short *packed = timestamp;
    assert(packed[0] == 1 && packed[1] == 2 && !subsecond);
    strcpy(output, "2026.12.24 10:00:02");
}
int fs_scan_exfat_directory(struct FsDirectoryCursor *cursor) { return fs_scan_fat_directory(cursor); }
static void unexpected(int status) { (void)status; assert(0); }
static void completed(int status)
{
    char name[13];
    if (status) { terminal = status; return; }
    int row = expected_filter == 2 || count == 0 ? count : count + 1;
    char expected[13];
    unsigned char raw[48] = {0};
    memcpy(raw, names[row], 11);
    x70_directory_entry_name(raw, expected);
    x70_directory_entry_name(scan.details, name);
    assert(!strcmp(name, expected));
    assert(scan.details[48] == (!strcmp(name, "SUBDIR") ? 0x10 : 0x20));
    if (count) assert(scan.details[52] == 123);
    if (count) assert(!strcmp((const char *)scan.details + 80, "2026.12.24 10:00:02"));
    ++count;
    /* A different stock user takes the shared cursor here. Library callers
     * are serialized, but stock does not participate in that lock. */
    foreign_exhausted = 1;
    assert(x70_directory_first(&other, "C:\\OTHER", "*.*", 0, unexpected) == -16);
    if (unavailable_after_first) ready_status = 3;
    int next_status = x70_directory_next(&scan, completed);
    if (next_status) terminal = next_status;
}
static void reset(int filter, int exfat)
{
    memset(&scan, 0, sizeof scan);
    pending = count = terminal = issued = returned = foreign_exhausted = 0;
    fail_at = -1;
    unavailable_after_first = 0;
    find_status = path_status = volume_status = send_status = ready_status = 0;
    expected_filter = filter;
    volume.volume_kind = exfat ? 3 : 2;
}
static void drain(void)
{
    while (pending) {
        int code = pending;
        pending = 0;
        if (code == 0x2c06) {
            memcpy(scan.details, names[0], 11);
            scan.details[48] = 0x20;
            scan.first.callback(0);
        } else {
            assert(foreign_exhausted);
            scan.next.callback(6);
        }
    }
    assert(issued == returned);
}
int main(void)
{
    for (int exfat = 0; exfat < 2; ++exfat) {
        for (int filter = 0; filter <= 2; filter += 2) {
            reset(filter, exfat);
            assert(x70_directory_first(&scan, "C:\\FUJIMOD\\CSETTING", "*.*", filter, completed) == 0);
            drain();
            assert(terminal == 6);
            if (count != (filter == 2 ? 5 : 4))
                fprintf(stderr, "truncated listing: got %d entries, expected %d; terminal status %d\n",
                        count, filter == 2 ? 5 : 4, terminal);
            assert(count == (filter == 2 ? 5 : 4));
            assert(issued == 1);
            assert(x70_directory_next(&scan, completed) == -16);
        }
    }
    reset(0, 0);
    unavailable_after_first = 1;
    assert(x70_directory_first(&scan, "C:\\FUJIMOD\\CSETTING", "*.*", 0, completed) == 0);
    drain();
    assert(count == 1 && terminal == 3);
    reset(0, 0);
    fail_at = 2;
    assert(x70_directory_first(&scan, "C:\\FUJIMOD\\CSETTING", "*.*", 0, completed) == 0);
    drain();
    assert(count == 1 && terminal == 5);
    reset(0, 0);
    path_status = 1;
    assert(x70_directory_first(&scan, "C:\\FUJIMOD\\CSETTING", "*.*", 0, completed) == 0);
    drain();
    assert(count == 0 && terminal == 8);
    reset(0, 0);
    assert(x70_directory_first(&scan, "C:\\FUJIMOD\\CSETTING", "*.*", 0, completed) == 0);
    pending = 0;
    scan.first.callback(6); /* A missing stock path still gets its own scan. */
    assert(count == 4 && terminal == 6 && issued == returned);
    reset(0, 0);
    find_status = 0x10a; /* A genuinely missing directory remains empty. */
    assert(x70_directory_first(&scan, "C:\\FUJIMOD\\CSETTING", "*.*", 0, completed) == 0);
    drain();
    assert(count == 0 && terminal == 6);
    reset(0, 0);
    volume_status = 9;
    assert(x70_directory_first(&scan, "C:\\FUJIMOD\\CSETTING", "*.*", 0, completed) == 0);
    drain();
    assert(count == 0 && terminal == 5);
    reset(0, 0);
    send_status = -12;
    assert(x70_directory_first(&scan, "C:\\FUJIMOD\\CSETTING", "*.*", 0, completed) == -12);
    assert(issued == returned);
    send_status = 0;
    assert(x70_directory_first(&scan, "C:\\FUJIMOD\\CSETTING", "*.*", 0, completed) == 0);
    pending = 0;
    scan.first.callback(5); /* Preserve storage errors; release ownership. */
    assert(count == 0 && terminal == 5 && issued == returned);
    reset(0, 0);
    ready_status = 1;
    assert(x70_directory_first(&scan, "C:\\FUJIMOD\\CSETTING", "*.*", 0, completed) == -3);
    assert(issued == 0);
    puts("PASS private directory cursor: FAT/exFAT filters, stock interference, errors, lifetime and ownership");
}
