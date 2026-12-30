/* The editor's tools and settings: each as one integer of the edit, with its range, choices and text. */
#ifndef FM_FOCAL_EDITOR_VALUES_H
#define FM_FOCAL_EDITOR_VALUES_H

#include "editor_model.h"

enum { T_LOOK, T_LIGHT, T_COLOR, T_DETAIL, T_CROP, T_ADV, T_RECIPE, T_VARS, T_COUNT };
enum { P_FILM, P_LUT, P_LUT_AMOUNT, P_GRAIN, P_HALATION, P_MIST, P_LEAKS, P_VIGNETTE };
enum { P_PUSH, P_DR, P_HIGHLIGHT, P_SHADOW, P_ROLLOFF, P_CLARITY };
enum { P_WB, P_KELVIN, P_SHIFT, P_COLOR, P_CHROME, P_FX_BLUE, P_SHIFT_B /* SHIFT's second axis, no cell */ };
enum { P_SHARPNESS, P_NR, P_SKIN, P_LMO };
enum { P_ASPECT, P_ZOOM, P_PAN_X, P_PAN_Y, P_ANGLE, P_ROTATE, P_MIRROR };
enum { P_CURVE, P_MIX, P_GRADE };
enum { R_PRESET, R_NEW, R_LOAD, R_SAVE };
enum { V_VARIANT, V_COMPARE, V_UNDO, V_REDO, V_REVERT };
enum { P_MAX = 8 };

enum { WB_KEYS = 12, WB_PICK_POS = WB_KEYS };       /* PICK ends the WB strip */
enum { WB_KEY_AUTO = 0, WB_KEY_KELVIN = 8, WB_KEY_UNDERWATER = 7, KELVIN_STEPS = 31 };

enum param_format { F_SIGNED, F_CHOICE, F_THIRDS, F_HALF, F_ANGLE, F_PERCENT, F_KELVIN, F_SHIFT, F_OPEN, F_ACTION };

struct param {
    const char *name, *short_name;
    int16_t min, max, step;
    uint8_t format;             /* enum param_format */
    uint8_t meta;               /* acts on the session: never an edit */
    const char *const *choices; /* 0: FM_EditorValues_choice asks the camera's lists */
    const char *const *short_choices;
    uint32_t icon;
    const char *label;          /* F_OPEN, F_ACTION: the bar's word */
};

struct tool {
    const char *name;
    const struct param *params;
    uint8_t count;
};
extern const struct tool FM_EditorTools[T_COUNT];

/* Options of HALATION, MIST and LEAKS (fx 0..2), at most two each. */
struct fx_option {
    const char *name;
    const char *const *choices;
    uint8_t count;
    uint32_t icon;
};
extern const struct fx_option FM_EditorFxOptions[3][2];

/* The setting with the range this card and photo give it. */
struct param FM_EditorValues_param(const struct FM_EditorModel *m, int t, int p);
/* Over live view: no CROP, and no ADVANCED while live view cannot show it. */
int FM_EditorValues_toolShown(const struct FM_EditorModel *m, int t);
const char *FM_EditorValues_toolName(const struct FM_EditorModel *m, int t);
/* 0: the card has nothing that develops it. */
int FM_EditorValues_visible(const struct FM_EditorModel *m, int t, int p);
/* Over live view: 1 when the picture on screen does not show this setting, only the photo does. */
int FM_EditorValues_notPreviewed(const struct FM_EditorModel *m, int t, int p);
int FM_EditorValues_get(const struct FM_EditorModel *m, const struct FM_EditorSnapshot *s, int t, int p);
void FM_EditorValues_set(const struct FM_EditorModel *m, struct FM_EditorSnapshot *s, int t, int p, int v);
/* Back to as shot, exactly. */
void FM_EditorValues_reset(const struct FM_EditorModel *m, struct FM_EditorSnapshot *s, int t, int p);
int FM_EditorValues_changed(const struct FM_EditorModel *m, const struct FM_EditorSnapshot *s, int t, int p);
const char *FM_EditorValues_choice(const struct FM_EditorModel *m, int t, int p, int v, int compact);
/* The film badge stock prints, or 0. */
const char *FM_EditorValues_filmBadge(const struct FM_EditorModel *m, int v);
void FM_EditorValues_format(const struct FM_EditorModel *m, const struct FM_EditorSnapshot *s,
                            char *out, unsigned int size, int t, int p, int v, int compact);

uint8_t *FM_EditorValues_fx(struct FM_EditorSnapshot *s, int fx, int option);
/* COLOR TEMP's step for the edit's WB: its own for KELVIN, else the preset's. */
int FM_EditorValues_kelvin(const struct FM_EditorModel *m, const struct FM_EditorSnapshot *s);
/* COLOR TEMP was changed: WB becomes KELVIN at the preset's temperature, its tint moves into WB SHIFT. */
void FM_EditorValues_takeKelvin(const struct FM_EditorModel *m, struct FM_EditorSnapshot *s);
int FM_EditorValues_kelvinOf(int step);

enum { FM_ED_PRESETS = 7 };
const char *FM_EditorValues_presetName(const struct FM_EditorModel *m, int index, int compact);
/* The card's recipes as the list shows them after the presets: those in C1..C7 first, in slot order,
 * then the others by name.
 * recipeAt gives the item of a rank (0..), recipeRank the rank of an item; -1 for one there is not. */
int FM_EditorValues_recipeAt(const struct FM_EditorModel *m, int rank);
int FM_EditorValues_recipeRank(const struct FM_EditorModel *m, int item);
enum { FM_ED_TYPED_NAME_MAX = 20 };     /* a name typed in the editor */
/* The name offered for a new recipe: the first "RECIPE nn" no recipe has. */
void FM_EditorValues_newRecipeName(const struct FM_EditorModel *m, char out[FM_ED_TYPED_NAME_MAX + 1]);
void FM_EditorValues_preset(const struct FM_EditorModel *m, struct FM_EditorSnapshot *s, int index);
/* Every value of an edit to and from a saved recipe. unpack returns 0, changing nothing, for a recipe it
 * cannot read; a film or LUT this card lacks develops as PROVIA or no LUT, sets *no_film, and pack
 * writes it again. */
void FM_EditorValues_pack(const struct FM_EditorModel *m, const struct FM_EditorSnapshot *s,
                          struct FM_EditorRecipe *r);
int FM_EditorValues_unpack(const struct FM_EditorModel *m, const struct FM_EditorRecipe *r,
                           struct FM_EditorSnapshot *s, int *no_film);

enum FM_EditorCompat {
    FM_ED_COMPAT_STOCK,
    FM_ED_COMPAT_FUJIMOD,
    FM_ED_COMPAT_PLUS_FILM,
    FM_ED_COMPAT_PLUS_LUT,
    FM_ED_COMPAT_MISSING_FILM,
    FM_ED_COMPAT_MISSING_LUT,
};
int FM_EditorValues_compatTier(const struct FM_EditorModel *m, const struct FM_EditorSnapshot *s);
const char *FM_EditorValues_compatLabel(int tier);
/* "ISP" when the active look runs in hardware ISP stages, "LUT" when it needs a table or user LUT. */
const char *FM_EditorValues_saveFilmWord(const struct FM_EditorModel *m);

/* %s %c %d %+d %u %0Nu %%: the page's text without the C library. */
void FM_EditorText_format(char *out, unsigned int size, const char *format, ...)
    __attribute__((format(printf, 3, 4)));

#endif
