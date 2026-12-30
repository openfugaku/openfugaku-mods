/* The RAW editor's state without its screen: the edit, its undo steps and variants, what the photo
 * develops with, and the jobs for the develop driver. */
#ifndef FM_FOCAL_EDITOR_MODEL_H
#define FM_FOCAL_EDITOR_MODEL_H

#include "editor_history.h"
#include "editor_list.h"
#include "editor_live.h"
#include "editor_recipe.h"
#include "fm_film_recipe.h"
#include "fm_raw_develop.h"
#include <stdint.h>

enum { FM_ED_FILMS_MAX = 96, FM_ED_LUTS_MAX = 64 };

enum FM_EditorPick { FM_ED_PICK_NONE, FM_ED_PICK_OK, FM_ED_PICK_DARK, FM_ED_PICK_CLIPPED };

/* What the page asks the camera for. */
struct FM_EditorHost {
    /* Every film picker key in order; name is 0 for a key that has no film. identity/key convert to
     * the number a saved recipe keeps. filmShort may return 0. */
    unsigned int (*films)(uint16_t *keys, unsigned int capacity);
    const char *(*filmName)(unsigned int key);
    unsigned int (*filmIdentity)(unsigned int key);
    unsigned int (*filmKey)(unsigned int identity);
    const char *(*filmShort)(unsigned int key);
    /* The camera's own icon of a film as an artwork id, or 0 (may be absent). */
    unsigned int (*filmIcon)(unsigned int key);
    /* The temperature step and tint (WB SHIFT units) a WB picker key stands for; 0 when it has none. */
    int (*wbKelvin)(unsigned int wb_key, uint8_t *kelvin, int8_t *shift_r, int8_t *shift_b);
    /* The average of a patch of the developed picture, around a point in 1/10000 of it. */
    int (*sample)(unsigned int x, unsigned int y, uint8_t rgb[3]);
    /* The temperature step and WB SHIFT that turn the patch gray, from a picture developed with `now`. */
    enum FM_EditorPick (*pickWb)(const uint8_t rgb[3], const struct FM_RawDevelopParams *now,
                                 uint8_t *kelvin, int8_t *shift_r, int8_t *shift_b);
    /* APPLY TO GROUP: other RAW frames of the photo's playback group (0: no group row). */
    uint16_t group_others;
    /* Start moving stock to the ordinal-th (1-based) other RAW frame of the group; 1 accepted. */
    int (*group_next)(unsigned int ordinal);
    /* The group batch ended: saved/failed photos, the stopped-at photo (0: ran to the end), total. */
    void (*group_done)(unsigned int saved, unsigned int failed, unsigned int stopped_at,
                       unsigned int total);
    /* Remembered variants per RAF (per-image <STEM>.JSN sidecar); optional. */
    int (*load_variants)(struct FM_EditorVariantsSave *out);
    void (*save_variants)(const struct FM_EditorVariantsSave *state, int saved_variant);
    void (*save_batch_edit)(unsigned int ordinal, const struct FM_EditorRecipe *recipe);
    /* The card's recipes (0: none), and saving to them as FM_RecipeStore_canSave and _save do. */
    const struct FM_EditorRecipeBank *recipes;
    enum FM_EditorSave (*can_save_recipe)(int item, int slot);
    enum FM_EditorSave (*save_recipe)(int item, int slot, const char *name, const struct FM_EditorRecipe *look);
    enum FM_EditorSave (*change_recipe)(enum FM_EditorRecipeChange change, int item, int slot, const char *name);
    /* SAVE AS FILM (0: not here): the film and a look over it as a new film `name`. FM_FILM_SAVE_*. */
    int (*save_film)(unsigned int film, const char *name, const struct FM_FilmGrade *look);
    /* Asked until it answers: 0 not yet, -1 the card did not take it, else the new film's picker key. */
    int (*saved_film)(void);
    const struct FM_EditorLiveOps *live;    /* the editor over live view, or 0 */
    const struct FM_EditorListOps *list;    /* or 0 */
    /* The look the photo was opened with from live view, once; or 0. */
    const struct FM_EditorRecipe *(*incoming)(void);
};

enum { FM_ED_OTHER_NONE = -1, FM_ED_OTHER_AS_SHOT = FM_ED_VARIANT_COUNT };

struct FM_EditorModel {
    const struct FM_EditorHost *host;
    char frame_name[24];
    struct FM_EditorSnapshot as_shot, work;
    struct FM_EditorHistory history;
    const struct FM_EditorRecipeBank *recipes;  /* the host's; never 0 */

    uint16_t films[FM_ED_FILMS_MAX], luts[FM_ED_LUTS_MAX];
    uint8_t film_count, lut_count;

    int8_t other;               /* A/B: the variant compared with, or FM_ED_OTHER_* */
    uint8_t other_shown;        /* A/B shows it, not the edit */
    uint8_t hide_advanced;      /* AF-L held: the picture without the ADVANCED edits */
    uint8_t save_queue;         /* variants still to save, one bit each */
    uint8_t saving;             /* 1 + the variant being saved */
    uint8_t jpeg_size, jpeg_quality;
    uint8_t has_effects;        /* the card's mods develop clarity, chrome, skin and FILM EFFECTS */
    uint8_t has_tone_half;
    uint8_t side;               /* the editor layout: 0 bottom bar, 1 sidebar (the LAYOUT setting) */
    uint8_t photo_turn;             /* quarter turns clockwise that show the sensor's picture upright */

    /* What the driver develops with; it reads both again before every development. */
    struct FM_FilmGrade look;
    struct FM_RawEffects effects;
    struct FM_RawDevelopParams picture;     /* of the preview on screen */
    uint64_t picture_key;

    int16_t live_item;          /* live view: what keep() is told */
    struct FM_EditorRecipe live_first;      /* live view: what the camera had when the edit began */
    uint8_t ready;              /* the photo's values are read */
    uint8_t busy;               /* the picture on screen is not yet the edit's */
    uint8_t dev_phase;
    uint8_t saved, refused;     /* counters: JPEGs stored, stores stock refused */
    uint8_t last_saved_variant; /* variant index of the most recent stored JPEG */
    uint8_t fallback;           /* counter: the chosen film could not develop, PROVIA did */
    uint32_t creates_seen;
    uint8_t refused_seen, fallback_seen;
    uint8_t pushed_how;         /* what the driver was last asked for: the edit, and how to develop it */
    struct FM_EditorSnapshot pushed;
};

void FM_EditorModel_init(struct FM_EditorModel *m, const struct FM_EditorHost *host, const char *frame_name);
/* Reads the film and LUT lists; call it once the photo's own film is known. */
void FM_EditorModel_readFilms(struct FM_EditorModel *m);
/* What the screen shows and the driver develops: the edit, the compared variant or the one being saved. */
const struct FM_EditorSnapshot *FM_EditorModel_shown(const struct FM_EditorModel *m);
/* Records the edit as one undo step. */
void FM_EditorModel_commit(struct FM_EditorModel *m);
/* REVERT: the photo as shot, one undo step. */
void FM_EditorModel_revert(struct FM_EditorModel *m);

#endif
