/* The X-E5 SD card bundle without the SD card: the SD boot v2 loader reads
 * FFDB/XE5MOD.BIN into DRAM before the firmware starts
 * (lib/xp5-staged-file), and the resident loader installs it from there at
 * the first moment an install is valid. No file is opened, so there is no
 * work of stock's on the SD card to stay away from and no wait.
 *
 * The firmware does not know that memory. The copy is used only when its
 * pages are mapped, the staging descriptor and its sum hold and the bundle's
 * header, length and both CRC-32 hold (FM_Xe5Bundle_fileCheck), all checked
 * before anything is installed. Otherwise the resident loader does what it
 * did before: it waits and reads the SD card. Which of the two ran, and why
 * the copy was not taken, stays in FM_Xe5StagedState. */
#ifndef FM_XE5_STAGED_BUNDLE_H
#define FM_XE5_STAGED_BUNDLE_H

#include "fm_xe5_card_bundle.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    FM_XE5_PATH_NONE,   /* not looked yet */
    FM_XE5_PATH_STAGED, /* the staged copy is the bundle of this start */
    FM_XE5_PATH_CARD,   /* the SD card, after the wait */
} FM_Xe5Path;

typedef enum {
    FM_XE5_STAGED_TAKEN,
    FM_XE5_STAGED_UNMAPPED,   /* a page of the copy is not a writable identity mapping */
    FM_XE5_STAGED_ABSENT,     /* no descriptor: nothing was staged */
    FM_XE5_STAGED_DESCRIPTOR, /* a descriptor field that cannot be */
    FM_XE5_STAGED_SUM,        /* the bytes are not the ones the loader read */
    FM_XE5_STAGED_HEADER,     /* not a bundle of this loader's version */
    FM_XE5_STAGED_LENGTH,     /* the file's length is not the header's */
    FM_XE5_STAGED_IMAGE_CRC,
    FM_XE5_STAGED_WORDS_CRC,
    FM_XE5_STAGED_ATTEMPT,    /* the copy checked, the install from it did not complete */
} FM_Xe5StagedReason;

/* One zero-initialized record per boot. */
typedef struct {
    uint32_t path;   /* FM_Xe5Path */
    uint32_t reason; /* FM_Xe5StagedReason */
    uint32_t tick;   /* when the look ran */
    uint32_t length; /* the staged file's bytes, 0 when no descriptor named them */
    uint32_t step;   /* FM_XE5_STAGED_ATTEMPT: where the install from the copy stopped */
    uint32_t detail; /* and that step's detail (FM_Xe5Status) */
} FM_Xe5StagedState;

typedef struct {
    const uint8_t *bytes;
    uint32_t length;
    uint32_t cursor;
} FM_Xe5StagedBundle;

/* True when `page` (4 KiB) may be read and written at its own address. */
typedef bool (*FM_Xe5StagedPage)(void *context, uintptr_t page);

/* Look once at the copy at `memory`, `capacity` bytes (the staging
 * request's): set `state` and, when the copy is taken, `bundle`. A taken
 * copy's descriptor loses its magic, so that a later start that stages
 * nothing cannot find it. Reads nothing of a page `page` refuses. */
void FM_Xe5StagedBundle_lookAt(FM_Xe5StagedState *state, FM_Xe5StagedBundle *bundle,
                               void *memory, uint32_t capacity, FM_Xe5StagedPage page,
                               void *context, uint32_t now);

/* After the install attempt from a taken copy. An attempt that did not end
 * installed is not this start's one attempt: its step and detail move to
 * `state`, the path becomes the SD card and `status` is as before the
 * attempt, so the wait and the SD card read follow as without a copy.
 * True when the attempt had written the image: the caller clears those
 * pages, which the SD card read wants all zero. */
bool FM_Xe5StagedBundle_settle(FM_Xe5StagedState *state, FM_Xe5Status *status);

/* The next bytes of a taken copy, at most `size`; 0 at its end. */
unsigned FM_Xe5StagedBundle_read(FM_Xe5StagedBundle *bundle, void *buffer, unsigned size);

#endif
