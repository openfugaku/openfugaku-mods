/* The recipe editor's rows: the image settings a recipe holds, in the
 * X100VI's IMAGE QUALITY SETTING order, read from and written to a store. Stock settings are actions (lib/actions); a mod's setting is a
 * custom setting (lib/custom-settings) and has rows only while custom
 * settings control it. Changes take effect at once; accept keeps them,
 * cancel puts back what the editor opened with. */
#ifndef FM_RECIPE_EDITOR_H
#define FM_RECIPE_EDITOR_H

#include <stdint.h>

#include "fm_action.h"
#include "fm_menu.h"
/* Custom settings are weak references: the header only, not the library. */
#include "../../custom-settings/include/fm_custom_setting.h"

#define FM_RECIPE_EDITOR_ROWS 32

enum FM_RecipeRowKind {
    FM_RecipeRow_CHOICES, /* named choices */
    FM_RecipeRow_SCALE,   /* signed steps */
    FM_RecipeRow_SWITCH,  /* a short set of on/off options */
};

enum FM_RecipeRowSource {
    FM_RecipeRow_ACTION,
    FM_RecipeRow_CUSTOM,
};

struct FM_RecipeRow {
    uint8_t source;     /* enum FM_RecipeRowSource */
    uint8_t kind;       /* enum FM_RecipeRowKind */
    uint8_t continues;  /* the same setting as the row above */
    uint8_t setting;    /* CUSTOM: the custom setting */
    uint8_t value;      /* CUSTOM: the carried value (enum fm_custom_value_id) */
    uint8_t reverse;    /* the action lists this scale from high to low */
    uint8_t owed;       /* the camera refused `wanted`; ask again */
    FM_MenuId menu_node; /* the menu node that names and describes this row */
    FM_ActionId action; /* the menu node's action */
    uint16_t count;     /* choices or steps */
    uint16_t current;   /* by place, 0 to count - 1 */
    uint16_t opened;    /* what the editor opened with */
    uint16_t zero;      /* a scale's place that means no change */
    uint16_t wanted;    /* the place last asked for */
    uint16_t kept;      /* A's place, once FM_RecipeEditor_keep has run */
    int16_t minimum;    /* CUSTOM: the value at place 0 */
    struct FM_Icon icon;
};

/* The body selects the row page. Its menu nodes own row order, labels,
 * artwork, and status. The body only resolves stock text resources and
 * exceptional numeric values whose captions do not expose their steps. */
struct FM_RecipeEditorHost {
    FM_MenuId rows_page;
    /* Write `text` as UTF-8 into `out` (`size` bytes, terminated). */
    void (*text)(const struct FM_Text *text, char *out, unsigned int size);
    /* A numeric value whose stock caption does not express the step. */
    int (*whole_step)(FM_ActionId action, unsigned int count, unsigned int index, int *out);
};

/* A position is in the column's display order. A read of -1 has no value.
 * A write reports success once the store owns the change, even when its
 * persistence is asynchronous. The title stays valid until close. */
struct FM_RecipeEditorStore {
    int (*read)(void *context, const struct FM_RecipeRow *row);
    int (*write)(void *context, const struct FM_RecipeRow *row, unsigned int position);
    void (*close)(void *context, int keep);
    void *context;
    const char *title;
};

struct FM_RecipeEditor {
    const struct FM_RecipeEditorHost *host;
    struct FM_RecipeEditorStore store;
    unsigned int count;
    /* rows[count], rows[count + 1]: WB SHIFT's red and blue, shown inside
     * the WHITE BALANCE row `shift_of` (-1: the body has no WB SHIFT). */
    int shift_of;
    uint8_t has_kept; /* A is kept: rows' `kept` hold its values */
    struct FM_RecipeRow rows[FM_RECIPE_EDITOR_ROWS + 2];
    struct FM_CustomSnapshot opened_custom; /* what cancel puts back */
};

/* Whether the page contains an enabled value with the named action. */
int FM_RecipeEditor_hasAction(FM_MenuId rows_page, const char *name);
/* The carried custom value for an action, or -1 when it is not carried. */
int FM_RecipeEditor_valueForAction(FM_ActionId action);

/* Find the rows the camera has and read their values; what they hold now
 * becomes what cancel puts back. */
void FM_RecipeEditor_open(struct FM_RecipeEditor *editor,
                          const struct FM_RecipeEditorHost *host,
                          const struct FM_RecipeEditorStore *store);

/* Translate between column positions and the action provider's keys. */
int FM_RecipeEditor_option(const struct FM_RecipeRow *row, unsigned int position,
                           struct FM_ActionOption *option);
int FM_RecipeEditor_position(const struct FM_RecipeRow *row, uint32_t key);
/* Read every row's value again (after a change from elsewhere). */
void FM_RecipeEditor_read(struct FM_RecipeEditor *editor);
/* Set row `row` to place `value`. 0 when the camera refused it now; the row
 * is then owed and FM_RecipeEditor_settle asks again. */
int FM_RecipeEditor_set(struct FM_RecipeEditor *editor, unsigned int row, unsigned int value);
/* Ask again for what the camera refused. Nonzero while anything is owed. */
int FM_RecipeEditor_settle(struct FM_RecipeEditor *editor);
/* Compare: keep every row's current value as A. A's values change only
 * through FM_RecipeEditor_setKept; the camera keeps showing the current
 * ones. */
void FM_RecipeEditor_keep(struct FM_RecipeEditor *editor);
int FM_RecipeEditor_setKept(struct FM_RecipeEditor *editor, unsigned int row, unsigned int value);
/* Compare: have the camera show A (`kept`) or B. Only rows the camera holds
 * otherwise are written, and the rows keep their values: current stays B's. Returns 0
 * while the camera refuses a write; call it again. */
int FM_RecipeEditor_show(struct FM_RecipeEditor *editor, int kept);
/* Keep the changes: custom settings save theirs. */
void FM_RecipeEditor_accept(struct FM_RecipeEditor *editor);
/* Put back every row that changed. Nonzero while the camera still refuses
 * some of it: keep calling FM_RecipeEditor_settle until it returns 0. */
int FM_RecipeEditor_cancel(struct FM_RecipeEditor *editor);

/* Row `row`'s choice or step `index`: its caption and optional artwork.
 * A stock scale step's caption is its signed number. */
int FM_RecipeEditor_choice(const struct FM_RecipeEditor *editor, unsigned int row,
                           unsigned int index, char *name, unsigned int size,
                           struct FM_Icon *artwork);

/* WB SHIFT's red and blue, each -9 to +9 as the camera's grid shows them.
 * 0 when the body has no WB SHIFT. */
int FM_RecipeEditor_shift(const struct FM_RecipeEditor *editor, int *red, int *blue);
/* Set WB SHIFT; as FM_RecipeEditor_set, 0 when the camera refused it now. */
int FM_RecipeEditor_setShift(struct FM_RecipeEditor *editor, int red, int blue);
/* Move WB SHIFT by red and blue steps from the place last asked for; a step
 * off the grid moves nothing. Returns as FM_RecipeEditor_setShift. */
int FM_RecipeEditor_stepShift(struct FM_RecipeEditor *editor, int red, int blue);

/* What names row `row` and its current value in full: the menu row's
 * label, the value's caption and the value's note (the stock description),
 * each empty when there is none. */
struct FM_RecipeRowText {
    char name[48];
    char value[48];
    char note[200];
};
int FM_RecipeEditor_text(const struct FM_RecipeEditor *editor, unsigned int row,
                         struct FM_RecipeRowText *out);

#endif
