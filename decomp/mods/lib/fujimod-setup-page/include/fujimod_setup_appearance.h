/* FUJIMOD SET-UP's appearance section: three swatch choices and the
 * background. Consumers read the values through these runtime symbols.
 *
 * BACKGROUND COLOR is BLACK, GRAY, one of the hues, or one of the muted
 * hues: FUJIMOD_SETUP_APPEARANCE_BLACK, _GRAY, 0 to _HUES - 1, then _HUES to
 * _TINTS - 1 in the same hue order. */
#ifndef FUJIMOD_SETUP_APPEARANCE_H
#define FUJIMOD_SETUP_APPEARANCE_H

#include "x70_settings.h"

#define FUJIMOD_SETUP_APPEARANCE_SWATCHES 12
#define FUJIMOD_SETUP_APPEARANCE_HUES 24
#define FUJIMOD_SETUP_APPEARANCE_TINTS (2 * FUJIMOD_SETUP_APPEARANCE_HUES)
#define FUJIMOD_SETUP_APPEARANCE_GRAY (-1)
#define FUJIMOD_SETUP_APPEARANCE_BLACK (-2)

/* The swatches the themes' own accents stand for. */
#define FUJIMOD_SETUP_APPEARANCE_REC_DEFAULT 0
#define FUJIMOD_SETUP_APPEARANCE_SETUP_DEFAULT 5
#define FUJIMOD_SETUP_APPEARANCE_PLAY_DEFAULT 3

extern struct x70_settings_file fujimod_setup_appearance_settings;
extern volatile int fujimod_setup_appearance_rec;
extern volatile int fujimod_setup_appearance_setup;
extern volatile int fujimod_setup_appearance_play;
extern volatile int fujimod_setup_appearance_background;
/* THEME (enum Focal_LookTheme) and TEXT SIZE (enum Focal_LookSize), read by
 * the bodies whose screens take their theme from focalized-ui/fm_look.h. */
extern volatile int fujimod_setup_appearance_theme;
extern volatile int fujimod_setup_appearance_text_size;

#endif
