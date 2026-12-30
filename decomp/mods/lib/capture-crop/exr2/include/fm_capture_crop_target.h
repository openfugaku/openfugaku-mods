#ifndef FM_CAPTURE_CROP_TARGET_H
#define FM_CAPTURE_CROP_TARGET_H
#include "fm_capture_crop.h"
/* X70 and X-E2S RAF active image (record 0x111), not the full sensor mosaic. */
#define FM_CAPTURE_CROP_WIDTH 4896u
#define FM_CAPTURE_CROP_HEIGHT 3264u
void FM_capture_crop_current(struct FM_capture_crop *capture);
/* DIGITAL CROP's factor in hundredths (100: none): the part of the crop the
 * capture pixels do not already have, unlike the stock teleconverter's. */
unsigned int FM_capture_crop_digital_zoom(void);
/* 1 when a picture with a RAW file records the stock teleconverter's window. */
int FM_capture_crop_raw_enabled(void);
#endif
