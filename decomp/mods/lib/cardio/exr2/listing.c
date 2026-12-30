/* Listings and folders through lib/directory: its request only enters the
 * storage task, where a private FAT/exFAT cursor walks the folder. Stock's
 * find-next cursor may be replaced by its own scans between queued requests. */
#include "../include/fm_cardio_provider.h"
#include "../include/fm_cardio_callbacks.h"
#include "include/fm_cardio_exr2.h"
#include "x70mod.h"
#include "api.h"
#include "x70_directory.h"
#include "x70_lifetime.h"

#define NO_MORE_ENTRIES 6       /* stock's answer for the end, and for a missing folder */
/* struct StorageEntryDetails */
#define ATTRIBUTES_AT 48
#define BYTES_AT 52
#define WRITTEN_AT 80

X70_SHARED static struct x70_directory_scan scans[FM_CARDIO_BANKS];
/* Stock keeps a folder request's payload on its caller's stack; these live
 * until the callback. */
X70_SHARED static struct x70_directory_create folder_request[FM_CARDIO_BANKS];

X70_SHARED static int (*visits[FM_CARDIO_BANKS])(const char *name, unsigned int bytes, unsigned int written);

static const FM_CardioStatusCallback listed[FM_CARDIO_BANKS];

/* The scan's next request, unless stock is closing the SD card. */
static int next(int k)
{
    int status;
    if (!FM_CardioProvider_enterGate()) return FM_CARDIO_INTERRUPTED;
    status = x70_directory_next(&scans[k], listed[k]);
    FM_CardioProvider_leaveGate();
    return status;
}

static void entry_found(int k, int status)
{
    struct FM_CardioJob *job = FM_CardioQueue_claim(k);
    const unsigned char *details = scans[k].details;
    char name[13];
    if (!job) {
        /* Run an old scan to its end. */
        if (status == 0 && FM_CardioQueue_isOrphan(k) &&
            next(k) == 0) {
            FM_CardioQueue_scansOn(k);
            return;
        }
        FM_CardioQueue_drop(k);
        return;
    }
    if (status != 0) {
        /* Other errors leave the folder unknown, after a partial scan too. */
        FM_CardioQueue_finish(job, status == NO_MORE_ENTRIES ? 0 : status);
        return;
    }
    x70_directory_entry_name(details, name);
    const unsigned int bytes = (unsigned int)details[BYTES_AT] | (unsigned int)details[BYTES_AT + 1] << 8 |
        (unsigned int)details[BYTES_AT + 2] << 16 | (unsigned int)details[BYTES_AT + 3] << 24;
    if (!visits[k]) {
        FM_CardioQueue_listed(job, name, details[ATTRIBUTES_AT], bytes,
                              job->size ? FM_CardioListTime(details + WRITTEN_AT) : 0);
    } else if (FM_CardioQueue_lists(name, details[ATTRIBUTES_AT]) &&
               visits[k](name, bytes, FM_CardioListTime(details + WRITTEN_AT))) {
        x70_directory_stop(&scans[k]);
        FM_CardioQueue_finish(job, FM_CARDIO_CANCELED);
        return;
    }
    status = next(k);
    if (status != 0) FM_CardioQueue_finish(job, status);
    else FM_CardioQueue_unclaim(k);
}

/* lib/directory counts its own callbacks. */
static void listed_0(int status) { entry_found(0, status); }
static void listed_1(int status) { entry_found(1, status); }
static void listed_2(int status) { entry_found(2, status); }
static void listed_3(int status) { entry_found(3, status); }
static const FM_CardioStatusCallback listed[FM_CARDIO_BANKS] = { listed_0, listed_1, listed_2, listed_3 };

static void first(int k, struct FM_CardioJob *job, unsigned int filter)
{
    char path[48];
    int status;
    FM_CardioQueue_path(job, path, 0, 0);
    if (!FM_CardioProvider_enterGate()) {
        FM_CardioQueue_finish(job, FM_CARDIO_INTERRUPTED);
        return;
    }
    status = x70_directory_first(&scans[k], path, job->pattern, filter, listed[k]);
    FM_CardioProvider_leaveGate();
    if (status != 0) FM_CardioQueue_finish(job, status);
}

void FM_CardioProvider_list(int k, struct FM_CardioJob *job, enum FM_CardioListing listing)
{
    visits[k] = 0;
    first(k, job, listing == FM_CARDIO_FILES ? 0 : 2);
}

int FM_CardioExr2_listVisit(struct FM_CardioJob *job, const char *folder, const char *pattern,
                            int (*visit)(const char *name, unsigned int bytes, unsigned int written))
{
    int k;
    if (!FM_CardioCopyName(job->pattern, sizeof job->pattern, pattern) ||
        (k = FM_CardioQueue_begin(job, FM_CARDIO_LIST, 0, folder, 0)) < 0)
        return FM_CARDIO_REFUSED;
    visits[k] = visit;
    first(k, job, 0);
    return FM_CARDIO_STARTED;
}

#define FM_CARDIO_DELIVER(bank, step, a, b) do { step(bank, a, b); x70_callback_returned(); } while (0)
FM_CARDIO_STATUS_CALLBACKS(FM_cardioExr2FolderMade, FM_CardioStep_folderMade);

int FM_CardioProvider_makeFolder(int k, const char *path)
{
    return x70_directory_create(&folder_request[k], path, FM_cardioExr2FolderMade[k]);
}

int FM_CardioProvider_makeFolderNow(const char *path)
{
    unsigned int info[17];
    return fs_open_or_create_directory(path, info, 0);
}

unsigned int FM_CardioProvider_capabilities(void)
{
    return FM_CARDIO_SENSED_PRESENCE | FM_CARDIO_LISTING | FM_CARDIO_LISTED_FOLDERS | FM_CARDIO_RANGE_READS |
        FM_CARDIO_RANGE_WRITES | FM_CARDIO_SEQUENTIAL_READS | FM_CARDIO_SEQUENTIAL_WRITES |
        FM_CARDIO_CHECKED_WRITES | FM_CARDIO_DELETES | FM_CARDIO_WATCHDOG |
        (FM_CardioProvider_reportsRemovals() ? FM_CARDIO_REPORTS_CHANGES : 0);
}
