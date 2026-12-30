#ifndef FM_FOCUS_MERGE_H
#define FM_FOCUS_MERGE_H
#include "fm_row_crew.h"

/* Which of several pictures focused at different distances is sharpest, block by block, one picture at a time.
 *
 * Pictures are packed Y0 Y1 Cb Cr, all the same size and already aligned to the first one, which is the farthest
 * focused. They are judged at half their size, with one answer per 8 x 8 pixels. The mask has one value per 4 x 4:
 * mix each picture into the stack with stack += (picture - stack) * mask / 256, the mask read bilinearly at
 * (x / 4, y / 4). */
#define FM_FOCUS_MERGE_MASK 4u /* pixels a mask value covers */

struct FM_FocusMergePicture {
    const unsigned char *pixels; /* 4-byte aligned */
    unsigned int pitch;          /* bytes between rows */
};

struct FM_FocusMerge;

/* Bytes of workspace for a width x height picture (multiples of 8, at least 128), or 0 when the size is not supported.
 * The workspace is 32-byte aligned and may be cached; every lane of the crew uses it. */
unsigned int FM_FocusMerge_bytes(unsigned int width, unsigned int height);

/* Start a stack with its first picture: learn the noise from it and remember its sharpness. The result lies at the
 * start of the workspace; 0 when the crew did not finish. */
struct FM_FocusMerge *FM_FocusMerge_first(void *workspace, unsigned int width, unsigned int height,
                                          const struct FM_FocusMergePicture *picture, const struct FM_RowCrew *crew);

/* Measure the next picture. 0 when the crew did not finish; the stack's state is then of no more use. */
int FM_FocusMerge_look(struct FM_FocusMerge *merge, const struct FM_FocusMergePicture *picture, const struct FM_RowCrew *crew);

/* Then compare it with the stack, in the caller's lane alone, and write its mask: height / 4 + 2 rows of mask_pitch bytes,
 * mask_pitch at least width / 4 + 1; the extra rows and the extra column repeat the last ones, because the mix reads one
 * sample past them. `inset` is how many pixels at the border of the aligned picture are not real. */
void FM_FocusMerge_add(struct FM_FocusMerge *merge, unsigned int inset, unsigned char *mask, unsigned int mask_pitch);

#endif
