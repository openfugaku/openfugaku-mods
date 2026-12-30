/* A recipe as the editor packs it: opaque bytes, which only the page packs and reads
 * (editor_values.h), and the bank of them the page lists. Resident, so the card's files load
 * without the page. */
#ifndef FM_FOCAL_EDITOR_RECIPE_H
#define FM_FOCAL_EDITOR_RECIPE_H

#include <stdint.h>

enum {
    FM_ED_RECIPE_SLOTS = 7,                 /* C1..C7 */
    FM_ED_RECIPES_MAX = 72,                 /* what RECIPES reads from a card */
    FM_ED_RECIPE_V1_BYTES = 18,             /* before FILM EFFECTS, ADVANCED and the crop */
    FM_ED_RECIPE_BYTES = 89,                /* version 2 without the optional LUT amount byte */
    FM_ED_RECIPE_LUT_BYTES = 90,            /* version 2 with LUT amount (a LUT film not at 100) */
    FM_ED_RECIPE_GRADE_BYTES = 100,         /* version 2 with a LUT amount and COLOR GRADING */
    FM_ED_RECIPE_TEXT_MAX = 2 * FM_ED_RECIPE_GRADE_BYTES + 1,
    FM_ED_RECIPE_FILE_BYTES = 13,           /* an 8.3 file name */
    FM_ED_RECIPE_NAME_MAX = 31,             /* of a name as listed; the file may hold a longer one */
    FM_ED_RECIPE_NAME_BYTES = FM_ED_RECIPE_NAME_MAX + 1,
    FM_ED_SLOT_EMPTY = -1,
    FM_ED_SLOT_UNREADABLE = -2,             /* the slot names a file that is missing or not a recipe */
    FM_ED_RECIPE_GRAIN_SOURCE = 3,          /* the version 2 setting after the grain key */
    FM_ED_GRAIN_CAMERA = 7,                 /* its value: the grain key says it all */
};

/* The camera's GRAIN EFFECT key (0 STRONG, 1 WEAK, 2 OFF) of a stored recipe. Recipes stored while film-grain ran on
 * these bodies name its choice in the source byte instead: OFF, WEAK SMALL and LARGE, STRONG SMALL and LARGE, and AUTO
 * SMALL and LARGE, which the camera does not have (OFF). */
static inline uint8_t FM_EditorRecipe_grainKey(unsigned int key, unsigned int source)
{
    static const uint8_t keys[FM_ED_GRAIN_CAMERA] = {2, 1, 1, 0, 0, 2, 2};
    return source < FM_ED_GRAIN_CAMERA ? keys[source] : (uint8_t)key;
}

struct FM_EditorRecipe {
    uint8_t size;                           /* 0: empty */
    uint8_t data[FM_ED_RECIPE_GRADE_BYTES]; /* data[0] is the version: 1 or 2 */
};

enum {
    FM_ED_LOCKED = 1,                       /* by the user, who can unlock it */
    FM_ED_ORIGINAL = 2,                     /* its author's, never changed here */
};

struct FM_EditorRecipeItem {
    char file[FM_ED_RECIPE_FILE_BYTES];     /* "": being saved for the first time */
    char name[FM_ED_RECIPE_NAME_BYTES];
    uint8_t is_protected;                   /* FM_ED_LOCKED, FM_ED_ORIGINAL or both: saved only as a copy */
    uint16_t used;                          /* larger: used later; 0: not known */
    struct FM_EditorRecipe look;
};

/* Whether a recipe may be saved, and why not. */
enum FM_EditorSave {
    FM_ED_SAVE_OK,
    FM_ED_SAVE_LOADING,         /* the card's files are not read yet, or another save is under way */
    FM_ED_SAVE_UNREADABLE,      /* the slot names a file that could not be read */
    FM_ED_SAVE_PROTECTED,
    FM_ED_SAVE_LOCKED,          /* no card, or one that takes no writes */
    FM_ED_SAVE_FULL,
};
enum { FM_ED_RECIPE_NEW = -1, FM_ED_NO_SLOT = -1 };
/* What the recipe list's options change without touching a look. */
enum FM_EditorRecipeChange {
    FM_ED_CHANGE_ASSIGN,        /* C(slot + 1) takes the recipe; FM_ED_RECIPE_NEW empties it */
    FM_ED_CHANGE_NAME,
    FM_ED_CHANGE_LOCK,          /* or unlocks, whichever it is not */
    FM_ED_CHANGE_ERASE,
    FM_ED_CHANGE_USED,          /* taken into use: first in the list sorted by LAST USED */
};

/* The card's recipes. A slot holds an index into item[], or FM_ED_SLOT_EMPTY / _UNREADABLE. */
struct FM_EditorRecipeBank {
    int16_t count;
    int16_t slot[FM_ED_RECIPE_SLOTS];
    int16_t loaded;                         /* the item the camera shoots with, or -1 */
    uint8_t loaded_changed;                 /* its settings are no longer the recipe's */
    uint32_t revision;                      /* bumped by every change */
    const struct FM_EditorRecipeItem *item;      /* `count` of them; FM_ED_RECIPES_MAX at most */
};

/* Packed A..D variants for one RAF (per-image <STEM>.JSN transport). */
struct FM_EditorVariantsSave {
    uint8_t variant_mask;
    uint8_t active;
    uint8_t saved_mask;
    uint8_t reserved;
    uint8_t whole_mask;   /* saving: variants that load_variants gave and the page took unchanged */
    struct FM_EditorRecipe variant[4];
};

/* One recipe as lower-case hex. decode returns 0, changing nothing, for any other text. */
void FM_EditorRecipe_encode(const struct FM_EditorRecipe *r, char out[FM_ED_RECIPE_TEXT_MAX]);
int FM_EditorRecipe_decode(const char *text, struct FM_EditorRecipe *r);

#endif
