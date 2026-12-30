#include "fm_capture_formats.h"
#include "fm_features.h"
#include "fm_capture_geometry.h"
#include "../include/fm_mod_declarations.h"

FM_FEATURE("DIGITAL CROP");
/* The menu writes the choice on one core and the capture path reads it on the
 * other, which also writes counters in the same cached lines. A choice held
 * only in a cached line can be lost to the other core's stale copy (the
 * X-E2S kept 1.40x after OK on OFF, with the apply recorded). */
X70_SHARED volatile int FM_DigitalCrop_choice = FM_DIGITAL_CROP;

static void select_zoom(const struct FM_CaptureFormatsQuery *event)
{
    static const unsigned int factors[] = {FM_CAPTURE_ZOOMS(FM_CAPTURE_ZOOM_FACTOR)};
    unsigned int index = (unsigned int)FM_DigitalCrop_choice;
    if (index && index < sizeof factors / sizeof factors[0] && !FM_FEATURE_HIDDEN())
        event->selection->zoom = factors[index];
}

FM_ON(FM_CaptureFormatsQuery, select_zoom);
