#ifndef LUT_ENGINE_RENDER_SETTINGS_H
#define LUT_ENGINE_RENDER_SETTINGS_H

#include "lut.generated.h"
#include "../include/fm_lut_engine.h"

extern settings_lut_t lut_engine_settings;
extern unsigned int lut_engine_max_still_precision;
extern unsigned int lut_engine_opacity_effective;

/* The UI task owns these. Still workers only read the atomic precision/opacity. */
extern unsigned int lut_engine_settings_ready, lut_engine_save_needed;
void lut_engine_post_step(void);
void lut_engine_sync_preview_choice(void);
void lut_engine_refresh_opacity(void);
int lut_engine_parse_override(const char *entry, const char *path, unsigned int *opacity_out);

/* Steps of five from FM_LUT_OPACITY_MIN: a LUT at zero would look switched
 * off while it still locks the film settings. Cards written before the floor
 * can hold smaller values. */
static inline unsigned int lut_engine_clamp_opacity(unsigned int percent)
{
    if (percent >= 100u) return 100u;
    if (percent <= FM_LUT_OPACITY_MIN) return FM_LUT_OPACITY_MIN;
    return ((percent + 2u) / 5u) * 5u;
}

#endif
