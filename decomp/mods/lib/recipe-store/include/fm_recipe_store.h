/* One store for the recipes on the card (FUJIMOD/CSETTING, FUJIMOD/RECIPES), shared by the mod that
 * reads and writes the files (the provider, RECIPES' catalog) and the editors.
 *
 * C1..C7 are not recipes of their own: each slot points at one of the recipes, and a recipe is in at
 * most one slot. A save or an assignment shows in the bank at once; the provider does the card work,
 * then completes the request, and a refused one is taken back. No camera calls, no locks: the
 * provider and the editors run on tasks of one core, and a request is handed over through `state`. */
#ifndef FM_RECIPE_STORE_H
#define FM_RECIPE_STORE_H

#include <stdint.h>
#include "editor_recipe.h"

/* For the editors. */
const struct FM_EditorRecipeBank *FM_RecipeStore_bank(void);
/* Whether save() with the same item and slot would be taken. */
enum FM_EditorSave FM_RecipeStore_canSave(int item, int slot);
/* Saves a look over the recipe `item`, or as a new recipe `name` (FM_ED_RECIPE_NEW), and puts it
 * in `slot` unless that is FM_ED_NO_SLOT. */
enum FM_EditorSave FM_RecipeStore_save(int item, int slot, const char *name, const struct FM_EditorRecipe *look);
/* Points C(slot + 1) at a recipe, taking it out of any other slot; FM_ED_RECIPE_NEW clears the slot. */
enum FM_EditorSave FM_RecipeStore_assign(int item, int slot);
/* Renames a recipe, or erases its file (its slot empties once the card has done it). Not a protected one. */
enum FM_EditorSave FM_RecipeStore_setName(int item, const char *name);
enum FM_EditorSave FM_RecipeStore_erase(int item);
/* Locks or unlocks a recipe. An original stays protected: PROTECTED. */
enum FM_EditorSave FM_RecipeStore_setLocked(int item, int locked);
/* One of the above by its name: the page's change_recipe. */
enum FM_EditorSave FM_RecipeStore_change(enum FM_EditorRecipeChange change, int item, int slot, const char *name);
/* A request or the slots' file is still to be written: the page keeps the card for it. */
int FM_RecipeStore_pending(void);
/* Requests the card refused so far. */
unsigned int FM_RecipeStore_failures(void);
/* An editor is open: the provider works in playback too. */
void FM_RecipeStore_setWanted(int wanted);

/* For the provider. First of all, once: the recipes' memory (10 KB), placed where the camera has room. */
void FM_RecipeStore_bind(struct FM_EditorRecipeItem memory[FM_ED_RECIPES_MAX]);
int FM_RecipeStore_wanted(void);
void FM_RecipeStore_setCard(int ready, int writable);
/* The slots changed and their file is not written yet. */
void FM_RecipeStore_setFlushing(int flushing);
/* The card's files are read again: the bank empties, an open request fails. */
void FM_RecipeStore_clear(void);
/* A file was read or written: its recipe is added, or replaced where it is. 0: no room. */
int FM_RecipeStore_put(const char *file, const char *name, const struct FM_EditorRecipe *look, unsigned int is_protected);
void FM_RecipeStore_rename(const char *file, const char *name, unsigned int is_protected);
void FM_RecipeStore_remove(const char *file);
void FM_RecipeStore_setSlot(int slot, const char *file);
/* The recipe the camera shoots with ("": none), and whether its settings were changed since. */
void FM_RecipeStore_setLoaded(const char *file, int with_changes);
/* When a recipe was last used, as an order: larger is later. */
void FM_RecipeStore_setUsed(const char *file, unsigned int order);

enum FM_RecipeStoreOp {
    FM_RECIPE_ASSIGN,                       /* only the slot changes */
    FM_RECIPE_SAVE,                         /* the look, then the slot unless it is FM_ED_NO_SLOT */
    FM_RECIPE_RENAME,
    FM_RECIPE_LOCK,
    FM_RECIPE_ERASE,
};
struct FM_RecipeStoreRequest {
    char file[FM_ED_RECIPE_FILE_BYTES];     /* the recipe's file; "" for a new one, or to clear a slot */
    char name[FM_ED_RECIPE_NAME_BYTES];     /* of a new recipe, or the new one of FM_RECIPE_RENAME */
    int8_t slot;
    uint8_t op;                             /* enum FM_RecipeStoreOp */
    uint8_t locked;                         /* FM_RECIPE_LOCK: the new state */
    struct FM_EditorRecipe look;
};
/* The request to do, or 0. It stays the same one until complete(). */
const struct FM_RecipeStoreRequest *FM_RecipeStore_request(void);
/* The card took the request (file: where a new recipe went) or, with 0, refused it. */
void FM_RecipeStore_complete(int done, const char *file);

#endif
