/* Only the interactive LUT INFO/picker pages change these settings. */
#include "../include/fm_lut_engine.h"
#include "render_settings.h"

int FM_LutEngine_setPreviewFull(int full)
{
    if (!lut_engine_settings_ready) return -16;
    settings_lut_preview_t choice = full ? SETTINGS_LUT_PREVIEW_FULL : SETTINGS_LUT_PREVIEW_STANDARD;
    if (lut_engine_settings.preview != choice) {
        lut_engine_settings.preview = choice;
        lut_engine_sync_preview_choice();
        lut_engine_save_needed = 1;
        lut_engine_post_step();
    }
    return 0;
}

int FM_LutEngine_setStillMax(int max)
{
    if (!lut_engine_settings_ready) return -16;
    bool choice = max != 0;
    if (lut_engine_settings.still_max != choice) {
        lut_engine_settings.still_max = choice;
        __atomic_store_n(&lut_engine_max_still_precision, choice, __ATOMIC_RELAXED);
        lut_engine_save_needed = 1;
        lut_engine_post_step();
    }
    return 0;
}
