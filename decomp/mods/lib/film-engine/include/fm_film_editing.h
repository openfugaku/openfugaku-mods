#ifndef FM_FILM_EDITING_H
#define FM_FILM_EDITING_H

#include <stdint.h>
#include "fm_film_engine.h"

/* For an editor of the camera's own color and tone stages: what stock gave them for live view, and the values being
 * edited in place of the selected film's. X-Processor Pro has it, where live view's build is known. */

/* The stock values of the last live build, before any film or grade of a mod. film_value is the stored stock film they
 * belong to: the film an added or SD card film is based on, when one is selected. Stock films have one curve. */
struct FM_FilmIspSnapshot {
    uint8_t valid;
    uint8_t film_value;
    uint8_t luma_on;
    short matrix[9];
    short chroma[4];
    uint8_t bounds[4];
    short corrections[5];
    uint16_t gains[5];
    uint16_t points[28];
};
/* 1 when every stage's values were seen for one stock film; otherwise zeroes *out and returns 0. */
int FM_FilmIsp_liveSnapshot(struct FM_FilmIspSnapshot *out);

/* Live view alone develops with this look's recipe, copied here, until it is cleared (or set to 0); a photo never does.
 * With preview_with_recipe 0 the active grade is left out of live view meanwhile. FM_FilmEngine_refresh shows it. */
void FM_FilmIsp_setEditorOverride(const FM_FilmLook *look, int preview_with_recipe);
void FM_FilmIsp_clearEditorOverride(void);

#endif
