#ifndef FM_ACTION_DECLARE_H
#define FM_ACTION_DECLARE_H

#include "fm_action.h"

/* Declaring an action (DESIGN.md, "Declaring actions and menus"). A mod
 * writes no provider: one provider serves every declared action.
 *
 *     static const struct FM_ActionChoiceDeclaration LightLeaks_colorChoices[] = {
 *         {"WARM", 0}, {"RED", 1}, {"RAINBOW", 2},
 *     };
 *     FM_ACTION(light_leaks_color,
 *         .label = "COLOR",
 *         .value = &LightLeaks_color,
 *         FM_CHOICES(LightLeaks_colorChoices),
 *         .changed = LightLeaks_colorChanged);
 *
 *     FM_ACTION(check_updates, .label = "CHECK FOR UPDATES", .run = Updates_check);
 *
 * An action whose options are only known while the camera runs names two
 * functions in place of the table; the variable then holds the option's key:
 *
 *     FM_ACTION(recipe, .label = "RECIPE", .value = &Recipes_current,
 *         .count = Recipes_count, .option = Recipes_option,
 *         .option_limit = 8);
 *
 * .option_limit is the most options the action ever lists: stock's menus
 * reserve room for that many, and the provider lists no more. Without it a
 * computed list reserves the maximum.
 *
 * A value that shows its effect while its picker is open declares a preview.
 * The picker calls FM_Action_preview with an option's key; the provider asks
 * the mod to show that option's value, and asks it to show its committed
 * value again through preview_end when the picker closes or an option is
 * applied:
 *
 *     FM_ACTION(movie_film_simulation, .label = "FILM SIMULATION",
 *         .read = MovieFilm_read, .write = MovieFilm_write,
 *         .count = MovieFilm_count, .option = MovieFilm_option,
 *         .preview = MovieFilm_preview, .preview_end = MovieFilm_previewEnd);
 *
 * FM_Action_preview(id, key) is refused for an action that declares no
 * preview and for an option that cannot be chosen now; FM_Action_preview(id,
 * FM_ACTION_NONE) ends a running preview and is always accepted. An apply
 * stores the value first and ends the preview after it, so preview_end must
 * not put back a value the apply stored (`changed` runs before it). One
 * preview runs at a time: previewing another option or another action ends
 * the one before it.
 *
 * The build numbers every declared action; the number is FM_ACTION_<name> in
 * the generated "fm_declarations.h". A row computed while the camera runs
 * names a declared action as FM_ACTION_<name>, like any other row; the menu
 * provider makes it the action for that row's item. */

struct FM_ActionChoiceDeclaration {
    const char *caption;
    int value;                   /* what the mod's variable holds for this choice */
    const char *description;     /* optional: what choosing it does */
    const char *name;            /* optional: what saved settings, tools and documents know it by; without one, its caption */
};

struct x70_settings_file;

struct FM_ActionDecl {
    const char *label;
    const char *name;            /* optional: what saved settings and bindings know the action by; without one, the name it is declared with */
    const char *description;     /* optional: what the action is for */
    /* Optional: FM_ASSIGN_Q, FM_ASSIGN_FN and/or FM_ASSIGN_CONTROL.
     * Q needs option names and tile pictures. Commands can take FN and
     * CONTROL, but never Q; activating their binding applies the action. */
    unsigned int assign;
    unsigned int fn_after;       /* Fn list: X70 stock row key + 1; zero appends */
    /* Optional: the action's name where a compact label is shown (a Q tile,
     * a control ring); without one the row uses its label. */
    const char *short_label;
    volatile int *value;         /* where the mod keeps the setting */
    union {
        const struct FM_ActionChoiceDeclaration *choices;
        /* A computed list may contain immutable presets in varying order.
         * Enumerate their captions, including hidden ones, until returning
         * false. The remaining option_limit slots hold editable captions. */
        bool (*preset_caption)(unsigned int index, struct FM_Text *out);
    };
    int choice_count;
    /* Each function is told which item the action is for: the handle of the
     * computed row it is under (the file whose DELETE this is), or 0 for an
     * action that is not under computed content. */
    void (*changed)(uint32_t item, int value); /* optional: after an apply wrote the value */
    /* In place of `value` and `changed`, for a setting each item keeps for
     * itself (a rating per file): read the item's value, and store a new one
     * or refuse it. */
    int (*read)(uint32_t item);
    enum FM_Result (*write)(uint32_t item, int value);
    void (*run)(uint32_t item);                /* a command: applying the action calls this */
    int (*enabled)(uint32_t item);  /* optional: 0 while it cannot be changed or run */
    int (*busy)(uint32_t item);     /* optional: nonzero while an apply is still running */
    bool requires_confirmation;  /* only an explicit choice may apply this action */
    /* Optional: show an option's effect while the picker is open, and take
     * it back when the picker closes, or once an apply stored its value.
     * `value` is what the
     * option holds, as an apply would write it. */
    enum FM_Result (*preview)(uint32_t item, int value);
    void (*preview_end)(uint32_t item); /* optional: the preview ended; an applied value is stored already */
    /* Optional, both or neither, for a value its option does not fully say (a
     * distance between two listed ones). Stock's menu on X-Processor Pro and 4
     * applies each option the cursor passes: it calls checkpoint when the list
     * opens and restore on BACK, where the option it opened on would not do. */
    void (*checkpoint)(uint32_t item);
    void (*restore)(uint32_t item);
    /* Options computed while the camera runs, in place of `choices`. The
     * option function fills the key, caption and artwork of option `index`
     * and whether it can be chosen now. */
    int (*count)(uint32_t item);
    void (*option)(uint32_t item, int index, struct FM_ActionOption *out);
    /* Optional: the most options the action ever lists, a constant
     * expression the build reads. Stock's menus reserve room for that many;
     * zero or absent keeps the maximum reservation. The provider lists no
     * more options than this, however many the count function gives. */
    int option_limit;
    /* Optional: one stable name per option of `.option_limit`, in order:
     * what saved settings, tools and documents know each option by. An
     * option function may give its option's name itself in
     * FM_ActionOption.name instead. */
    const char *const *option_names;
    /* Optional: the settings file that holds the value. An apply asks for
     * it to be saved. */
    struct x70_settings_file *settings;
    enum FM_ActionKind kind;     /* FM_ActionKind_TOGGLE or _RANGE; a choice otherwise */
    /* Optional: the one live instance a value belongs to while it lasts (a
     * RAW CONVERSION session's revision), or 0 while there is none. A
     * reference to any other instance is refused, so a picker opened on an
     * earlier session writes nothing. The functions above get item 0. */
    uint64_t (*instance)(void);
};

/* The build reads the declarations from the preprocessed sources
 * (decomp/mods/lib/actions/fm_declarations.py): compiled with
 * -DFM_DECLARATIONS_READ, each declaration leaves the marker below in the
 * preprocessor output instead of C. FM_READ_ACTION is not a macro; the reader
 * parses it, with the compiler's #line markers giving file and line. */
#ifdef FM_DECLARATIONS_READ
#define FM_CHOICES(array) FM_READ_CHOICES(array)
#define FM_ACTION(name, ...) FM_READ_ACTION(name, __VA_ARGS__)
#else

#define FM_CHOICES(array) \
    .choices = (array), .choice_count = (int)(sizeof (array) / sizeof (array)[0])

#define FM_ACTION(name, ...) \
    const struct FM_ActionDecl FM_actionDecl_##name = { __VA_ARGS__ }

#endif

/* Written by the build: every declared action; action number FM_ID_MOD_FIRST
 * plus its place here. */
extern const struct FM_ActionDecl *const FM_modActions[];
extern const uint16_t FM_modActionCount;
/* Written by the build: the name each action is declared with, in the same
 * order. */
extern const char *const FM_modActionNames[];

/* Translated text (decomp/mods/locales/README.md), from the language pack
 * the SD card holds for this build (include/fm_text_pack.h), in the camera's
 * UI language: fm_text_pack.c answers it in a build that writes a pack.
 * Null shows the declared English: no translation, no pack yet, or a build
 * that writes none. `index` is an action's place in FM_modActions.
 * lib/menu-tree's FM_ModMenu_label answers a declared node's label alike. */
enum FM_TextField {
    FM_TEXT_LABEL,
    FM_TEXT_SHORT_LABEL,
    FM_TEXT_CHOICES,        /* read through FM_Text_choice */
};
const char *FM_Text_translated(enum FM_TextField field, unsigned int index);
/* Fixed choice `choice` (its key) of action `action`. */
const char *FM_Text_choice(unsigned int action, unsigned int choice);

/* The camera's UI language: the firmware's language setting value plus one,
 * 0 when unknown. The body's action provider defines it, bound at link time
 * (lib/action-provider-stock answers the stock language setting); a link
 * without one keeps lib/actions' default, which answers unknown, so every
 * declared text shows in English. */
unsigned int FM_Text_language(void);

#endif
