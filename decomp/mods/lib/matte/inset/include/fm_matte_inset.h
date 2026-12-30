#ifndef FM_MATTE_INSET_H
#define FM_MATTE_INSET_H

#include "fm_crop_composition.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Render the composed picture into photo, in place, and fill the rest of window with a neutral matte of the
 * specified luma. Pixels are Y0 Y1 Cb Cr; pixels, pitch and every left and width are whole pairs (4 bytes).
 * No changes outside window or on rejection.
 *
 * The work is a list of steps, one window row each, that a caller can do in batches of any size and rest in between.
 * The photo's rows go outward from the one that keeps its place, first upward and then downward, so no source row is
 * read after it was written, whatever the batches are. The border's rows come last. */

struct FM_MatteInset;

/* How a photo row is made of the picture's rows. Each filter keeps what it needs in the scratch memory. */
struct FM_MatteFilter {
    size_t (*scratch)(const struct FM_MatteInset *inset);       /* bytes; 0: the filter cannot draw this layout */
    void (*begin)(const struct FM_MatteInset *inset, const uint8_t *pixels, size_t pitch, void *scratch);
    /* Reads all that photo row `row` still needs of the picture. The next call writes the row, maybe over it. */
    void (*read)(const struct FM_MatteInset *inset, const uint8_t *pixels, size_t pitch, void *scratch, unsigned int row);
    void (*write)(const struct FM_MatteInset *inset, void *scratch, unsigned int row, uint32_t *out);
};

/* Two source samples each way. A row blends its two source rows into one line, then reads that line at the columns'
 * positions, which are worked out once a picture. */
extern const struct FM_MatteFilter FM_Matte_bilinear;
/* Four source samples each way (four-taps/): sharper, and smoother where the picture gets much smaller. For pictures and
 * windows within FM_MATTE_FOUR_TAPS_SIDE, less than 8 times smaller. */
extern const struct FM_MatteFilter FM_Matte_fourTaps;
enum { FM_MATTE_FOUR_TAPS_SIDE = 8192 };

struct FM_MatteInset {
    struct FM_crop_rect picture, window, photo;
    const struct FM_MatteFilter *filter;
    unsigned int up, down;      /* photo rows up - 1 .. 0 are drawn first, then rows down .. height - 1 */
};

/* False when the photo does not lie in the picture and in the window, a rectangle is empty or splits a pair, or the
 * filter refuses. */
bool FM_Matte_insetPlan(struct FM_crop_layout layout, const struct FM_MatteFilter *filter, struct FM_MatteInset *inset);

/* Directly after the plan: photo rows first .. end - 1 are drawn already, by somebody else, and the source rows that the
 * others need are still there. False, with no change, when the row that keeps its place is not among them. */
bool FM_Matte_insetResume(struct FM_MatteInset *inset, unsigned int first, unsigned int end);

/* The rows left: the photo's and the border's. */
unsigned int FM_Matte_insetSteps(const struct FM_MatteInset *inset);

/* The scratch memory of one picture, 8-byte aligned. */
size_t FM_Matte_insetScratch(const struct FM_MatteInset *inset);

/* Whether rows of `pitch` bytes from `pixels` on are aligned and hold the picture and the window. */
bool FM_Matte_insetFits(const struct FM_MatteInset *inset, const void *pixels, size_t pitch);

/* Once a picture, before its first step, with the whole picture there. */
void FM_Matte_insetBegin(const uint8_t *pixels, size_t pitch, const struct FM_MatteInset *inset, void *scratch);

/* Steps first .. first + count - 1 of FM_Matte_insetSteps, clipped to them. They run in ascending order, each once. */
void FM_Matte_insetRows(uint8_t *pixels, size_t pitch, const struct FM_MatteInset *inset, uint8_t luma,
                        void *scratch, unsigned int first, unsigned int count);

/* All of it in one call, with the plane and the scratch memory checked first. */
bool FM_Matte_inset(uint8_t *pixels, size_t bytes, size_t pitch, struct FM_crop_layout layout,
                    const struct FM_MatteFilter *filter, uint8_t luma, void *scratch, size_t scratch_bytes);

/* Where photo row `row` lies in the picture: the row's center, in 1/65536 source rows from the first one's center. */
uint32_t FM_Matte_insetSource(const struct FM_MatteInset *inset, unsigned int row);

/* The rows of rect in the border's color. */
void FM_Matte_insetFill(uint8_t *pixels, size_t pitch, struct FM_crop_rect rect, uint8_t luma);

#endif
