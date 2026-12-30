#ifndef FOCALIZED_UI_XP5_TIMING_H
#define FOCALIZED_UI_XP5_TIMING_H

/* Where the time between a key and its frame goes, measured on the body
 * with the processor's counter (CNTVCT_EL0 through lib/timer-clock): the
 * emulator's times are not the camera's. A ring holds the newest keys
 * pressed while the app is open (and each MENU/OK that opens it), each
 * with the times of the first frame after it, in microseconds from the
 * key filter's sight of the key:
 *
 *   begin      the runtime's frame step starts the layout (before it: the
 *              runtime's key handling and the app's own work on the key)
 *   laid       the layout is done
 *   built      the batch is built from it (glyph work lies before it)
 *   asked      the frame is given to the presenter, or painted as strips
 *   painting   GRAPHICS UNIT: stock begins the composition asked for
 *   unit_begin stock has painted its own, the unit's frame begins
 *   unit_end   the unit's frame is finished (glFinish returned)
 *
 * and how many layouts, batches and frames followed until the next key
 * (`last_end`: the end of the unit's newest frame then), with the number
 * of row statuses stock was asked for. A time not reached
 * is 0. What it cannot see: the time from the key's contact to the key
 * filter, and from the unit's finished frame to the panel.
 *
 * A key costs one read of the counter and a few stores; the record is
 * filled in when it is read (a DIAGNOSTICS row, SAVE LOG) and at the next
 * key. Nothing is read of stock. */

#include <stdint.h>
#include "fm_gpu_session.h"
#include "focal_runtime_pictures.h"
#include "xp5_text.h"

enum { FOCALIZED_XP5_TIMING_RECORDS = 24 };

struct Focalized_Xp5TimingRecord {
    uint32_t sequence; /* 1 for the first key; 0: the slot is empty */
    uint32_t code;     /* the key's code, as the key filter saw it */
    uint32_t opened;   /* 1: the app was closed at the key (an opening) */
    uint32_t key_ms;   /* the kernel's milliseconds at the key */
    uint32_t begin, laid, built, asked, painting, unit_begin, unit_end, last_end;
    uint32_t layouts, builds, asks, waits, unit_frames;
    /* Rows' statuses asked of stock until the next key (the catalog's
     * count, fm_stock_menu_status.h): each is a settings read of stock's. */
    uint32_t statuses;
};

struct Focalized_Xp5Timing {
    uint32_t keys, hz;
    uint64_t key_count; /* the counter at the newest key */
    uint32_t key_statuses; /* the catalog's count at the newest key */
    struct Focalized_Xp5TimingRecord records[FOCALIZED_XP5_TIMING_RECORDS];
};
extern struct Focalized_Xp5Timing Focalized_xp5Timing;

/* A key's press reached the key filter. `opened`: the app is closed. */
void Focalized_xp5TimingKey(unsigned int code, int opened);
/* Brings the newest record up to now. */
void Focalized_xp5TimingRefresh(void);
/* The newest record with `opened` as given that has a frame, or 0. */
const struct Focalized_Xp5TimingRecord *Focalized_xp5TimingNewest(int opened);

/* A record from what the provider and the session noted since the key
 * (pure; the host check feeds it). `hz` is the counter's frequency. */
void Focalized_xp5TimingFill(struct Focalized_Xp5TimingRecord *record, uint64_t key, uint32_t hz,
                             const struct Focal_RuntimePicturesTimes *times,
                             const struct FM_GpuSessionStats *session);

/* DIAGNOSTICS > TIMES rows, and the ring as lines of SAVE LOG's text. */
struct FM_Text;
void Focalized_xp5TimingOpenText(struct FM_Text *out);
void Focalized_xp5TimingStepText(struct FM_Text *out);
void Focalized_xp5TimingUnitText(struct FM_Text *out);
void Focalized_xp5TimingMeanText(struct FM_Text *out);
void Focalized_xp5TimingCountsText(struct FM_Text *out);
void Focalized_xp5TimingLog(struct Focalized_Xp5Text *out);

#endif
