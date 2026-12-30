/* Which drawn effects a photo has, or had left off as one of a series, in its MakerNote (fm_picture_effects.h). */
#include "fm_event.h"
#include "fm_picture_effects.h"
#include "x70_makernote.h"

static struct x70_makernote_tag maker_tag = {0, FM_PICTURE_EFFECTS_TAG, X70_MAKERNOTE_LONG, FM_PictureEffects_value};

static void register_tag(void)
{
    (void)x70_makernote_add(&maker_tag);
}
FM_ON(FM_BootSettings, register_tag);
