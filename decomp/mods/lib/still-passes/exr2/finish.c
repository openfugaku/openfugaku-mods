/* The effects over a finished photo: their settings in its MakerNote, and the passes that draw them over a combined one. */
#include "stock.h"
#include "fm_picture_effects.h"
#include "../include/fm_still_plane_rows.h"
#include "x70_core1_caches.h"
#include "fm_tasks.h"
#include "gen/still_passes_exr2_target.generated.h"
#include "target/fm_picture_metadata_port.h"

extern const FM_StillLink __start_fm_still_pass[], __stop_fm_still_pass[];

#if !FM_PICTURE_METADATA_NATIVE
#include "x70_makernote.h"

static struct x70_makernote_tag maker_tag = {0, FM_PICTURE_EFFECTS_TAG, X70_MAKERNOTE_LONG, FM_PictureEffects_value};

static void register_tag(void)
{
    (void)x70_makernote_add(&maker_tag);
}
FM_ON(FM_BootSettings, register_tag);
#endif

static void finish(const struct FM_PictureEffectsFinish *photo)
{
    const struct x70_still_plane plane = {
        .address = (unsigned int)photo->pixels, .width = photo->width, .height = photo->height, .pitch = photo->pitch,
        .window_width = photo->width, .window_height = photo->height, .saved_scale_q12 = 4096,
        .kept_width = photo->width, .kept_height = photo->height,
    };
    FM_StillShot shot = {
        .picture_id = plane.address & ~STILL_PASSES_EXR2_UNCACHED_ALIAS, .origin = FM_STILL_CAPTURE, .output = FM_STILL_JPEG,
        .drive = FM_STILL_SINGLE,
    };
    FM_TaskStanding standing;
    const bool deferred = FM_Tasks_defer(&standing); /* as run_passes does */
    /* As run_passes: FujiMod's own memory and the plane, by line. */
    FM_Core1Caches_drop();
    FM_StillPlaneRows_transfer((void *)(plane.address & ~STILL_PASSES_EXR2_UNCACHED_ALIAS), plane.height, plane.pitch,
                               FM_CACHES_CLEAN_INVALIDATE);
    for (const FM_StillLink *link = __start_fm_still_pass; link != __stop_fm_still_pass; ++link) {
        const FM_StillFeature *feature = link->feature;
        FM_StillExr2Done done;
        shot.settings = feature->combined && FM_StillVisible(feature) ? feature->combined(photo) : 0;
        if (shot.settings && !FM_StillExr2Run(&(FM_StillExr2Offer){
                .feature = feature, .plane = &plane, .shot = &shot, 
                .uncached_alias = STILL_PASSES_EXR2_UNCACHED_ALIAS}, &done)) {
            *photo->failed = 1;
            break;
        }
    }
    if (deferred)
        FM_Tasks_endDefer(&standing);
}
FM_ON(FM_PictureEffectsFinish, finish);
