/* RECIPES on the X-Processor Pro (first target x100f-212): shared declarations.
 * README: the X100F port notes. Built when the target header defines XPP_RECIPES_FULL;
 * otherwise recipes/xpp/lite.c is the body.
 *
 */
#ifndef RECIPES_XPP_H
#define RECIPES_XPP_H
#include "../../lib/custom-settings/include/fm_custom_setting.h"
#include "../../lib/recipe-codes/include/fm_recipe_codes.h"
#ifdef XPP_RECIPES_EDITOR
#include "../../lib/film-recipe/include/fm_film_recipe.h"
#endif

/* A body film provider is optional independently of the card-film catalog. */
int FM_filmCurrentKey(void) __attribute__((weak));
int FM_filmIdForKey(unsigned int key) __attribute__((weak));
int FM_filmKeyForId(unsigned int id) __attribute__((weak));
void FM_filmRestoreBuiltin(unsigned int key) __attribute__((weak));
void FM_filmClearChoice(void) __attribute__((weak));
#ifdef XPP_RECIPES_CARD_FILMS
/* Select the already enrolled film table ABI before the optional choice API. */
#include "../../lib/films/xt20/include/film_gen_xt20.h"
#endif
#include "fm_xpp_film_choices.h"
#ifdef XPP_RECIPES_CARD_FILMS
enum { RX_FILM_MISSING = FILM_USER_LAST + 1 };
#endif

#define RX_MAX 72                       /* recipes a card holds (the X70's RECIPES_FILES_MAX) */
#define RX_NAME 64
#define RX_TEXT 4096                    /* 4095-byte v2 recipe files and a NUL, DMA-aligned */

#ifdef XPP_RECIPES_FILES
const char *FM_Recipes_savedFolder(const char *file);
#endif

/* Stock fields a recipe sets, in apply order: WB before Kelvin before the shift (the shift
 * apply writes the mode the WB byte names; a Kelvin apply resets the live shift). */
enum rx_field {
    RX_FILM, RX_DR, RX_WB, RX_KELVIN, RX_RED, RX_BLUE, RX_HIGHLIGHT, RX_SHADOW,
    RX_COLOR, RX_SHARPNESS, RX_NR, RX_GRAIN,
    /* AUTO ISO preset 3 (the X70's "up to X" rule: the only preset a recipe writes). */
    RX_AUTO3_BASE, RX_AUTO3_MAX, RX_AUTO3_SHUTTER, RX_FIELDS
};
#define RX_ISO_FIELDS (1u << RX_AUTO3_BASE | 1u << RX_AUTO3_MAX | 1u << RX_AUTO3_SHUTTER)
#define RX_CHROME RX_FIELDS             /* change-mask bit for COLOR CHROME / FX BLUE */
#define RX_MIST (RX_FIELDS + 1)         /* change-mask bit for MIST FILTER */
#define RX_MIST_UNNAMED 0xff            /* mist_grade of a value set that leaves MIST FILTER as it is */
#define RX_TONE (RX_FIELDS + 2)         /* change-mask bit for the tone effects (VIGNETTE .. SPLIT TONING) */
#define RX_TONE_UNNAMED 0xffffffffu     /* tone of a value set that leaves the tone effects as they are */
#define RX_MOD_SETTINGS (RX_FIELDS + 3)
#define RX_HALO (RX_FIELDS + 4)         /* change-mask bit for HALATION (strength, color) */
#define RX_HALO_UNNAMED 0xff            /* halo_strength of a value set that leaves HALATION as it is */
/* `present` and the change masks are one word: the custom settings share the
 * single RX_MOD_SETTINGS bit, so only new rx_fields and effect bits grow them. Past 32, move
 * them to fm_bits.h sets as the core recipes did. */
_Static_assert(RX_HALO < 32, "rx_recipe.present and the change masks are one 32-bit word");

/* A field value is the stock conversion row's c3 column (the Fujifilm remote/PTP code:
 * films 1..15 (+16 ETERNA, 17 Classic Neg. from film-sims), WB 2/4/6/8/0x8001..,
 * Kelvin, tones in tenths, NR 0x0000..0x8000, grain 1..3, shift -9..+9). */
struct rx_recipe {
    char file[13];
    char name[RX_NAME];
    unsigned char valid, credited;      /* credited: an original (source_url, no based_on) */
    unsigned char favorite, hidden;
    unsigned int present;               /* bit per rx_field */
    int value[RX_FIELDS];
    signed char chrome_effect, chrome_blue;   /* -1: not named */
    /* grain_size of a recipe with RX_GRAIN WEAK/STRONG: 0 SMALL (also when the file names none, as on the X70),
     * 1 LARGE. Kept from the file and counted as skipped: the camera's own GRAIN EFFECT has no size. */
    unsigned char grain_large;
    unsigned char skipped;              /* named fields this body cannot apply */
    unsigned char film_group;           /* group index (rx_group_of) */
    /* MIST FILTER (the X70's "mist" object, always applied as the X70 does: a recipe without it is OFF): type 0 BLACK,
     * 1 WHITE, 2 WARM; grade 0 OFF .. 4 1, RX_MIST_UNNAMED to leave it as it is. Through halation's custom
     * setting when it is on the SD card. */
    unsigned char mist_type, mist_grade;
    /* Hints the X100F's dials own (not applied): ISO as the file names it (a number, -1..-3 for
     * AUTO1..3, 0 none) and the AUTO slot the recipe lands on (1..3, 0 none); EV in thirds. */
    short iso, iso_slot;
    signed char ev_present, ev_thirds;
    /* VIGNETTE, HIGHLIGHT ROLLOFF, MONOCHROMATIC COLOR and SPLIT TONING (the X70's "tone_effects" and
     * "monochromatic_color" texts, always applied as the X70 does: a recipe without them is all OFF): one
     * x70_tone_recipe.h word, RX_TONE_UNNAMED to leave them as they are. Through tone-effects/xpp's x70_tone_recipe_*
     * when it is on the card. Last, so the fields the checks read by offset keep theirs. */
    unsigned int tone;
    /* HALATION (the X70's halation_strength and halation_color; a recipe without them is OFF and WARM, as a
     * FROM CUSTOM SETTING value is on the X70): strength 0 OFF .. 4 ULTRA, color 0 WARM .. 2 RED, the menu's
     * indices; RX_HALO_UNNAMED to leave it as it is. Through halation's custom setting when it is on the
     * SD card. After tone, so the offsets the checks read stay. With custom settings (XPP_RECIPES_FILES) HALATION
     * travels in FM_CustomValues instead. */
#ifndef XPP_RECIPES_FILES
    unsigned char halo_strength, halo_color;
#endif
#ifdef XPP_RECIPES_FILES
    struct FM_CustomValues custom;
    unsigned char protected_file;
    char author[RX_NAME];
#endif
#ifdef XPP_RECIPES_EDITOR
    unsigned char lut_amount;           /* percent */
    unsigned int lut;                   /* lut.c: 0 none */
#endif
};

/* Card catalog (catalog.c). */
extern struct rx_recipe rx_recipes[RX_MAX];
extern volatile int rx_count, rx_state, rx_generation;
enum { RX_LOADING, RX_READY, RX_NO_CARD };
/* rx_source: where the catalog's names came from. */
enum { RX_SOURCE_NONE, RX_SOURCE_BUNDLE, RX_SOURCE_NO_BUNDLE, RX_SOURCE_BAD_BUNDLE, RX_SOURCE_READ_FAILED, RX_SOURCE_FILES };
extern volatile int rx_source;
int rx_find(const char *file);
/* Marks (favorites, hidden, order) as the X70 keeps them in SETTINGS.JSN "recipe_marks". */
void rx_marks_changed(void);
/* Card work the UI asks for: lib/settings writes FUJIMOD\RECIPES.JSN when the camera is idle. */
enum { RX_SAVE_UPDATE = 1, RX_SAVE_NEW, RX_SAVE_COPY, RX_DELETE, RX_SAVE_RENAME, RX_SAVE_PROTECTION };
#define RX_DELETED 0x7fff                 /* rx_save_result after a DELETE */
int rx_request_delete(int index);
extern volatile int rx_deleted_index;
int rx_request_save(int index, int kind, const struct rx_recipe *values);
extern volatile int rx_save_pending, rx_save_result;
int rx_parse(struct rx_recipe *r, const char *text, int length);
/* Validate and enqueue a recipe JSON document for saving under a name no
 * recipe on the card holds (the X70's FM_Recipes_importDocument codes:
 * -22 invalid, -5 no room). FM_Recipes_importPoll: 1 while the save runs;
 * with 0, *result is 0 or an error code. */
int FM_Recipes_importDocument(const char *text, int length);
int FM_Recipes_importPoll(int *result);
int rx_mark(int index, int which, int on);        /* which 0 favorite, 1 hidden; 1 changed */
int rx_rank(int index);                           /* display order (the X70's "order" set) */
int rx_favorite_rank(int index);
void rx_reorder(const int *indices, int count, int favorites);
/* C1-C7 pins (SETTINGS.JSN "recipes", the X70's map): slot 0..6 = C1..C7. */
const char *rx_pin_file(int slot);
unsigned int rx_pins_of(const char *file);
int rx_pin_set(int slot, const char *file);
int rx_unpin(const char *file);
#ifdef XPP_RECIPES_FILES
int rx_pins_ready(void);
int rx_auto_update(void);
int rx_set_auto_update(int enabled);
#endif

/* Stock fields (fields.c). */
int rx_field_key(int field, int value);           /* menu key for a value the camera offers, else -1 */
int rx_current_key(int field);                    /* the key the camera shows now, else -1 */
int rx_key_value(int field, int key, int *value); /* 1 and the c3 value of a key */
int rx_current_value(int field, int *value);      /* 1 and the value the camera has now (HL/SH half steps included) */
/* tone-steps/xpp (weak: null when it is not on the card): HIGHLIGHT/SHADOW in half units. */
int tone_steps_xpp_current(unsigned int axis, unsigned int key) __attribute__((weak));
int tone_steps_xpp_select(unsigned int axis, int half) __attribute__((weak));
#define RX_TONE_STEPS (tone_steps_xpp_current && tone_steps_xpp_select)
int rx_apply(const struct rx_recipe *r);          /* fields applied */
int rx_preview(const struct rx_recipe *r);
/* The neutral look a film chosen by hand leaves (the X70's recipes_apply_neutral): WB AUTO, shift 0, DR100, tones,
 * color, sharpness and NR 0, grain OFF, COLOR CHROME / FX BLUE OFF; no film, ISO or exposure. -4 (nothing written)
 * when one of its values has no conversion row; else the fields applied (0 when already neutral). */
int rx_apply_neutral(void);
extern unsigned int rx_neutral_refused;
/* Write C(slot + 1) with the recipe through stock's CUSTOM SET SAVE copy (custom_profile_copy(8, slot, 0), which
 * writes the slot to NAND at once): the recipe applied, the slot copied, the settings before it put back. */
int rx_write_slot(const struct rx_recipe *r, int slot);
int rx_save_slot(int slot);                       /* the current settings into C(slot + 1), as stock's SAVE */
#ifdef XPP_RECIPES_FILES
int rx_selection_pending(void);
/* Keeps the slot chosen in SELECT CUSTOM SETTING while its menu is still open. */
void rx_selection_commit(void);
void rx_commit_preview(const struct rx_recipe *recipe);
void rx_custom_values(const struct rx_recipe *recipe, struct FM_CustomValues *values);
#endif
unsigned int rx_changes(const struct rx_recipe *r);   /* bit per field that differs now */
void rx_capture(struct rx_recipe *r);             /* every field from the current settings */
struct rx_snapshot {
    int key[RX_FIELDS], tone[2], chrome_effect, chrome_blue, loaded, active;
    unsigned int isor, mist, tone_effects;
#ifdef XPP_RECIPES_EDITOR
    unsigned int lut;
    unsigned char lut_amount;
    struct FM_FilmLookParams look;
#endif
#ifndef XPP_RECIPES_FILES
    unsigned int halo;
#endif
#ifdef XPP_RECIPES_FILES
    struct FM_CustomSnapshot custom;
#endif
#ifdef XPP_RECIPES_CARD_FILMS
    int film_identity;
#endif
};
void rx_snapshot_take(struct rx_snapshot *s);
void rx_snapshot_restore(const struct rx_snapshot *s);
#ifdef XPP_RECIPES_EDITOR
/* lut.c: a recipe's LUT, by the hash of its name. */
unsigned int rx_lut_current(unsigned char *amount);
void rx_lut_set(unsigned int lut, unsigned int amount, int persist);
int rx_lut_missing(unsigned int lut);
const char *rx_lut_name(unsigned int lut);
/* live_edit.c: Active Look (RGB curves, color mix, color grading). */
void rx_active_look_sync(const struct FM_FilmLookParams *params);
void rx_active_look_for_recipe(int recipe);
void rx_active_look_clear(void);
const struct FM_FilmLookParams *rx_active_look_params(void);
#endif
/* MIST FILTER (type 0 BLACK .. 2 WARM, grade 0 OFF .. 4 1) and HALATION (strength 0 OFF .. 4 ULTRA, color 0 WARM .. 2
 * RED) are halation's custom settings (lib/custom-settings), absent when it is not on the SD card. */
#define RX_MIST_MOD (FM_CustomSetting_owner(FM_CUSTOM_MIST) != 0)
#define RX_HALO_MOD (FM_CustomSetting_owner(FM_CUSTOM_HALATION) != 0)
/* A custom setting's first two values: 0 and zeros when it has none. rx_effect_set leaves its other values. */
int rx_effect_get(unsigned int id, int *first, int *second);
void rx_effect_set(unsigned int id, int first, int second, int persist);
unsigned int rx_effect_snapshot(unsigned int id);
void rx_effect_restore(unsigned int id, unsigned int snapshot);
const char *rx_halo_text(int strength, int color);   /* "OFF", "STRONG RED" */
const char *rx_mist_text(int type, int grade);    /* "OFF", "BLACK 1/4" (the X70's review text) */
/* tone-effects/xpp (weak: null when it is not on the card): the x70_tone_recipe.h word. */
#include "../../lib/tone-effects/include/x70_tone_recipe.h"
#include "../../lib/tone-effects/text/include/x70_tone_text.h"
int x70_tone_recipe_current(unsigned int *word) __attribute__((weak));
void x70_tone_recipe_apply(unsigned int word, int persist) __attribute__((weak));
#define RX_TONE_MOD (x70_tone_recipe_current && x70_tone_recipe_apply)
/* The X70's review texts of a tone word: VIGNETTE, HIGHLIGHT ROLLOFF, MONOCHROMATIC COLOR ("WC+2 MG-1"), SPLIT TONING
 * (ON / OFF), each at most 11 characters. */
void rx_tone_texts(unsigned int word, char out[4][12]);
extern const char *const rx_tone_labels[4];
int rx_chrome_get(int *effect, int *blue);        /* 0 without color-chrome on the card */
void rx_chrome_set(int effect, int blue);
/* Neutral (film-sims key 27) has no remote code, so its recipe code is this body's own: the conversion row stays NONE. */
enum { RX_FILM_NEUTRAL = FM_RECIPE_FILM_NEUTRAL, RX_FILM_NEUTRAL_KEY = 27 };
const char *rx_film_name(int code);               /* recipe file name of a film code */
int rx_film_code(const char *name);               /* -1 unknown */
unsigned int rx_film_icon(int code, int strip);  /* the film's picker icon (36x36) or value strip, 0 none */
int rx_film_isSdCard(int code);                  /* the film comes from a film file on the SD card */
const char *rx_film_display(int code);            /* ALL CAPS page/group name (card films: their own), or 0 */
void rx_field_text(int field, int value, char *out, int size);
/* The values a field's menu offers now, in its conversion table's order (a recipe page's value list). */
int rx_field_choices(int field, int *values, int max);
extern const char *const rx_field_labels[RX_FIELDS];

int rx_setting_key(unsigned int setting);         /* stock's shown key of any setting, else -1 */
/* ISO RECIPE (isor.c, the X70's): the one AUTO ISO a recipe supplies, answered for AUTO3 by the stock getters. */
unsigned int rx_isor_get(void);                   /* maximum << 16 | shutter denominator; 0 off */
unsigned int rx_isor_pack(const struct rx_recipe *r);
void rx_isor_put(unsigned int state);
void rx_isor_apply(const struct rx_recipe *r);
void rx_isor_tick(void);                           /* timer task: post a refresh a shot held back */
int rx_shot_window(void);                          /* 1 from S1 until 2 s after the shot (lib/cardio) */
int rx_isor_active(void);                         /* on and AUTO3 the selected ISO */
extern struct x70_settings_file rx_isor_settings;

/* Menu (menu.c). */
extern volatile int rx_loaded;                    /* catalog index, -1 none */
/* The active C number (0..6 = C1..C7, -1 none: BASE), the X70's recall value: set by a load (the recipe's first pin), a
 * C1-C7 recall (stock's Q tile / Fn, or RECIPES assigned to Q/Fn). Q's top bar shows it with the loaded recipe. */
extern volatile int rx_active;
extern volatile unsigned int rx_changed_mask;    /* the settings that differ from rx_loaded, one bit each */
const char *rx_q_header(void);                    /* "C1 Name *", or 0 (no C number active) */
void rx_catalog_ready(void);                      /* posted to the ui task */
/* The loaded recipe across power off (catalog.c "x100f_recipe_loaded"): the stored file name and C number
 * (1..7, 0 none); rx_loaded_resume (menu.c, posted to the ui task once the catalog is read) marks it loaded
 * again and sets rx_loaded_resume_state to 2, after which changes are stored. */
const char *rx_loaded_stored(int *number);
void rx_loaded_resume(void);
extern volatile int rx_loaded_resume_state;

#ifdef XPP_RECIPES_EDITOR
struct FM_EditorRecipeJsonLookup;
extern const struct FM_EditorRecipeJsonLookup rx_editor_lookup;       /* the films of recipe files (fields.c) */
#endif

#endif
