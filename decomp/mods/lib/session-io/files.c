#include "x70mod.h"
#include "x70_session_files.h"
#include "x70_directory.h"
#include "fm_cardio.h"
#include "x70_lifetime.h"
#include <string.h>

typedef unsigned int u32;

/* Shared session file operations. Direct ff80 callers and the request-word
 * adapter both use this entry and the stock asynchronous storage callbacks.
 * One file at a time; the mod owns the uncached buffer and its capacity. */
typedef void (*file_cb1)(int status);
typedef void (*file_cb2)(int status, int value);
int storage_open_file_async(file_cb2 callback, const char *path, int mode);
int storage_read_async_wrapper(file_cb2 callback, int handle, int size, void *buf);
int storage_write_file_async(file_cb2 callback, int handle, int size, const void *buf);
int storage_entry_async(file_cb1 callback, int handle, unsigned int limit, int timestamp);
int storage_submit_handle(file_cb1 callback, int handle);
void storage_seek_async(file_cb1 callback, int handle, u32 low, int high, int origin);
int storage_current_drive_wrapper(void);
void ui_apply_setting(u32 setting, u32 value_code);
void system_get_properties17_18(unsigned short *directory, unsigned short *file);

/* Each mod owns its uncached buffer. The host learns the same capacity from
 * x70_file_buf's manifest size; no hidden heap allocation or leak. */
extern unsigned char x70_file_buf[];
extern const u32 x70_file_capacity;

X70_SHARED volatile u32 x70_file_state;
X70_SHARED volatile int x70_file_status;
X70_SHARED volatile int x70_file_handle = -1;
X70_SHARED volatile int x70_file_bytes;
X70_SHARED volatile u32 x70_file_ops;
X70_SHARED volatile int x70_file_enqueue_status;
X70_SHARED volatile u32 x70_file_rewrite_abi = 1;
X70_SHARED char x70_file_path[64];
X70_SHARED volatile u32 x70_file_source;     /* op 6: 0 = x70_file_buf, else an uncached address */


/* Each stock storage request calls one of the callbacks below back on the
 * storage task; it is an outstanding callback (x70_lifetime.h) until the
 * callback, and any request it issues, has finished. */
#define ISSUE x70_callback_issued(),
static void x70_file_cb_open(int status, int handle);
static void x70_file_cb_seek(int status);
static void x70_file_cb_read(int status, int bytes);
static void x70_file_cb_write(int status, int bytes);
static void x70_file_cb_close(int status);
static void x70_file_cb_rewrite_abort(int status);
static void x70_file_cb_rewrite_seek(int status);
static void x70_file_cb_rewrite_open(int status, int handle);
static void x70_file_done(int status)
{
    x70_file_status = status;
    __asm__ volatile("dmb sy" ::: "memory");
    x70_file_state = status == 0 ? X70_FILE_DONE : X70_FILE_FAILED;
}

X70_SHARED static int write_handle;
X70_SHARED static FM_CardioMount write_mount;       /* the write handle ends with it */
static int refuse_write(void)
{
    if (write_mount && FM_CardioCurrentMount() == write_mount) return 0;
    /* Leave open write handles to stock's media-change handling; closing
     * them here could flush onto the replacement card. */
    x70_file_done(FM_CARDIO_WRITES_REFUSED);
    return 1;
}

static void x70_file_cb_open_body(int status, int handle)
{
    if (status == 0)
        x70_file_handle = handle;
    if (!write_handle || !refuse_write()) x70_file_done(status);
}

static void x70_file_cb_read_body(int status, int bytes)
{
    x70_file_bytes = bytes;
    x70_file_done(status);
}

static void x70_file_cb_write_body(int status, int bytes)
{
    x70_file_bytes = bytes;
    if (!refuse_write()) x70_file_done(status);
}

static void x70_file_cb_close_body(int status)
{
    x70_file_handle = -1;
    if (!write_handle || !refuse_write()) x70_file_done(status);
}

/* Update an existing directory entry, then seek back from append-open's EOF.
 * Mode 1 deletes the entry and frees its chain; playback can retain that old
 * source through a conversion batch. Keep BUSY until the seek has completed. */
static int x70_file_rewrite_seek_error;

static void x70_file_cb_rewrite_abort_body(int status)
{
    x70_file_handle = -1;
    x70_file_done(status ? status : x70_file_rewrite_seek_error);
}

static void x70_file_cb_rewrite_seek_body(int status)
{
    if (refuse_write()) return;
    if (status) {
        x70_file_rewrite_seek_error = status;
        ISSUE storage_submit_handle(x70_file_cb_rewrite_abort, x70_file_handle);
    } else {
        x70_file_done(0);
    }
}

static void x70_file_cb_rewrite_open_body(int status, int handle)
{
    if (!status) x70_file_handle = handle;
    if (refuse_write()) return;
    if (status) {
        x70_file_done(status);
    } else {
        ISSUE storage_seek_async(x70_file_cb_rewrite_seek, handle, 0, 0, 0);
    }
}

struct file_delete_packet { void (*callback)(int);char path[48]; };
struct file_command { unsigned short code;unsigned char sender,recipient;unsigned int size;void *data; };
X70_SHARED static struct file_delete_packet deletion;
extern int dispatch_current_task(void);
extern int storage_send_request_packet(void *);
static void deletion_done(int status) { x70_file_done(status); x70_callback_returned(); }
static void remove_file(void)
{
    int status;
    struct file_command command={0x2c0a,dispatch_current_task(),0x69,sizeof deletion,&deletion};
    deletion.callback=deletion_done;strcpy(deletion.path,x70_file_path);
    x70_callback_issued();
    status=storage_send_request_packet(&command);
    if(status){x70_callback_returned();x70_file_done(status);}
}

/* Listing uses the same persistent stock requests as cardio. Drain the
 * cursor even after filling a page so another client can start a scan. */
X70_SHARED static struct x70_directory_scan listing;
X70_SHARED static u32 list_skip;
X70_SHARED static u32 list_directories;

static void x70_file_cb_list(int status)
{
    if (status != 0) {
        x70_file_done(list_directories && status != 6 ? status : 0);
        return;
    }
    const unsigned char *d = listing.details;
    if (!(d[48] & 8) && (list_directories || !(d[48] & 0x10))) {
        if (list_skip) {
            --list_skip;
        } else if ((u32)x70_file_bytes + 24 <= x70_file_capacity) {
            unsigned char *record = x70_file_buf + x70_file_bytes;
            memcpy(record, d + 52, 4); /* Stock size is already little-endian. */
            memset(record + 4, 0, 20);
            x70_directory_entry_name(d, (char *)record + 4);
            if (list_directories) record[23] = d[48];
            x70_file_bytes += 24;
        }
    }
    status = x70_directory_next(&listing, x70_file_cb_list);
    if (status != 0)
        x70_file_done(status);
}

static void list_files(u32 skip, u32 directories)
{
    char folder[48], *tail = 0, *cursor;
    strcpy(folder, x70_file_path);
    for (cursor = folder; *cursor; ++cursor)
        if (*cursor == '\\') tail = cursor;
    if (!tail || tail < folder + 2 || !tail[1]) {
        x70_file_done(-22);
        return;
    }
    /* Keep the root separator for C:\\*.TAR. */
    const char *pattern = x70_file_path + (tail - folder) + 1;
    if (tail == folder + 2) tail[1] = 0;
    else *tail = 0;
    list_skip = skip;
    list_directories = directories;
    x70_file_bytes = 0;
    int status = x70_directory_first(&listing, folder, pattern, directories ? 2 : 0, x70_file_cb_list);
    if (status != 0)
        x70_file_done(status);
}

/* op 1 open (path in x70_file_path; byte 0 becomes the current drive),
 * op 2 read (size in bits 8..31), op 3 close after a good read or write, op 4 close
 * after a failure,
 * op 5 open an existing file for update (mode 2), then seek to offset zero,
 * op 6 write (size in bits 8..31) at the file position: from x70_file_buf
 *      (clamped to its capacity) or, when x70_file_source is set, from that
 *      address (the host's USB upload buffer; the host bounds the size).
 * op 7 deletes the named path only with no open handle.
 * op 8 lists files; op 9 creates/truncates; op 10 lists files and directories
 * with FAT attributes at record byte 23; op 11 seeks to the u32 in the buffer;
 * op 12 closes with a nonzero truncation limit in the buffer. */
__attribute__((section(".text.x70mod_runtime")))
u32 x70_file(u32 argument)
{
    u32 op = argument & 0xff, size = argument >> 8;
    if (x70_file_state == X70_FILE_BUSY) {
        x70_file_enqueue_status = 1;
        return 0; /* Busy is not asynchronous USB completion. */
    }
    x70_file_enqueue_status = 0;
    x70_file_ops++;
    x70_file_state = X70_FILE_BUSY;
    if (op == 5 || op == 7 || op == 9) {
        /* Before the mount is taken: an open handle keeps the one it has. */
        if (x70_file_handle >= 0) { x70_file_done(-16); return 0; }
        write_mount = FM_CardioCurrentMount();
    }
    if ((op == 5 || op == 6 || op == 7 || op == 9 || op == 12 ||
         (write_handle && (op == 3 || op == 4 || op == 11))) && refuse_write()) return 0;
    if(op==1||op==5||op==7||op==8||op==9||op==10){
        unsigned int length=0;while(length<48&&x70_file_path[length])length++;
        if(length<4||length>=48){x70_file_done(-22);return 0;}
        x70_file_path[0]=(char)storage_current_drive_wrapper();
    }
    if(((op==1||op==8||op==10)&&x70_file_handle>=0)||((op==2||op==3||op==4||op==6||op==11||op==12)&&x70_file_handle<0)){x70_file_done(-16);return 0;}
    if (op == 1) {
        write_handle = 0;
        x70_file_path[0] = (char)storage_current_drive_wrapper();
        ISSUE storage_open_file_async(x70_file_cb_open, x70_file_path, 0);
    } else if (op == 2) {
        if (size > x70_file_capacity)
            size = x70_file_capacity;
        ISSUE storage_read_async_wrapper(x70_file_cb_read, x70_file_handle, (int)size, x70_file_buf);
    } else if (op == 3) {
        ISSUE storage_entry_async(x70_file_cb_close, x70_file_handle, 0, 0);
    } else if (op == 4) {
        ISSUE storage_submit_handle(x70_file_cb_close, x70_file_handle);
    } else if (op == 5) {
        write_handle = 1;
        x70_file_path[0] = (char)storage_current_drive_wrapper();
        ISSUE storage_open_file_async(x70_file_cb_rewrite_open, x70_file_path, 2);
    } else if (op == 6) {
        write_handle = 1;
        const void *source = (const void *)x70_file_source;
        if (!source) {
            source = x70_file_buf;
            if (size > x70_file_capacity)
                size = x70_file_capacity;
        }
        ISSUE storage_write_file_async(x70_file_cb_write, x70_file_handle, (int)size, source);
    } else if(op==7){
        remove_file();
    } else if (op == 8) {
        list_files(size, 0);
    } else if (op == 9) {
        write_handle = 1;
        ISSUE storage_open_file_async(x70_file_cb_open, x70_file_path, 1);
    } else if (op == 10) {
        list_files(size, 1);
    } else if (op == 12) {
        unsigned int limit;
        memcpy(&limit, x70_file_buf, sizeof limit);
        if (!limit) { x70_file_done(-22); return 0; }
        write_handle = 1;
        ISSUE storage_entry_async(x70_file_cb_close, x70_file_handle, limit, 0);
    } else if (op == 11) {
        unsigned int offset;
        memcpy(&offset, x70_file_buf, sizeof offset);
        ISSUE storage_seek_async(x70_file_cb_seek, x70_file_handle, offset, 0, 0);
    } else {
        x70_file_done(-1);
        return 0;
    }
    return 0;
}

static void x70_file_cb_seek(int status) { if (!write_handle || !refuse_write()) x70_file_done(status); x70_callback_returned(); }
static void x70_file_cb_open(int status, int handle) { x70_file_cb_open_body(status, handle); x70_callback_returned(); }
static void x70_file_cb_read(int status, int bytes) { x70_file_cb_read_body(status, bytes); x70_callback_returned(); }
static void x70_file_cb_write(int status, int bytes) { x70_file_cb_write_body(status, bytes); x70_callback_returned(); }
static void x70_file_cb_close(int status) { x70_file_cb_close_body(status); x70_callback_returned(); }
static void x70_file_cb_rewrite_abort(int status) { x70_file_cb_rewrite_abort_body(status); x70_callback_returned(); }
static void x70_file_cb_rewrite_seek(int status) { x70_file_cb_rewrite_seek_body(status); x70_callback_returned(); }
static void x70_file_cb_rewrite_open(int status, int handle) { x70_file_cb_rewrite_open_body(status, handle); x70_callback_returned(); }

X70_SHARED volatile unsigned int x70_file_request;
X70_SHARED struct x70_file_api x70_file_api __attribute__((aligned(32))) = {
    ('F'|('I'<<8)|('L'<<16)|('1'<<24)),3,0,&x70_file_capacity,&x70_file_request,&x70_file_state,
    &x70_file_status,&x70_file_bytes,x70_file_path,x70_file_buf,&x70_file_ops,
    &x70_file_enqueue_status,&x70_file_handle,&x70_file_source,{0,0}
};
_Static_assert(sizeof(void *) != 4 || sizeof(struct x70_file_api) == 64, "the host reads this record");
void x70_file_service(void)
{
    unsigned int request=x70_file_request;
    if(!request||x70_file_state==X70_FILE_BUSY)return;
    x70_file(request);
    __asm__ volatile("dmb sy" ::: "memory");
    x70_file_request=0;
}
