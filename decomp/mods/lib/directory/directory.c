#include <string.h>
#include "api.h"
#include "x70mod.h"
#include "x70_directory.h"
#include "x70_lifetime.h"
#include "storage/fs/fs_directory_create.h"
#include "storage/fs/fs_directory_cursor.h"
#include "storage/fs/fs_volume_state.h"
#include "storage/service/storage_entry_details_types.h"

X70_SHARED static struct x70_directory_scan *volatile active;

/* Stock find-first/find-next share a cursor with stock's own scans. A lock
 * between mod callers cannot protect it from stock. Use the initial request
 * only to enter the storage task, then scan with our own FAT/exFAT cursor for
 * either filter. All disk/cache work stays on the storage task; no storage
 * globals or stock code are patched. */
static int scan_entry(struct x70_directory_scan *scan)
{
    struct FsDirectoryCreate *request = (struct FsDirectoryCreate *)scan->cursor;
    struct FsDirectoryCursor *cursor = (struct FsDirectoryCursor *)(scan->cursor + 0x44);
    int status;
    if (!scan->scan_started) {
        char path[64];
        strcpy(path, scan->first.path);
        unsigned int length = strlen(path);
        if (path[length - 1] != '\\') path[length++] = '\\';
        strcpy(path + length, scan->first.pattern);
        memset(request, 0, sizeof *request);
        status = fs_parse_directory_path((const unsigned char *)path, request, 1, 0);
        if (status) return 8;
        status = fs_get_volume_write_state(request->device);
        if (status) return storage_translate_file_status(0x2c06, status);
        status = fs_controller_state.volumes[request->device].volume_kind == 3
            ? fs_find_exfat_path(request, 0) : fs_find_fat_path(request);
        if (status) return storage_translate_file_status(0x2c06, status == 0x10a ? 8 : 6);
        cursor->filter = scan->filter;
        scan->scan_started = 1;
    } else {
        ++cursor->entry_index;
    }
    status = fs_controller_state.volumes[request->device].volume_kind == 3
        ? fs_scan_exfat_directory(cursor) : fs_scan_fat_directory(cursor);
    if (status) return storage_translate_file_status(0x2c06, status == 0x10a ? 7 : 11);
    struct StorageEntryDetails *details = (struct StorageEntryDetails *)scan->details;
    memset(scan->details, 0, sizeof scan->details);
    memcpy(details->path, cursor->entry.name, sizeof cursor->entry.name);
    details->attributes = cursor->entry.attributes;
    details->bytes = cursor->entry.bytes;
    storage_format_fat_timestamp(details->written, &cursor->entry.write_time, 0);
    return 0;
}

static void completed(int status)
{
    struct x70_directory_scan *scan = active;
    if (status && status != 6) {
        __sync_lock_release(&active);
        scan->callback(status);
        x70_callback_returned();
        return;
    }
    /* Continue synchronously on the storage task: no queued find-next can
     * observe a cursor replaced or exhausted by another stock user. */
    do {
        scan->scan_continue = 0;
        status = scan_entry(scan);
        if (status) __sync_lock_release(&active);
        scan->callback(status);
    } while (!status && scan->scan_continue);
    x70_callback_returned();
}

/* Folder listing goes through the stock request packet itself. The stock
 * wrappers (storage_submit_path_pair 0x996fec, storage_request_operation_
 * advance 0x997010) build the payload on their own stack and return at once;
 * the command and media tasks read it later, which is only safe when they
 * preempt the caller. From a timer callback they may not, and the request is
 * then read from a dead frame. These payloads live as long as the job. */
struct storage_command { unsigned short code; unsigned char category, length; unsigned int args[2]; };
static int send_request(unsigned int code, void *payload, unsigned int size)
{
    struct storage_command message;
    message.code = (unsigned short)code;
    message.category = (unsigned char)dispatch_current_task();
    message.length = 0x69;
    message.args[0] = size;
    message.args[1] = (unsigned int)payload;
    x70_callback_issued();
    int status = storage_send_request_packet((struct StorageCommand *)&message);   /* same layout */
    if (status != 0) x70_callback_returned();
    return status;
}

int x70_directory_create(struct x70_directory_create *request, const char *path, void (*callback)(int))
{
    if (strlen(path) >= sizeof request->path)
        return -1;
    memset(request, 0, sizeof *request);
    strcpy(request->path, path);
    request->callback = callback;
    return send_request(0x2c1e, request, sizeof *request);
}

/* The entry's 8.3 name from the details path field (48 bytes): the last
 * component, either "NAME.EXT" or the directory-entry form "NAME    EXT". */
void x70_directory_entry_name(const unsigned char *raw, char *out)
{
    int end = 0, start = 0, dot = 0, i, n = 0;
    while (end < 48 && raw[end])
        end++;
    for (i = 0; i < end; i++) {
        if (raw[i] == '\\' || raw[i] == ':')
            start = i + 1;
    }
    for (i = start; i < end; i++)
        if (raw[i] == '.')
            dot = 1;
    for (i = start; i < end && n < 12; i++) {
        if (!dot && i == start + 8)
            out[n++] = '.';
        if (raw[i] != ' ')
            out[n++] = (char)raw[i];
    }
    if (n && out[n - 1] == '.')
        n--;
    out[n] = 0;
}

int x70_directory_first(struct x70_directory_scan *scan, const char *folder,
                        const char *pattern, unsigned int filter, void (*callback)(int))
{
    char p[48];
    if (active)
        return -16;
    if (filter != 0 && filter != 2)
        return -22;
    if (strlen(folder) >= sizeof p || strlen(pattern) > 12)
        return -1;
    strcpy(p, folder);
    memset(scan->details, 0, sizeof scan->details);
    if (storage_check_media_ready(0) != 0)
        return -3;
    memset(&scan->first, 0, sizeof scan->first);
    scan->first.callback = completed;
    scan->callback = callback;
    scan->filter = filter;
    scan->scan_started = 0;
    scan->scan_continue = 0;
    scan->first.context = scan->details;
    /* The stock packet has a 32-byte directory but its parser joins a
     * 12-byte pattern before resolving components. Move the final folder
     * component into that pattern when the directory field would overflow. */
    if (strlen(p) >= sizeof scan->first.path) {
        char *tail = p, *cursor;
        for (cursor = p; *cursor; ++cursor)
            if (*cursor == '\\') tail = cursor;
        *tail++ = 0;
        if (strlen(p) >= sizeof scan->first.path ||
            strlen(tail) + 1 + strlen(pattern) > 12) {
            return -1;
        }
        strcpy(scan->first.pattern, tail);
        strcpy(scan->first.pattern + strlen(scan->first.pattern), "\\");
        strcpy(scan->first.pattern + strlen(scan->first.pattern), pattern);
    } else {
        strcpy(scan->first.pattern, pattern);
    }
    strcpy(scan->first.path, p);
    scan->first.option = 0;
    if (!__sync_bool_compare_and_swap(&active, 0, scan))
        return -16;
    int status = send_request(0x2c06, &scan->first, sizeof scan->first);
    if (status != 0)
        __sync_lock_release(&active);
    return status;
}

int x70_directory_next(struct x70_directory_scan *scan, void (*callback)(int))
{
    if (active != scan)
        return -16;
    scan->callback = callback;
    /* Preserve file listings' per-entry media gate without sending a
     * find-next request against stock's shared cursor. */
    int status = scan->filter == 0 ? storage_check_media_ready(0) : 0;
    if (status != 0)
        __sync_lock_release(&active);
    else
        scan->scan_continue = 1;
    return status;
}

void x70_directory_stop(struct x70_directory_scan *scan)
{
    (void)__sync_bool_compare_and_swap(&active, scan, 0);
}
