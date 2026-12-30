/* X-Processor 5 burst state (NOTES.md): two counters the recorder keeps in RAM,
 * the drive, speed, shutter and crop in use, and three settings through stock's
 * getter. Nothing is written or hooked. */
#include "api.h"
#include "burst.h"

/* Setting ids of X-H2S 7.30. Another firmware numbers them differently. */
enum {
    SETTING_QUALITY = 1647,
    SETTING_RAW_COMPRESSION = 2092,
    SETTING_JPEG_OR_HEIF = 2094,
};

static int setting(int id)
{
    return ui_setting_get_current_profile_value(id, 0);
}

int FM_CaptureSequence_burst(struct FM_CaptureBurst *out)
{
    const struct FM_CaptureSequenceXp5_Stock stock = {
        .waiting = record_current_capture_total,
        .taken = record_current_shot_number,
        .quality = setting(SETTING_QUALITY),
        .compression = setting(SETTING_RAW_COMPRESSION),
        .heif = setting(SETTING_JPEG_OR_HEIF),
        .shutter = (int)ui_input_shutter_type,
        .drive = (int)ui_input_continuous_mode,
        .speed = (int)ui_input_rec_fps,
        .crop = (int)ui_input_rec_crop_mode,
    };
    return FM_CaptureSequenceXp5_decode(&stock, out);
}
