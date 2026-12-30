/* The recipe store between an editor and the card. */
#include "fm_recipe_store.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static struct FM_EditorRecipe look(int n)
{
    struct FM_EditorRecipe r = {.size = FM_ED_RECIPE_BYTES};
    r.data[0] = 2;
    r.data[8] = (uint8_t)n;
    return r;
}
#define BANK FM_RecipeStore_bank()
static int slots(int a, int b, int c) { return BANK->slot[0] == a && BANK->slot[1] == b && BANK->slot[2] == c; }

static void card(void)
{
    struct FM_EditorRecipe r;
    FM_RecipeStore_clear();
    r = look(1); assert(FM_RecipeStore_put("A.JSN", "ALPHA", &r, 0));
    r = look(2); assert(FM_RecipeStore_put("B.JSN", "BETA", &r, 1));
    r = look(3); assert(FM_RecipeStore_put("C.JSN", "GAMMA", &r, 0));
    FM_RecipeStore_setCard(1, 1);
    FM_RecipeStore_setSlot(0, "A.JSN");
    FM_RecipeStore_setSlot(1, "B.JSN");
}

int main(void)
{
    struct FM_EditorRecipe r = look(9);
    const struct FM_RecipeStoreRequest *q;
    /* No provider: an empty bank that takes nothing. */
    assert(!BANK->count && slots(-1, -1, -1) && FM_RecipeStore_assign(0, 0) == FM_ED_SAVE_LOADING);
    assert(FM_RecipeStore_save(FM_ED_RECIPE_NEW, 0, "X", &r) == FM_ED_SAVE_LOADING);
    static struct FM_EditorRecipeItem memory[FM_ED_RECIPES_MAX];
    FM_RecipeStore_bind(memory);
    assert(FM_RecipeStore_canSave(FM_ED_RECIPE_NEW, FM_ED_NO_SLOT) == FM_ED_SAVE_LOADING && slots(-1, -1, -1));
    card();
    assert(BANK->count == 3 && slots(0, 1, FM_ED_SLOT_EMPTY) && !FM_RecipeStore_request());

    /* Over a recipe: shown at once, one request at a time, kept when the card took it. */
    assert(FM_RecipeStore_save(1, FM_ED_NO_SLOT, 0, &r) == FM_ED_SAVE_PROTECTED);
    assert(FM_RecipeStore_save(0, FM_ED_NO_SLOT, 0, &r) == FM_ED_SAVE_OK && BANK->item[0].look.data[8] == 9);
    q = FM_RecipeStore_request();
    assert(q && q->op == FM_RECIPE_SAVE && !strcmp(q->file, "A.JSN") && q->slot == FM_ED_NO_SLOT && q->look.data[8] == 9);
    assert(FM_RecipeStore_pending() && FM_RecipeStore_wanted());
    assert(FM_RecipeStore_save(2, FM_ED_NO_SLOT, 0, &r) == FM_ED_SAVE_LOADING);
    FM_RecipeStore_complete(1, "A.JSN");
    assert(!FM_RecipeStore_pending() && !FM_RecipeStore_wanted() && BANK->item[0].look.data[8] == 9);
    /* Refused: as it was. */
    r = look(7);
    assert(FM_RecipeStore_save(0, 2, 0, &r) == FM_ED_SAVE_OK && slots(FM_ED_SLOT_EMPTY, 1, 0));
    FM_RecipeStore_complete(0, "");
    assert(BANK->item[0].look.data[8] == 9 && slots(0, 1, FM_ED_SLOT_EMPTY) && FM_RecipeStore_failures() == 1);

    /* A new one into a slot: its file comes with the answer. The slots shown are the request's. */
    assert(FM_RecipeStore_save(FM_ED_RECIPE_NEW, 0, "NEW", &r) == FM_ED_SAVE_OK && BANK->count == 4 && slots(3, 1, -1));
    FM_RecipeStore_setSlot(0, "A.JSN");
    assert(slots(3, 1, FM_ED_SLOT_EMPTY));
    q = FM_RecipeStore_request();
    assert(!q->file[0] && !strcmp(q->name, "NEW") && q->slot == 0);
    FM_RecipeStore_complete(1, "NEW.JSN");
    assert(!strcmp(BANK->item[3].file, "NEW.JSN"));
    assert(FM_RecipeStore_save(FM_ED_RECIPE_NEW, 1, "NEW 2", &r) == FM_ED_SAVE_OK && BANK->count == 5);
    FM_RecipeStore_complete(0, "");
    assert(BANK->count == 4 && slots(3, 1, FM_ED_SLOT_EMPTY));

    /* Assigning moves a recipe, protected or not; clearing leaves it on the card. */
    assert(FM_RecipeStore_assign(1, 2) == FM_ED_SAVE_OK && slots(3, FM_ED_SLOT_EMPTY, 1));
    q = FM_RecipeStore_request();
    assert(q->op == FM_RECIPE_ASSIGN && !strcmp(q->file, "B.JSN") && q->slot == 2);
    FM_RecipeStore_complete(1, "B.JSN");
    assert(FM_RecipeStore_assign(FM_ED_RECIPE_NEW, 0) == FM_ED_SAVE_OK && slots(-1, -1, 1) && BANK->count == 4);
    assert(!FM_RecipeStore_request()->file[0]);
    FM_RecipeStore_complete(1, "");

    /* Name, lock and erase: shown at once but for the erased one, and taken back when refused. */
    assert(FM_RecipeStore_put("O.JSN", "ORIGINAL", &r, FM_ED_ORIGINAL) && BANK->count == 5);
    assert(FM_RecipeStore_setName(4, "X") == FM_ED_SAVE_PROTECTED && FM_RecipeStore_erase(4) == FM_ED_SAVE_PROTECTED);
    assert(FM_RecipeStore_setLocked(4, 0) == FM_ED_SAVE_PROTECTED && FM_RecipeStore_setName(9, "X") == FM_ED_SAVE_UNREADABLE);
    assert(FM_RecipeStore_setName(3, "SECOND") == FM_ED_SAVE_OK && !strcmp(BANK->item[3].name, "SECOND"));
    assert(FM_RecipeStore_setLocked(3, 1) == FM_ED_SAVE_LOADING);
    q = FM_RecipeStore_request();
    assert(q->op == FM_RECIPE_RENAME && !strcmp(q->file, "NEW.JSN") && !strcmp(q->name, "SECOND") && q->slot == FM_ED_NO_SLOT);
    FM_RecipeStore_complete(0, "");
    assert(!strcmp(BANK->item[3].name, "NEW"));
    assert(FM_RecipeStore_setLocked(3, 1) == FM_ED_SAVE_OK && FM_RecipeStore_request()->locked);
    FM_RecipeStore_complete(1, "NEW.JSN");
    assert(BANK->item[3].is_protected == FM_ED_LOCKED && FM_RecipeStore_erase(3) == FM_ED_SAVE_PROTECTED);
    assert(FM_RecipeStore_setLocked(3, 0) == FM_ED_SAVE_OK && !BANK->item[3].is_protected);
    FM_RecipeStore_complete(0, "");
    assert(BANK->item[3].is_protected == FM_ED_LOCKED);
    FM_RecipeStore_rename("NEW.JSN", "NEW", 0);
    assert(FM_RecipeStore_assign(3, 0) == FM_ED_SAVE_OK);
    FM_RecipeStore_complete(1, "NEW.JSN");
    assert(FM_RecipeStore_erase(3) == FM_ED_SAVE_OK && BANK->count == 5);
    FM_RecipeStore_complete(0, "");
    assert(BANK->count == 5 && slots(3, -1, 1));
    assert(FM_RecipeStore_erase(3) == FM_ED_SAVE_OK);
    FM_RecipeStore_complete(1, "NEW.JSN");
    assert(BANK->count == 4 && slots(-1, -1, 1));

    /* A recipe erased, and one whose file is gone. */
    FM_RecipeStore_remove("A.JSN");
    assert(BANK->count == 3 && slots(-1, -1, 0) && !strcmp(BANK->item[0].file, "B.JSN"));
    FM_RecipeStore_setSlot(1, "GONE.JSN");
    assert(BANK->slot[1] == FM_ED_SLOT_UNREADABLE);
    assert(FM_RecipeStore_canSave(FM_ED_RECIPE_NEW, 1) == FM_ED_SAVE_UNREADABLE);
    assert(FM_RecipeStore_assign(1, 1) == FM_ED_SAVE_OK && BANK->slot[1] == 1);
    /* The card goes with the request open. */
    FM_RecipeStore_clear();
    assert(!BANK->count && !FM_RecipeStore_request() && slots(-1, -1, -1));
    assert(FM_RecipeStore_canSave(FM_ED_RECIPE_NEW, FM_ED_NO_SLOT) == FM_ED_SAVE_LOADING);

    /* Full, a locked card, and a long name cut between letters. */
    for (int i = 0; i < FM_ED_RECIPES_MAX; ++i) {
        char file[FM_ED_RECIPE_FILE_BYTES];
        snprintf(file, sizeof file, "R%d.JSN", i);
        assert(FM_RecipeStore_put(file, "1234567890123456789012345678901\xc3\xa9", &r, 0));
    }
    assert(!FM_RecipeStore_put("X.JSN", "X", &r, 0) && FM_RecipeStore_put("R5.JSN", "FIVE", &r, 1));
    assert(!strcmp(BANK->item[0].name, "1234567890123456789012345678901") && BANK->item[5].is_protected);
    assert(FM_RecipeStore_put("R6.JSN", "123456789012345678901234567890\xc3\xa9", &r, 0));
    assert(!strcmp(BANK->item[6].name, "123456789012345678901234567890"));
    FM_RecipeStore_setCard(1, 1);
    assert(FM_RecipeStore_canSave(FM_ED_RECIPE_NEW, FM_ED_NO_SLOT) == FM_ED_SAVE_FULL);
    assert(FM_RecipeStore_canSave(0, FM_ED_NO_SLOT) == FM_ED_SAVE_OK);
    FM_RecipeStore_setCard(1, 0);
    assert(FM_RecipeStore_canSave(0, FM_ED_NO_SLOT) == FM_ED_SAVE_LOCKED);
    puts("recipe store: ok");
    return 0;
}
