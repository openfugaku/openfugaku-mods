#ifndef FM_FILM_EDIT_H
#define FM_FILM_EDIT_H

/* What a film editor does to a recipe, without a screen. The units are the EXR
 * II film stage's (fm_film_recipe_data.h). */
#include "fm_film_recipe_data.h"

/* The parts of a recipe that are copied and compared as one. */
enum FM_FilmGroup {
    FM_FILM_GROUP_CURVE,                /* the tone curve and its gain table */
    FM_FILM_GROUP_MATRIX,
    FM_FILM_GROUP_CHROMA,
    FM_FILM_GROUP_LUMA,                 /* the five brightness bands */
    FM_FILM_GROUPS
};

/* The five editor tools group recipe inputs for source copying and change
 * indicators. COLOR MIX and CHANNELS are separate factors of matrix. */
enum focal_film_editor_group {
    FILM_EDITOR_GROUP_CURVE = FM_FILM_GROUP_CURVE,
    FILM_EDITOR_GROUP_MIX = FM_FILM_GROUP_MATRIX,
    FILM_EDITOR_GROUP_COLOR = FM_FILM_GROUP_CHROMA,
    FILM_EDITOR_GROUP_TONE = FM_FILM_GROUP_LUMA,
    FILM_EDITOR_GROUP_CHANNELS = FM_FILM_GROUPS,
    FILM_EDITOR_GROUP_COUNT = FM_FILM_GROUPS + 1,
};

enum focal_film_editor_control {
    FILM_CONTROL_CURVE_LINKED_POINT,
    FILM_CONTROL_CURVE_FREE_POINT,
    FILM_CONTROL_COLOR_SATURATION,
    FILM_CONTROL_COLOR_HUE,
    FILM_CONTROL_COLOR_WARMTH,
    FILM_CONTROL_MIX_HUE,
    FILM_CONTROL_MIX_SATURATION,
    FILM_CONTROL_TONE_BAND_SATURATION,
    FILM_CONTROL_TONE_BAND_SHIFT,
    FILM_CONTROL_TONE_EDGE,
    FILM_CONTROL_CHANNEL_RED,
    FILM_CONTROL_CHANNEL_BLUE,
    /* NUMBERS: a cell of COLOR's 2 by 2 or COLOR MIX's 3 by 3 matrix, row by
     * row, relative to the neutral film, in hundredths. COLOR MIX's
     * diagonal follows its row so white stays white. */
    FILM_CONTROL_COLOR_CELL,
    FILM_CONTROL_MIX_CELL,
};

enum { FILM_CURVE_POINT_COUNT = 28 };
static inline unsigned int film_curve_knot(unsigned int point) { return (point + 1u) / 3u; }
static inline int film_curve_is_handle(unsigned int point) { return point % 3u != 0; }
/* A segment's width on the curve's 12-bit linear input: 2^exponent. */
static inline int film_curve_span(unsigned int exponent) { return 1 << (exponent > 12u ? 12u : exponent); }

/* The neutral profile of the recipe arithmetic: the X-T20 2.11 PROVIA
 * profile captured from native color publication with COLOR, HIGHLIGHT and
 * SHADOW 0 and DR100. It has the same values as the film-editor module's
 * FM_FilmEditor_provia and lives here so cards without that module still
 * derive a session film from PROVIA. */
extern const struct film_recipe FM_FilmEdit_provia;

void FM_FilmEdit_copyGroup(struct film_recipe *to, const struct film_recipe *from, int group);
int FM_FilmEdit_sameGroup(const struct film_recipe *a, const struct film_recipe *b, int group);
void FM_FilmEdit_tone(struct film_recipe *recipe, int shadows, int highlights);
void FM_FilmEdit_moveHandle(struct film_recipe *r, int handle, int delta);
void FM_FilmEdit_matrixCell(struct film_recipe *r, int cell, int delta);     /* white lock */
void FM_FilmEdit_saturation(struct film_recipe *r, int percent);
void FM_FilmEdit_rotate(struct film_recipe *r, int degrees);
/* Selection 0..4: the bands' boosts, 5..9 their saturations, 10..13 the edges. */
void FM_FilmEdit_luma(struct film_recipe *r, int selection, int step);
int FM_FilmEdit_chromaScale(const struct film_recipe *r);
int FM_FilmEdit_hueTenths(const struct film_recipe *r);
enum focal_film_editor_group focal_film_edit_control_group(enum focal_film_editor_control control);
int focal_film_edit_tool_equal(const struct film_recipe *a, const struct film_recipe *b,
                               enum focal_film_editor_group group);
void focal_film_edit_copy_tool(struct film_recipe *to, const struct film_recipe *from,
                               enum focal_film_editor_group group);
int focal_film_edit_set_value(struct film_recipe *recipe, enum focal_film_editor_control control,
                              unsigned int index, int value);
int focal_film_edit_value(const struct film_recipe *recipe, enum focal_film_editor_control control,
                          unsigned int index);
int focal_film_edit_adjust_value(struct film_recipe *recipe, enum focal_film_editor_control control,
                                 unsigned int index, int steps);
/* Whether every value a tool shows is the same in both recipes. */
int focal_film_edit_values_equal(const struct film_recipe *a, const struct film_recipe *b,
                                 enum focal_film_editor_group group);

/* The same controls with an explicit neutral profile (the X70 film editor's
 * film_sources[0]), so a film editor on another body keeps its own neutral. */
int focal_film_edit_set_value_with(struct film_recipe *recipe, const struct film_recipe *neutral,
                                   enum focal_film_editor_control control,
                                   unsigned int index, int value);
int focal_film_edit_value_with(const struct film_recipe *recipe, const struct film_recipe *neutral,
                               enum focal_film_editor_control control, unsigned int index);
int focal_film_edit_adjust_value_with(struct film_recipe *recipe, const struct film_recipe *neutral,
                                      enum focal_film_editor_control control,
                                      unsigned int index, int steps);
int focal_film_edit_values_equal_with(const struct film_recipe *a, const struct film_recipe *b,
                                      const struct film_recipe *neutral,
                                      enum focal_film_editor_group group);

#endif
