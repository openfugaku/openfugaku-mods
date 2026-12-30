#ifndef FM_TONE_RANGE_H
#define FM_TONE_RANGE_H

#include <stdbool.h>
#include <stdint.h>

enum FM_ToneRange {
    FM_TONE_RANGE_DYNAMIC_RANGE,
    FM_TONE_RANGE_HIGHLIGHT,
    FM_TONE_RANGE_SHADOW,
    FM_TONE_RANGE_COUNT,
};

/* The feature that holds the three settings while `holds` answers nonzero.
 * `moved` lets it apply its values again after stock changed something. */
struct FM_ToneRangeOwner {
    int (*holds)(void);
    void (*moved)(void);
    bool open_row;              /* leave stock's DYNAMIC RANGE row open */
};

/* Once, when the screen comes on. */
bool FM_ToneRange_own(const struct FM_ToneRangeOwner *owner);
/* Artwork a held row shows in place of its value; 0 for none. */
void FM_ToneRange_setReason(uint32_t artwork);
/* What the owner's mode means outside the menu: whether the display says D
 * RANGE PRIORITY, and whether pictures take the step softer than -2. */
void FM_ToneRange_present(bool on, bool strong);
uint32_t FM_ToneRange_rowArtwork(void);

/* The owner's own changes run between begin and end: they neither hold the
 * rows nor call `moved`. False while a change already runs. */
bool FM_ToneRange_begin(void);
void FM_ToneRange_end(void);

/* Keys of stock's own menu, on the UI task. */
int FM_ToneRange_read(unsigned int setting);
void FM_ToneRange_apply(unsigned int setting, int key);
int FM_ToneRange_available(unsigned int setting, int key);
int FM_ToneRange_softestTone(void);
int FM_ToneRange_lastTone(void);
unsigned int FM_ToneRange_named(unsigned int stock_setting);

/* Run a change on the UI task's shallow stack; ask the UI task to run work. */
void FM_ToneRange_commit(void (*change)(void));
int FM_ToneRange_post(void (*work)(void));

#endif
