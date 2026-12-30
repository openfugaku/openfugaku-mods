/* Exposure follows the photo's aspect-ratio crop (the X70's lib/metering
 * frame fold on the X-T20 AE grid).
 *
 * The X-T20 capture worker reads the 16x16 AE grid cell by cell through
 * metering_read_bounded_log_cell; stock then clamps each value and the
 * processor averages the ring. The X70's metering.c folds every cell toward
 * the average of the cells inside the current aspect crop (26/256 of the
 * outside difference kept), so the crop dominates the exposure without
 * discarding the edges. Here the same fold runs on the primary grid read:
 * the cell values the ring sees are the folded ones, which is exactly the
 * stock AE input. Stock places the grid on the digital teleconverter's
 * window, so the zoom is left out and the crop is taken in a 3:2 frame.
 *
 * The crop comes from FM_capture_crop_current, which the aspect-ratio mod
 * provides on bodies that support added ratios (weak here: a card without it
 * keeps stock metering). FRAME_WIDTH x FRAME_HEIGHT is the 3:2 L picture
 * (lib/picture-shape/xpp/still-crop/still_crop.c sizes[0], 6000x4000); the shares depend only on
 * the ratio, so any 3:2 frame gives the same weights.
 *
 * The reference comes from the previous job's unchanged cells: a cell's own
 * folded value must not feed the average it is folded toward. */
#include "fm_capture_crop.h"
#include "FM_metering_xpp.h"

#define FRAME_WIDTH 6000u
#define FRAME_HEIGHT 4000u
#define FRAME_OUTSIDE_Q8 26

void FM_capture_crop_current(struct FM_capture_crop *capture) __attribute__((weak));

static unsigned short frame_column[16], frame_row[16];
static struct FM_crop_rectangle frame_crop;
static unsigned int framed, frame_reference_valid, frame_weight;
static int frame_reference;
static long long frame_sum;
/* Probe: 0 crops set, 1 grid jobs folded, 2 last corner share (Q8), 3 last
 * center share, 4 reference, 5 folded cells. Tests read it; nothing else does. */
volatile unsigned int FM_metering_xpp_frame_probe[6];

/* The share, in 1/256, of [start,end) that lies inside [left,right). */
static unsigned int frame_share(unsigned int start, unsigned int end, unsigned int left, unsigned int right)
{
    unsigned int low = start > left ? start : left, high = end < right ? end : right;
    return high > low ? ((high - low) * 256u + (end - start) / 2) / (end - start) : 0;
}

/* Called at the start of a job's grid read. Recomputes the shares only when
 * the crop changed, and clears the reference so the first job after a crop
 * change is not folded (its own cells would be the reference). */
void FM_metering_xpp_frame_update(void)
{
    struct FM_capture_crop capture;
    struct FM_crop_rectangle crop;
    unsigned int i;
    if (!&FM_capture_crop_current) return;
    FM_capture_crop_current(&capture);
    capture.zoom_numerator = capture.zoom_denominator = 1;
    if (!FM_capture_crop_bounds(&capture, FRAME_WIDTH, FRAME_HEIGHT, &crop)) {
        framed = 0;
        frame_reference_valid = 0;
        return;
    }
    ++FM_metering_xpp_frame_probe[1];
    if (framed && crop.left == frame_crop.left && crop.top == frame_crop.top &&
        crop.right == frame_crop.right && crop.bottom == frame_crop.bottom) return;
    for (i = 0; i < 16; ++i) {
        frame_column[i] = (unsigned short)frame_share(i * FRAME_WIDTH / 16, (i + 1) * FRAME_WIDTH / 16,
                                                      crop.left, crop.right);
        frame_row[i] = (unsigned short)frame_share(i * FRAME_HEIGHT / 16, (i + 1) * FRAME_HEIGHT / 16,
                                                   crop.top, crop.bottom);
    }
    frame_crop = crop;
    frame_reference_valid = 0;
    framed = 1;
    ++FM_metering_xpp_frame_probe[0];
    FM_metering_xpp_frame_probe[2] = frame_column[0] * frame_row[0] >> 8;
    FM_metering_xpp_frame_probe[3] = frame_column[8] * frame_row[8] >> 8;
}

/* Fold one zone toward the crop's average by its share outside the crop.
 * value is in the job's frame; offset converts to the retained raw frame. */
void FM_metering_xpp_frame_cell(short *value, unsigned int cell, int offset)
{
    unsigned int share;
    if (!framed) return;
    share = frame_column[cell & 15] * frame_row[cell >> 4] >> 8;
    if (cell == 0) {
        frame_sum = 0;
        frame_weight = 0;
    }
    frame_sum += (long long)share * (*value + offset);
    frame_weight += share;
    if (share < 256 && frame_reference_valid) {
        int reference = frame_reference - offset;
        int keep = (int)share + (int)((256u - share) * FRAME_OUTSIDE_Q8 >> 8);
        *value = (short)(reference + keep * (*value - reference) / 256);
        ++FM_metering_xpp_frame_probe[5];
    }
    if (cell == 255 && frame_weight) {
        frame_reference = (int)frame_sum / (int)frame_weight;
        frame_reference_valid = 1;
        FM_metering_xpp_frame_probe[4] = (unsigned int)(unsigned short)frame_reference;
    }
}
