#include "../include/erase.h"
#include "fm_camera_state.h"
#include "fm_cardio_events.h"
#include "fm_cardio.h"
#include "fm_lifetime_drain.h"
#include "fm_rec_photo.h"
#include "x70_directory.h"
#include "fm_mod_declarations.h"
#include "storage/fs/fs_catalog_state.h"
#include "storage/fs/fs_volume_state.h"
#include "drivers/nand/nand_operation_state.h"
#include <string.h>

/* X70 1.10 stock hostap sha256_internal.c, overlay 4b, also used by the
 * delivery link. The vector wrapper requires the entire JPEG in memory. */
struct sha256_state {
    unsigned long long length;
    unsigned state[8], curlen;
    unsigned char buf[64];
};
void sha256_init(struct sha256_state *);
int sha256_process(struct sha256_state *, const unsigned char *, unsigned long);
int sha256_done(struct sha256_state *, unsigned char *);

int dispatch_delay_ticks(unsigned);
int dispatch_current_task(void);
int storage_current_drive_wrapper(void);
int storage_acquire_file_cache_slot(void);
void storage_clear_file_cache(unsigned);
void storage_refresh_device_summary(int, int);
void nand_get_device_state(int, void *);
int fs_find_device_index(unsigned);
unsigned fs_get_volume_write_state(int);
int fs_open_file_path(const unsigned char *, unsigned, unsigned, int);
int fs_query_open_file_metadata(unsigned, struct FsCatalogSearch *);
unsigned fs_read_file_bytes(unsigned, void *, unsigned, int *);
int fs_close_and_release_file(unsigned);
int fs_lookup_directory_result(const char *, const char *, struct FsCatalogSearch *, int);
int fs_delete_file_path(const char *, int);
int fs_sync_status(void);
int fs_scan_drive_clusters(unsigned);
int fs_catalog_rebuild(int, unsigned);

enum { CHUNK = FM_REC_ERASE_SCRATCH_BYTES, MEDIA_TASK = 0x1c, END_OF_LIST = 6 };
enum { FREE, PREPARING, QUEUED, ABANDONED, RUNNING, DONE };
/* The directory packet can outlive the worker's wait. Only the terminal
 * callback can claim the scratch buffer. Never reuse a pending scan. */
static X70_SHARED struct {
    volatile int state;
    struct x70_directory_scan scan;
    unsigned epoch, revision, bytes, matches;
    int device;
    char directory[17], path[30];
    unsigned char digest[32], *buffer;
    int success;
} request;

static int same_medium(void)
{
    /* Bind to the live mounted device and retain both change guards throughout the scan.
     * Do not pump the I/O queue from inside a media callback. */
    struct StorageContext *context = storage_context_slot.context;
    return context && context->device == request.device &&
           FM_cardState().revision == request.revision &&
           FM_Cardio_mediaEpochSeen() == request.epoch;
}

static int unchanged(void)
{
    return same_medium() && !x70_lifetime_stopping() &&
           FM_CameraState_recIdle() && !FM_Cardio_stockBusy();
}

static int writable(void)
{
    struct StorageContext *context = storage_context_slot.context;
    struct NandOperationState device;
    if (!unchanged() || !context || context->catalog.media_error_bits ||
        storage_current_drive_wrapper() != 'C' || (unsigned)context->device > 1 ||
        fs_find_device_index('C') != context->device ||
        fs_get_volume_write_state(context->device) ||
        fs_controller_state.volumes[context->device].write_state) return 0;
    /* Same live device flags checked by storage_select_named_file. */
    nand_get_device_state('C' - 'A', &device);
    return !(device.flag_byte & 0x1f) && unchanged();
}

static int exact(const struct FsDirectoryEntry *entry)
{
    return !(entry->attributes & ~0x20u) && entry->bytes == request.bytes &&
           !memcmp(entry->name, request.path + 17, 8) && !memcmp(entry->name + 8, "JPG", 3);
}

static int verify(unsigned slot)
{
    struct sha256_state hash;
    unsigned char actual[32];
    unsigned char *data = request.buffer;
    sha256_init(&hash);
    for (unsigned left = request.bytes; left;) {
        unsigned n = left < CHUNK ? left : CHUNK;
        int status = -1;
        if (!unchanged() || fs_read_file_bytes(slot, data, n, &status) != n || status ||
            (left == request.bytes && (data[0] != 0xff || data[1] != 0xd8)) ||
            sha256_process(&hash, data, n)) return 0;
        left -= n;
    }
    return !sha256_done(&hash, actual) && !memcmp(actual, request.digest, sizeof actual);
}

/* Run entirely within one media dispatch, like lib/directory. A separate
 * queued delete could act on a replacement file after verification. */
static int remove_original(void)
{
    struct FsCatalogSearch opened, current = {0};
    if (dispatch_current_task() != MEDIA_TASK || !writable()) return 0;
    int slot = storage_acquire_file_cache_slot();
    if (slot <= 0) return 0;
    int verified = 0;
    if (!fs_open_file_path((const unsigned char *)request.path, 'r', slot, 0)) {
        verified = !fs_query_open_file_metadata(slot, &opened) && exact(&opened.entry) && verify(slot);
        if (fs_close_and_release_file(slot)) verified = 0;
    }
    storage_clear_file_cache(slot);
    const char *name = request.path + 17;
    if (!verified || !unchanged() ||
        fs_lookup_directory_result(request.directory, name, &current, 0) ||
        memcmp(&current.entry, &opened.entry, sizeof current.entry) || !writable()) return 0;

    /* storage_select_named_file (0x98bed4) rebuilds the selected catalog
     * after exact unlink. Never enter storage_remove_matching_files, which
     * expands a frame number to RAW and other extensions. Sync even on error:
     * FAT updates can fail after the directory entry has already changed. */
    int removed = fs_delete_file_path(request.path, 1);
    if (!same_medium()) return 0;
    int sync = fs_sync_status();
    if (!same_medium()) return 0;
    if (removed || sync) fs_scan_drive_clusters('C');
    storage_refresh_device_summary(storage_context_slot.context->device, 0);
    int rebuilt = fs_catalog_rebuild(1, 0);
    return !removed && !sync && !rebuilt && same_medium() &&
           fs_lookup_directory_result(request.directory, name, &current, 0) == 7 && same_medium();
}

static void listed(int status)
{
    if (!status) {
        ++request.matches;
        if (!x70_directory_next(&request.scan, listed)) return;
        status = -1;
    }
    if (!__sync_bool_compare_and_swap(&request.state, QUEUED, RUNNING)) {
        __sync_bool_compare_and_swap(&request.state, ABANDONED, FREE);
        return;
    }
    request.success = status == END_OF_LIST && request.matches == 1 && remove_original();
    __sync_synchronize();
    request.state = DONE;
}

int FM_RecErase_original(const struct FM_RecPhoto *photo, unsigned bytes,
                         const unsigned char digest[32], void *scratch, unsigned scratch_bytes)
{
    struct FM_RecPhoto parsed;
    if (!photo || !digest || !scratch || scratch_bytes < CHUNK || bytes < 4 || bytes > 64u * 1024 * 1024 ||
        photo->folder[13] || photo->name[12] ||
        dispatch_current_task() == MEDIA_TASK ||
        !__sync_bool_compare_and_swap(&request.state, FREE, PREPARING)) return 0;
    int result = 0;
    memcpy(request.path, "C:\\", 3);
    memcpy(request.path + 3, photo->folder, 13);
    request.path[16] = '\\';
    memcpy(request.path + 17, photo->name, 13);
    if (!FM_RecPhoto_parse(&parsed, request.path, photo->epoch) ||
        FM_Cardio_busy()) goto release;
    request.epoch = photo->epoch;
    request.revision = FM_cardState().revision;
    if (FM_CardioCheckMedium(FM_CardioEpochMedium(photo->epoch)) != FM_CARDIO_MEDIUM_OK ||
        !storage_context_slot.context) goto release;
    request.device = storage_context_slot.context->device;
    if ((unsigned)request.device > 1) goto release;
    if (!unchanged() || storage_current_drive_wrapper() != 'C') goto release;
    request.buffer = scratch;
    request.bytes = bytes;
    memcpy(request.digest, digest, 32);
    memcpy(request.directory, request.path, 16);
    request.directory[16] = 0;
    request.matches = 0;
    __sync_synchronize();
    request.state = QUEUED;
    if (!x70_directory_first(&request.scan, request.directory, parsed.name, 0, listed)) {
        for (unsigned waits = 0; request.state != DONE; ++waits) {
            if ((dispatch_delay_ticks(1) || waits >= 4000 || x70_lifetime_stopping()) &&
                __sync_bool_compare_and_swap(&request.state, QUEUED, ABANDONED))
                return 0;
        }
        __sync_synchronize();
        result = request.success;
    }
release:
    __sync_lock_release(&request.state);
    return result;
}
