#ifndef FM_STILL_XP5_DISPATCH_H
#define FM_STILL_XP5_DISPATCH_H

#include "../include/fm_still_provider.h"

#include "../include/fm_still_film.h"
#include "fm_still_frame.h"

typedef struct {
    uint64_t window_start, second_buffer_start, window_end;
    uint32_t page_size, max_buffer_bytes;
} FM_StillXP5Layout;

typedef struct {
    uintptr_t page_start;
    size_t page_bytes;
    uint32_t crop_offset;
} FM_StillXP5Mapping;

typedef struct {
    uint32_t offered, applied, withheld;
} FM_StillXP5Counts;

typedef enum {
    FM_STILL_XP5_QUALIFIED,
    FM_STILL_XP5_SELECTORS,
    FM_STILL_XP5_FLAGS,
    FM_STILL_XP5_GEOMETRY,
    FM_STILL_XP5_SIZE,
    FM_STILL_XP5_BUFFER,
    FM_STILL_XP5_MAPPING,
    FM_STILL_XP5_MISSING_ARGUMENTS,
    FM_STILL_XP5_HEIF_OUTPUT,
    FM_STILL_XP5_QUALIFICATION_COUNT,
} FM_StillXP5Qualification;

/* Physical XP5 bootloaders leave CNTFRQ_EL0 at 0 while CNTVCT_EL0 runs near
 * 9.8 MHz. Fall back to the measured nominal XP5 rate when architectural_hz
 * is 0, and preserve any non-zero value reported by an emulator or bootloader. */
uint64_t FM_StillXP5ResolveFrequency(uint64_t architectural_hz);

/* A zero or invalid architectural frequency leaves no time for writes. */
uint64_t FM_StillXP5Budget(uint64_t counter_hz, uint32_t milliseconds);

/* The passes run on the encoder's task. Stock keeps that task, the UI task and
 * the task that answers the shutter on core 0, all at priority 6, so nothing
 * preempts a long run for them: the half press goes unanswered, and the UI can
 * miss the next press and never recover (X-E5 1.12, HALATION with VIGNETTE and
 * SPLIT TONING, 1.3 s). So a run gives its turn to these at every checkpoint.
 * The card writer and the key reader share the core at a lower priority: for
 * them the run also sleeps for a moment after each slice of work. A run that
 * has another core to itself (run_cores) does neither. `lent` is the
 * time it slept, which its budget does not count. */
typedef struct {
    uint64_t slice, resumed, lent;
} FM_StillXP5Share;

bool FM_StillXP5ShareDue(const FM_StillXP5Share *, uint64_t now);
void FM_StillXP5ShareResume(FM_StillXP5Share *, uint64_t asleep, uint64_t now);
/* Ticks of work since `start`, without the time lent. */
uint64_t FM_StillXP5Worked(const FM_StillXP5Share *, uint64_t start, uint64_t now);
/* Whether a checkpoint lets the run go on. Read-only work stops once the budget
 * is used up. A run that has begun to write in place must finish. */
bool FM_StillXP5MayGoOn(const FM_StillXP5Share *, uint64_t start, uint64_t now, uint64_t budget, bool committed);

FM_StillXP5Qualification FM_StillXP5Qualify(const FM_StillXP5Layout *, const FM_StillXP5Frame *, FM_StillXP5Mapping *mapping);
/* A window on an encoder plane. Returns a view into the original allocation,
 * with its pitch and remaining capacity, only for a qualified stock primary. */
bool FM_StillXP5Window(const FM_StillXP5Layout *, const FM_StillXP5Frame *, FM_StillRect,
                       FM_StillXP5Frame *out);
/* The film of a photo whose record holds this film number, and a film's name. */
FM_StillFilm FM_StillXP5Film(uint32_t value);
const char *FM_StillXP5FilmName(uint32_t film);
bool FM_StillXP5NeedsPlane(const FM_StillChain *, const FM_StillXP5Frame *, const FM_StillFilm *);
FM_StillResult FM_StillXP5Offer(FM_StillChain *, FM_StillReceipt *, FM_StillXP5Counts *,
                                const FM_StillXP5Frame *, const FM_StillFilm *);

#endif
