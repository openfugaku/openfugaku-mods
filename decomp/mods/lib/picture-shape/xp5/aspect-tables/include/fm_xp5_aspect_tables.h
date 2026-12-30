#ifndef FM_XP5_ASPECT_TABLES_H
#define FM_XP5_ASPECT_TABLES_H

#include <stdint.h>

struct FM_Xp5AspectSize {
    uint32_t key, size, aspect, width, height, flags, ordinal;
};

struct FM_Xp5AspectTableState {
    uint32_t applied, no_entry, no_write, too_many;
    /* The first page without an entry, and the walk's answer for it. */
    uint32_t page;
    int32_t walk;
};

extern volatile struct FM_Xp5AspectTableState FM_Xp5Aspect_tableState;

/* Call on the UI task before stock applies the carrier code. Returns zero
 * if the stock tables could not be opened for writing. */
int FM_Xp5Aspect_prepare(const unsigned short ratio[2], unsigned int code);

/* Fill the offered 65:24 and 7:6 rows on the UI task before stock lists them. */
void FM_Xp5Aspect_fillSizes(void);

/* Find an offered added-ratio row, even before its dimensions are filled. */
const struct FM_Xp5AspectSize *FM_Xp5Aspect_sizeForKey(uint32_t key);

/* Find the populated 3:2 row for a stock size. */
const struct FM_Xp5AspectSize *FM_Xp5Aspect_baseSize(unsigned int size);

#endif
