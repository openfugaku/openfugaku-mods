#ifndef FM_STILL_COLOR_H
#define FM_STILL_COLOR_H

#include "fm_still_feature.h"

/* The darkening of saturated colors (lib/color-chrome). Its rows are the same
 * everywhere; where the tables live between pictures and when they are built
 * is each generation's: EXR II keeps them in spare memory and shares the rows
 * with core 1, X-Processor Pro builds them in the run's own memory or, with
 * X-Processor 4, on stock's heap while a look needs them. FM_STILL_HAS_COLOR
 * is 1 on the generations with the pass, and there the feature declares it:
 *     FM_STILL_COLOR(color_chrome, OWNER, latch, wanted);
 * and its latch answers with the look of a shot. */
typedef struct {
    /* As lib/color-chrome's setting numbers them (x70_color_chrome_setting.h). */
    unsigned int bank, family;
    int effect, blue;
} FM_StillColorLook;

extern const FM_StillPass FM_StillColorPass;

#define FM_STILL_COLOR(name, feature, latched, want) \
    FM_STILL_PASS(name, feature, FM_LOOK_COLOR, .pass = &FM_StillColorPass, .latch = (latched), .wanted = (want), \
                  FM_STILL_COLOR_MEMORY); \
    FM_STILL_COLOR_ALSO(name)

/* The last question of a latch: whether this picture can take the pass. No
 * when an earlier encode already has it, or a film's table holds the look. */
bool FM_StillColorTakes(const FM_StillShot *);

/* The look the user's settings and the last film make, after every change,
 * from any task: a generation that keeps tables builds or returns them. */
void FM_StillColorChosen(const FM_StillColorLook *);

/* FM_STILL_HAS_COLOR.
 * FM_STILL_COLOR_MEMORY and FM_STILL_COLOR_ALSO: what the generation adds to
 * the declaration.
 * FM_STILL_COLOR_STOCK_EFFECT: 1 when the camera has COLOR CHROME EFFECT of
 * its own, and only FX BLUE is the pass's.
 * FM_STILL_COLOR_FILM_LOOKS: 1 when FM_StillFilmOf(NULL) answers, so a film's
 * own levels can show in the menu.
 * FM_STILL_COLOR_PREVIEWS: 1 when a look shown only for a while is announced
 * with FM_StillColorChosen too; 0 where the tables stay as they are and a shot
 * of the preview makes its own.
 * FM_STILL_COLOR_LIVE_VIEW: 1 when live view shows the look
 * (lib/live-view-looks).
 * FM_STILL_COLOR_CONVERTS: 1 when a RAW CONVERSION has levels of its own, and
 * a picture those it was shot with: the three functions below. */
#ifndef FM_STILL_COLOR_MEMORY_H
#include "target/fm_still_color_memory.h"
#endif

#if FM_STILL_HAS_COLOR && FM_STILL_COLOR_CONVERTS
/* The levels kept with this picture; false when it has none. */
bool FM_StillColorRecorded(const FM_StillShot *, int *effect, int *blue);
/* The levels of the open RAW CONVERSION. */
void FM_StillColorConversion(int *effect, int *blue);
void FM_StillColorSetConversion(int effect, int blue);
#endif

#endif
