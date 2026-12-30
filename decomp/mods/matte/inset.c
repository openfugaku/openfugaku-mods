/* MATTE where the still pipeline fits the picture inside the border itself. */
#include "fm_event.h"
#include "fm_features.h"
#include "fm_picture_canvas.h"
#include "fm_still_shape.h"
#include "inset_choices.h"

#if FM_PICTURE_CANVAS_INSETS
volatile int FM_Matte_choice = FM_SAVED_MATTE;

static void select_matte(const struct FM_CaptureFormatsQuery *event)
{
    unsigned int index = __atomic_load_n(&FM_Matte_choice, __ATOMIC_RELAXED);
    if (index && index < MATTE_INSET_COUNT && !FM_FEATURE_HIDDEN()) {
        event->selection->matte_border = matte_inset_border(index);
        event->selection->matte_luma = matte_inset_luma(index);
    }
}

FM_ON(FM_CaptureFormatsQuery, select_matte);
#endif
