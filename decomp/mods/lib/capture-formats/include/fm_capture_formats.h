#ifndef FM_CAPTURE_FORMATS_H
#define FM_CAPTURE_FORMATS_H

#include "fm_aspect_presets.h"

/* Row numbers are local to the selector. The settings service saves proportions. */
#define FM_CAPTURE_ENUM(w, h, ...) FM_CAPTURE_##w##_##h,
enum {
    FM_CAPTURE_OFF,
    FM_ASPECT_CATALOG(FM_CAPTURE_ENUM)
    FM_CAPTURE_CUSTOM,
    FM_SURROUND_AUTO_ASPECT,
    FM_CUSTOM_WIDTH = 220, FM_CUSTOM_HEIGHT = 100
};
#undef FM_CAPTURE_ENUM
int FM_CaptureFormats_select(unsigned int index);
int FM_CaptureFormats_editCustom(const unsigned short pair[2]);
int FM_CaptureFormats_canEditCustom(const unsigned short pair[2]);
void FM_CaptureFormats_bindSelection(volatile int *value);

#define FM_CAPTURE_ASPECT_CHOICE(w, h, label, key, name, optional) {label, FM_CAPTURE_##w##_##h, 0, key},
#define FM_CAPTURE_CHOICES \
    FM_ASPECT_CATALOG(FM_CAPTURE_ASPECT_CHOICE) \
    {"CUSTOM", FM_CAPTURE_CUSTOM, 0, "custom"},

/* Read both sides in one snapshot, including the boot override for CUSTOM. */
int FM_CaptureFormats_aspect(unsigned int index, unsigned short pair[2]);
void FM_CaptureFormats_custom(const unsigned short pair[2]);

#define FM_CAPTURE_ZOOMS(X) \
    X(0, 100, "1.00x", "1-00x") \
    X(1, 125, "1.25x", "1-25x") \
    X(2, 140, "1.40x", "1-40x") \
    X(3, 160, "1.60x", "1-60x") \
    X(4, 200, "2.00x", "2-00x")

#define FM_CAPTURE_ZOOM_FACTOR(index, factor, label, key) [index] = factor,
#define FM_CAPTURE_ZOOM_CHOICE(index, factor, label, key) [index] = {label, index, 0, key},

#endif
