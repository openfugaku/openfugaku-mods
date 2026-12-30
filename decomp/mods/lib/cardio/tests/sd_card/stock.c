#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The hooks of presence.c call its static functions. */
#include "../../exr2/medium/presence.c"
#include "api.h"
#include "stock.h"
#include "fake.h"
#include "fm_camera_state.h"
#include "x70_directory.h"
#include "storage/fs/fs_directory_create.h"
#include "storage/fs/fs_directory_cursor.h"
#include "storage/fs/fs_volume_state.h"

struct stock_sd_card *stock_slot;
unsigned int stock_requests, stock_listings;
int stock_mode = FM_CAMERA_STATE_REC, stock_rec_idle = 1;
int stock_sleep_before = -1, stock_sleep_inside_bytes = -1;
bool stock_asleep;

unsigned char host_sd_card_detected;
unsigned int host_sd_card_identity[4];
unsigned int completion_token_slots[16];               /* stock holds one for each open file */
int *storage_context_slot;
static int context[0x200 / 4];

/* ---- Events -------------------------------------------------------------- */
static struct { const char *event; void (*handler)(const void *); } subscribers[32];
static unsigned int subscriber_count;

void host_subscribe(const char *event, void (*handler)(const void *))
{
    assert(subscriber_count < 32);
    subscribers[subscriber_count].event = event;
    subscribers[subscriber_count++].handler = handler;
}

void host_emit(const char *event, const void *payload)
{
    for (unsigned int i = 0; i < subscriber_count; i++)
        if (!strcmp(subscribers[i].event, event)) subscribers[i].handler(payload);
}

/* ---- Files --------------------------------------------------------------- */
struct stock_file *stock_file(struct stock_sd_card *sd_card, const char *folder, const char *name)
{
    for (int i = 0; sd_card && i < SD_CARD_FILES; i++) {
        struct stock_file *file = &sd_card->files[i];
        if (file->exists && !strcmp(file->folder, folder) && !strcmp(file->name, name)) return file;
    }
    return 0;
}

static struct stock_file *create(const char *folder, const char *name)
{
    struct stock_file *file = stock_file(stock_slot, folder, name);
    for (int i = 0; !file && i < SD_CARD_FILES; i++)
        if (!stock_slot->files[i].exists) file = &stock_slot->files[i];
    assert(file);
    memset(file, 0, sizeof *file);
    file->exists = true;
    strcpy(file->folder, folder);
    strcpy(file->name, name);
    return file;
}

void stock_put(struct stock_sd_card *sd_card, const char *folder, const char *name, const char *text,
               unsigned int written)
{
    struct stock_sd_card *slot = stock_slot;
    stock_slot = sd_card;
    struct stock_file *file = create(folder, name);
    stock_slot = slot;
    file->bytes = (unsigned int)strlen(text);
    file->written = written;
    memcpy(file->data, text, file->bytes);
}

/* "A:\FOLDER\NAME.EXT" */
static void split(const char *path, char *folder, char *name)
{
    const char *start = strchr(path, ':'), *last = strrchr(path, '\\');
    assert(start && last);
    start += start[1] == '\\' ? 2 : 1;
    if (last < start) *folder = 0;
    else {
        memcpy(folder, start, (size_t)(last - start));
        folder[last - start] = 0;
    }
    strcpy(name, last + 1);
}

/* ---- Requests ------------------------------------------------------------ */
enum kind { FOLDER, OPEN, READ_FILE, WRITE_FILE, SEEK, CLOSE_FILE, LIST };
static struct request {
    enum kind kind;
    void (*one)(int);
    void (*two)(int, int);
    char path[64];
    int handle, value;
    void *buffer;
} queue[16];
static unsigned int queued;

static struct { struct stock_file *file; unsigned int at, end; int mode; } handles[8];

/* A file's handle is the token taken when its open is requested. The open maps
 * it to a slot of the storage session. Only a close, or a failed open, gives
 * the token and the mapping back: closing storage does not. */
static struct { unsigned int slot, handle; } mappings[16];

static unsigned int acquire_token(void)
{
    static unsigned int last;
    for (int i = 0; i < 16; i++)
        if (!completion_token_slots[i]) return completion_token_slots[i] = ++last;
    return 0;
}
void storage_release_completion_token(unsigned int token)
{
    for (int i = 0; token && i < 16; i++)
        if (completion_token_slots[i] == token) completion_token_slots[i] = 0;
}
unsigned int storage_lookup_handle_mapping(unsigned int handle)
{
    for (int i = 0; handle && i < 16; i++)
        if (mappings[i].handle == handle) return mappings[i].slot;
    return 0;
}
void storage_release_handle_mapping(unsigned int handle)
{
    for (int i = 0; handle && i < 16; i++)
        if (mappings[i].handle == handle) mappings[i].slot = mappings[i].handle = 0;
}
static void map_handle(unsigned int handle, unsigned int slot)
{
    for (int i = 0; i < 16; i++)
        if (!mappings[i].handle) { mappings[i].handle = handle; mappings[i].slot = slot; return; }
    assert(!"stock's handle table is full");
}

static struct request *request(enum kind kind)
{
    assert(queued < 16);
    struct request *r = &queue[queued++];
    memset(r, 0, sizeof *r);
    r->kind = kind;
    return r;
}

int storage_open_file_async(void (*callback)(int, int), const char *path, int mode)
{
    struct request *r = request(OPEN);
    r->two = callback;
    r->value = mode;
    r->handle = (int)acquire_token();
    strcpy(r->path, path);
    return 0;
}
int storage_read_async_wrapper(void (*callback)(int, int), int handle, int size, void *buffer)
{
    struct request *r = request(READ_FILE);
    r->two = callback; r->handle = handle; r->value = size; r->buffer = buffer;
    return 0;
}
int storage_write_file_async(void (*callback)(int, int), int handle, int size, const void *buffer)
{
    struct request *r = request(WRITE_FILE);
    r->two = callback; r->handle = handle; r->value = size; r->buffer = (void *)buffer;
    return 0;
}
int storage_entry_async(void (*callback)(int), int handle, int size, int zero)
{
    struct request *r = request(CLOSE_FILE);
    (void)zero;
    r->one = callback; r->handle = handle; r->value = size;
    return 0;
}
int storage_submit_handle(void (*callback)(int), int handle) { return storage_entry_async(callback, handle, 0, 0); }
void storage_seek_async(void (*callback)(int), void *handle, unsigned int low, int high, int origin)
{
    struct request *r = request(SEEK);
    (void)high; (void)origin;
    r->one = callback; r->handle = (int)(long)handle; r->value = (int)low;
}
int storage_current_drive_wrapper(void) { return 'A'; }
int fs_open_or_create_directory(const char *path, void *info, int flag)
{ (void)path; (void)info; (void)flag; return -1; }

/* directory.c runs for real over these. Its packet carries a 32-bit address:
 * every payload lies in this program's own data. */
struct packet { unsigned short code; unsigned char category, length; unsigned int args[2]; };
int storage_send_request_packet(struct StorageCommand *command)
{
    const struct packet *packet = (const void *)command;
    char *here = (char *)queue;
    void *payload = here + (int)(packet->args[1] - (unsigned int)(unsigned long)here);
    const bool create = packet->code == 0x2c1e;
    struct request *r = request(create ? FOLDER : LIST);
    r->one = create ? ((struct x70_directory_create *)payload)->callback : ((struct find_first_payload *)payload)->callback;
    if (!create) ++stock_listings;
    return 0;
}
static struct FsVolumeDescriptor volume;
struct FsControllerState fs_controller_state = {.volumes = &volume};
static char listed_folder[24], listed_pattern[16];

int storage_check_media_ready(int drive) { (void)drive; return storage_context_slot ? 0 : 1; }
unsigned int dispatch_current_task(void) { return 7; }
int fs_get_volume_write_state(int device) { (void)device; return 0; }
int storage_translate_file_status(unsigned short command, int status)
{ (void)command; return status == 7 || status == 6 || status == 8 ? 6 : 5; }
int fs_parse_directory_path(const unsigned char *path, struct FsDirectoryCreate *create, int wildcards, int directory)
{
    (void)create; (void)wildcards; (void)directory;
    split((const char *)path, listed_folder, listed_pattern);
    return 0;
}
int fs_find_fat_path(struct FsDirectoryCreate *create)
{
    ((struct FsDirectoryCursor *)(void *)((char *)create + 0x44))->entry_index = 0;
    return 0;
}
int fs_find_exfat_path(struct FsDirectoryCreate *create, int flag) { (void)flag; return fs_find_fat_path(create); }
int fs_scan_fat_directory(struct FsDirectoryCursor *cursor)
{
    for (; cursor->entry_index < SD_CARD_FILES; cursor->entry_index++) {
        const struct stock_file *file = &stock_slot->files[cursor->entry_index];
        const char *dot = strchr(file->name, '.');
        if (!file->exists || strcmp(file->folder, listed_folder)) continue;
        if (listed_pattern[0] == '*' ? strcmp(listed_pattern, "*.*") && strcmp(listed_pattern + 1, dot)
                                     : strcmp(listed_pattern, file->name)) continue;
        memset(&cursor->entry, 0, sizeof cursor->entry);
        memset(cursor->entry.name, ' ', sizeof cursor->entry.name);
        memcpy(cursor->entry.name, file->name, (size_t)(dot - file->name));
        memcpy(cursor->entry.name + 8, dot + 1, strlen(dot + 1));
        cursor->entry.attributes = 0x20;
        cursor->entry.bytes = file->bytes;
        cursor->entry.write_time = (unsigned short)file->written;
        cursor->entry.write_date = file->written ? 1 : 0;
        return 0;
    }
    return 0x10a;
}
int fs_scan_exfat_directory(struct FsDirectoryCursor *cursor) { return fs_scan_fat_directory(cursor); }
void storage_format_fat_timestamp(char *output, const void *timestamp, unsigned int subsecond)
{
    const unsigned short *packed = timestamp;
    (void)subsecond;
    if (packed[1]) snprintf(output, 20, "2026.12.24 %02u:%02u:%02u", packed[0] / 3600u, packed[0] / 60u % 60u, packed[0] % 60u);
    else strcpy(output, "1980.00.00 00:00:00");
}

static void answer(const struct request *r, int status, int value)
{
    if (r->two) r->two(status, value);
    else r->one(status);
}

static void perform(const struct request *r)
{
    char folder[24], name[64];
    const unsigned int slot = storage_lookup_handle_mapping((unsigned int)r->handle);
    if (r->kind == CLOSE_FILE) {
        storage_release_completion_token((unsigned int)r->handle);
        storage_release_handle_mapping((unsigned int)r->handle);
    }
    if (!storage_context_slot) {        /* stock's answer on a closed device */
        if (r->kind == OPEN) storage_release_completion_token((unsigned int)r->handle);
        answer(r, r->kind == OPEN ? 4 : 5, 0);
        return;
    }
    switch (r->kind) {
    case FOLDER:
    case LIST:
        r->one(0);
        return;
    case OPEN: {
        split(r->path, folder, name);
        struct stock_file *file = stock_file(stock_slot, folder, name);
        if (!file && r->value != 1) {
            storage_release_completion_token((unsigned int)r->handle);
            r->two(6, 0);
            return;
        }
        if (r->value == 1) file = create(folder, name);
        for (int h = 1; h < 8; h++) {
            if (handles[h].file) continue;
            handles[h].file = file;
            handles[h].at = 0;
            handles[h].end = file->bytes;
            handles[h].mode = r->value;
            map_handle((unsigned int)r->handle, (unsigned int)h);
            r->two(0, r->handle);
            return;
        }
        assert(0);
        return;
    }
    default:
        break;
    }
    assert(slot && handles[slot].file);
    struct stock_file *file = handles[slot].file;
    unsigned int *at = &handles[slot].at;
    if (r->kind == READ_FILE) {
        const unsigned int left = file->bytes - *at, bytes = left < (unsigned int)r->value ? left : (unsigned int)r->value;
        memcpy(r->buffer, file->data + *at, bytes);
        *at += bytes;
        r->two(0, (int)bytes);
    } else if (r->kind == WRITE_FILE) {
        assert(*at + (unsigned int)r->value <= FILE_BYTES);
        unsigned int bytes = (unsigned int)r->value;
        const bool cut = stock_sleep_inside_bytes >= 0;
        if (cut && bytes > (unsigned int)stock_sleep_inside_bytes) bytes = (unsigned int)stock_sleep_inside_bytes;
        memcpy(file->data + *at, r->buffer, bytes);
        if (cut) {
            stock_sleep_inside_bytes = -1;
            stock_sleep();
            r->two(5, 0);
            return;
        }
        *at += bytes;
        if (handles[slot].end < *at) handles[slot].end = *at;
        r->two(0, (int)bytes);
    } else if (r->kind == SEEK) {
        const bool inside = (unsigned int)r->value <= file->bytes;
        if (inside) *at = (unsigned int)r->value;
        r->one(inside ? 0 : 5);
    } else {
        if (handles[slot].mode) {          /* the directory entry of a written file */
            file->bytes = r->value ? (unsigned int)r->value : handles[slot].end;
            file->written = fake_now / 1000 + 1;
        }
        handles[slot].file = 0;
        r->one(0);
    }
}

unsigned int stock_waiting(void) { return queued; }
unsigned int stock_open_files(void)
{
    unsigned int count = 0;
    for (int i = 0; i < 16; i++) count += completion_token_slots[i] != 0;
    return count;
}

bool stock_step(void)
{
    if (!queued) return false;
    if (stock_sleep_before == 0) {
        stock_sleep_before = -1;
        stock_sleep();
    } else if (stock_sleep_before > 0) --stock_sleep_before;
    const struct request r = queue[0];
    memmove(queue, queue + 1, --queued * sizeof *queue);
    ++stock_requests;
    perform(&r);
    return true;
}

void stock_run(void)
{
    for (int i = 0; i < 2000; i++) {
        if (stock_step()) continue;
        if (stock_asleep || !fake_armed) return;
        fake_advance(fake_last_ms);
        fake_fire();
    }
    assert(!"the camera never comes to rest");
}

/* ---- Storage and the SD card slot ---------------------------------------- */
void (*stock_opening)(void);

static void opening(void)
{
    if (stock_opening) stock_opening();
}

static void open_workspace(void)
{
    assert(stock_slot);
    cardio_storage_opening();
    memset(handles, 0, sizeof handles);
    storage_context_slot = context;
    context[0x114 / 4] = 0;             /* cleared; no device reads as -1 */
    opening();
    context[0x114 / 4] = 1;
    opening();
    /* The driver reads the identity after the device is selected. */
    memcpy(host_sd_card_identity, stock_slot->identity, sizeof host_sd_card_identity);
    opening();
    cardio_storage_opened(1);
}

void stock_mount(void)
{
    assert(!storage_context_slot);
    open_workspace();
}

void stock_reopen(void)
{
    assert(storage_context_slot);
    open_workspace();
}

void stock_close(void)
{
    if (!storage_context_slot) return;
    context[0x114 / 4] = -1;
    cardio_storage_closed();
    storage_context_slot = 0;
    memset(handles, 0, sizeof handles);
}

int cardio_key_release_stock(unsigned int key) { (void)key; return 0; }
int cardio_key_initialize_stock(int (*notify)(void *), unsigned int options)
{ (void)notify; (void)options; return 0; }

void stock_insert(struct stock_sd_card *sd_card)
{
    stock_slot = sd_card;
    host_sd_card_detected = 1;
    cardio_key_release(0x10);
    stock_mount();
}

void stock_eject(void)
{
    stock_slot = 0;
    host_sd_card_detected = 0;
    cardio_key_release(0x90);
    stock_close();
}

void stock_contact(int closed)
{
    host_sd_card_detected = closed != 0;
    cardio_key_release(closed ? 0x10 : 0x90);
}

void stock_bounce(void)
{
    stock_contact(0);
    stock_contact(1);
}

void stock_sleep(void)
{
    stock_close();
    stock_asleep = true;
}

void stock_wake(struct stock_sd_card *sd_card)
{
    stock_slot = sd_card;
    host_sd_card_detected = sd_card != 0;
    stock_asleep = false;
    cardio_key_initialize(0, 0);
    if (sd_card) stock_mount();
}

/* ---- The rest of stock and of lib/cardio --------------------------------- */
FM_CameraStateSnapshot FM_CameraState_read(void)
{
    FM_CameraStateSnapshot snapshot = {0};
    snapshot.valid = FM_CAMERA_STATE_MODE;
    snapshot.values.mode = (unsigned int)stock_mode;
    return snapshot;
}
FM_CameraStateSample FM_CameraState_sample(unsigned int required)
{
    FM_CameraStateSample sample = {0};
    sample.valid = required;
    sample.values.recIdle = stock_rec_idle != 0;
    return sample;
}
void FM_CardioProvider_delete(int bank, struct FM_CardioJob *job, const char *path)
{ (void)bank; (void)job; (void)path; assert(0); }
void x70_callback_issued(void) {}
void x70_callback_returned(void) {}
int dispatch_elapsed_milliseconds(int start) { return (int)fake_now - start; }
