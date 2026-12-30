/* x70_ota_file_ops over the stock file system service (lib/cardio).
 *
 * The caller runs every operation on one stock task, in a context that the
 * worker may sleep in while the storage task completes a request. All state
 * is caller-owned and fixed-size; there is no heap. Each read handle holds its
 * whole file in its own buffer, so up to X70_CARDIO_STORE_FILES reads may be
 * open at once. */
#ifndef X70_CARDIO_STORE_H
#define X70_CARDIO_STORE_H

#include "fm_cardio.h"
#include "fm_tasks.h"
#include "x70_lifetime.h"
#include "x70_ota_store.h"

#define X70_CARDIO_STORE_FILES 4
#define X70_CARDIO_STORE_BUFFER 4096
#define X70_CARDIO_STORE_ENTRIES 64

struct x70_cardio_store_file {
    int used;
    int mode;
    unsigned int offset;
    unsigned int length;
    int truncated;
    char folder[48];
    char name[16];
    char buffer[X70_CARDIO_STORE_BUFFER];
};

struct x70_cardio_store {
    FM_TaskId task;
    struct FM_CardioJob job;
    FM_CardioMedium medium;             /* of x70_cardio_store_bind; 0 before it */
    struct x70_ota_file_ops ops;
    struct x70_cardio_store_file files[X70_CARDIO_STORE_FILES];
    struct FM_CardioEntry entries[X70_CARDIO_STORE_ENTRIES];
    char buffer[X70_CARDIO_STORE_BUFFER];   /* whole-file copy for rename */
};

void x70_cardio_store_init(struct x70_cardio_store *store, FM_TaskId task);
/* An operation begins: from here to the next bind, writes and deletes are for
 * the SD card that is in now, and are refused on any other one. Call it before
 * the operation's first read, so that nothing read from one SD card is written
 * to another. A refused operation starts over from here: the store never binds
 * by itself. Returns the medium, or 0 when no SD card can be used now. */
FM_CardioMedium x70_cardio_store_bind(struct x70_cardio_store *store);
const struct x70_ota_file_ops *x70_cardio_store_ops(struct x70_cardio_store *store);
/* Write `data` over the start of the file in one range-write request: no
 * temporary file, read-back or delete. Bytes past `length` stay, so callers
 * keep the file one fixed size. A missing file is created. 0 or a negative
 * X70_OTA_ERROR_*. */
int x70_cardio_store_overwrite(struct x70_cardio_store *store, const char *path,
                               const void *data, unsigned int length);

#endif
