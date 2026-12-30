#include <stddef.h>
#include <string.h>
#include "fm_recipe_store.h"

enum { IDLE, REQUESTED };

/* The items are the provider's memory. Without a provider the bank stays empty, and nothing is ever ready. */
static struct FM_EditorRecipeItem *items;
static struct FM_EditorRecipeBank bank = {.slot = {FM_ED_SLOT_EMPTY, FM_ED_SLOT_EMPTY, FM_ED_SLOT_EMPTY,
    FM_ED_SLOT_EMPTY, FM_ED_SLOT_EMPTY, FM_ED_SLOT_EMPTY, FM_ED_SLOT_EMPTY}, .loaded = -1};
static struct FM_RecipeStoreRequest request;
/* What a refused request puts back. */
static struct {
    struct FM_EditorRecipe look;
    char name[FM_ED_RECIPE_NAME_BYTES];
    uint8_t is_protected;
    int16_t slot[FM_ED_RECIPE_SLOTS];
} undo;
static volatile uint8_t state, card_ready, card_writable, wanted, flushing;
static unsigned int failures;

static void copy(char *to, const char *from, unsigned int size)
{
    unsigned int n = 0;
    while (n + 1u < size && from[n]) ++n;
    /* Not through the middle of a UTF-8 letter. */
    if (from[n]) while (n && ((unsigned char)from[n] & 0xc0u) == 0x80u) --n;
    memcpy(to, from, n);
    memset(to + n, 0, size - n);
}

static int find(const char *file)
{
    for (int i = 0; file[0] && i < bank.count; ++i)
        if (!strcmp(items[i].file, file)) return i;
    return -1;
}

static void changed(void) { ++bank.revision; }

const struct FM_EditorRecipeBank *FM_RecipeStore_bank(void) { return &bank; }
int FM_RecipeStore_pending(void) { return state != IDLE || flushing; }
unsigned int FM_RecipeStore_failures(void) { return failures; }
void FM_RecipeStore_setWanted(int on) { wanted = on != 0; }
int FM_RecipeStore_wanted(void) { return wanted || state != IDLE; }

/* The slot points at the item, no other slot does. */
static void point(int slot, int item)
{
    for (int i = 0; i < FM_ED_RECIPE_SLOTS; ++i)
        if (item >= 0 && bank.slot[i] == item) bank.slot[i] = FM_ED_SLOT_EMPTY;
    if (slot >= 0) bank.slot[slot] = (int16_t)(item >= 0 ? item : FM_ED_SLOT_EMPTY);
}

static enum FM_EditorSave usable(int slot)
{
    if (!card_ready) return FM_ED_SAVE_LOADING;
    if (!card_writable) return FM_ED_SAVE_LOCKED;
    if (state != IDLE) return FM_ED_SAVE_LOADING;
    if (slot >= 0 && bank.slot[slot] == FM_ED_SLOT_UNREADABLE) return FM_ED_SAVE_UNREADABLE;
    return FM_ED_SAVE_OK;
}

enum FM_EditorSave FM_RecipeStore_canSave(int item, int slot)
{
    const enum FM_EditorSave answer = slot < FM_ED_RECIPE_SLOTS ? usable(slot) : FM_ED_SAVE_UNREADABLE;
    if (answer != FM_ED_SAVE_OK) return answer;
    if (item >= bank.count) return FM_ED_SAVE_UNREADABLE;
    if (item < 0) return bank.count < FM_ED_RECIPES_MAX ? FM_ED_SAVE_OK : FM_ED_SAVE_FULL;
    return items[item].is_protected ? FM_ED_SAVE_PROTECTED : FM_ED_SAVE_OK;
}

static void begin(enum FM_RecipeStoreOp op)
{
    memset(&request, 0, sizeof request);
    memcpy(undo.slot, bank.slot, sizeof undo.slot);
    request.op = (uint8_t)op;
}

static void submit(int item, int slot)
{
    copy(request.file, item >= 0 ? items[item].file : "", sizeof request.file);
    request.slot = (int8_t)slot;
    changed();
    __atomic_store_n(&state, REQUESTED, __ATOMIC_RELEASE);
}

enum FM_EditorSave FM_RecipeStore_save(int item, int slot, const char *name, const struct FM_EditorRecipe *look)
{
    enum FM_EditorSave answer = FM_RecipeStore_canSave(item, slot);
    if (answer != FM_ED_SAVE_OK) return answer;
    begin(FM_RECIPE_SAVE);
    request.look = *look;
    if (item < 0) {
        copy(request.name, name, sizeof request.name);
        item = bank.count;
        memset(&items[item], 0, sizeof items[item]);
        copy(items[item].name, name, sizeof items[item].name);
        ++bank.count;
    } else {
        undo.look = items[item].look;
    }
    items[item].look = *look;
    if (slot >= 0) point(slot, item);
    submit(item, slot);
    return FM_ED_SAVE_OK;
}

enum FM_EditorSave FM_RecipeStore_assign(int item, int slot)
{
    if (slot < 0 || slot >= FM_ED_RECIPE_SLOTS) return FM_ED_SAVE_UNREADABLE;
    /* A slot whose file cannot be read may be given another recipe: that file itself is left alone. */
    const enum FM_EditorSave answer = usable(FM_ED_NO_SLOT);
    if (answer != FM_ED_SAVE_OK) return answer;
    if (item >= bank.count) return FM_ED_SAVE_UNREADABLE;
    begin(FM_RECIPE_ASSIGN);
    point(slot, item);
    submit(item, slot);
    return FM_ED_SAVE_OK;
}

static enum FM_EditorSave changeable(int item, unsigned int protection)
{
    const enum FM_EditorSave answer = usable(FM_ED_NO_SLOT);
    if (answer != FM_ED_SAVE_OK) return answer;
    if (item < 0 || item >= bank.count) return FM_ED_SAVE_UNREADABLE;
    return items[item].is_protected & protection ? FM_ED_SAVE_PROTECTED : FM_ED_SAVE_OK;
}

enum FM_EditorSave FM_RecipeStore_setName(int item, const char *name)
{
    const enum FM_EditorSave answer = changeable(item, FM_ED_LOCKED | FM_ED_ORIGINAL);
    if (answer != FM_ED_SAVE_OK) return answer;
    begin(FM_RECIPE_RENAME);
    copy(request.name, name, sizeof request.name);
    memcpy(undo.name, items[item].name, sizeof undo.name);
    copy(items[item].name, name, sizeof items[item].name);
    submit(item, FM_ED_NO_SLOT);
    return FM_ED_SAVE_OK;
}

enum FM_EditorSave FM_RecipeStore_setLocked(int item, int locked)
{
    const enum FM_EditorSave answer = changeable(item, FM_ED_ORIGINAL);
    if (answer != FM_ED_SAVE_OK) return answer;
    begin(FM_RECIPE_LOCK);
    request.locked = locked != 0;
    undo.is_protected = items[item].is_protected;
    items[item].is_protected = locked ? FM_ED_LOCKED : 0;
    submit(item, FM_ED_NO_SLOT);
    return FM_ED_SAVE_OK;
}

/* Listed until the card has erased it. */
enum FM_EditorSave FM_RecipeStore_erase(int item)
{
    const enum FM_EditorSave answer = changeable(item, FM_ED_LOCKED | FM_ED_ORIGINAL);
    if (answer != FM_ED_SAVE_OK) return answer;
    begin(FM_RECIPE_ERASE);
    submit(item, FM_ED_NO_SLOT);
    return FM_ED_SAVE_OK;
}

/* Not saved with the recipe, so a protected one takes it too. */
static enum FM_EditorSave use(int item)
{
    unsigned int last = 0;
    if (item < 0 || item >= bank.count) return FM_ED_SAVE_UNREADABLE;
    for (int i = 0; i < bank.count; ++i) if (items[i].used > last) last = items[i].used;
    items[item].used = (uint16_t)(last + 1u);
    changed();
    return FM_ED_SAVE_OK;
}

enum FM_EditorSave FM_RecipeStore_change(enum FM_EditorRecipeChange change, int item, int slot, const char *name)
{
    switch (change) {
    case FM_ED_CHANGE_USED: return use(item);
    case FM_ED_CHANGE_ASSIGN: return FM_RecipeStore_assign(item, slot);
    case FM_ED_CHANGE_NAME: return FM_RecipeStore_setName(item, name);
    case FM_ED_CHANGE_LOCK:
        return FM_RecipeStore_setLocked(item, item >= 0 && item < bank.count && !(items[item].is_protected & FM_ED_LOCKED));
    default: return FM_RecipeStore_erase(item);
    }
}

/* ---- the provider ---- */

void FM_RecipeStore_bind(struct FM_EditorRecipeItem memory[FM_ED_RECIPES_MAX])
{
    items = memory;
    bank.item = memory;
    FM_RecipeStore_clear();
}

void FM_RecipeStore_setCard(int ready, int writable)
{
    card_writable = writable != 0;
    card_ready = ready != 0;
}

void FM_RecipeStore_setFlushing(int on) { flushing = on != 0; }

void FM_RecipeStore_clear(void)
{
    card_ready = 0;
    bank.count = 0;
    for (int i = 0; i < FM_ED_RECIPE_SLOTS; ++i) bank.slot[i] = FM_ED_SLOT_EMPTY;
    bank.loaded = -1;
    if (state != IDLE) {
        ++failures;
        state = IDLE;
    }
    changed();
}

int FM_RecipeStore_put(const char *file, const char *name, const struct FM_EditorRecipe *look, unsigned int is_protected)
{
    int i = find(file);
    if (i < 0) {
        if (bank.count >= FM_ED_RECIPES_MAX) return 0;
        i = bank.count;
        memset(&items[i], 0, sizeof items[i]);
        copy(items[i].file, file, sizeof items[i].file);
    }
    copy(items[i].name, name, sizeof items[i].name);
    items[i].look = *look;
    items[i].is_protected = (uint8_t)is_protected;
    if (i == bank.count) ++bank.count;
    changed();
    return 1;
}

void FM_RecipeStore_rename(const char *file, const char *name, unsigned int is_protected)
{
    const int i = find(file);
    if (i < 0) return;
    copy(items[i].name, name, sizeof items[i].name);
    items[i].is_protected = (uint8_t)is_protected;
    changed();
}

static void drop(int item)
{
    memmove(&items[item], &items[item + 1], (size_t)(bank.count - item - 1) * sizeof items[0]);
    --bank.count;
    for (int i = 0; i < FM_ED_RECIPE_SLOTS; ++i) {
        if (bank.slot[i] == item) bank.slot[i] = FM_ED_SLOT_EMPTY;
        else if (bank.slot[i] > item) --bank.slot[i];
        if (undo.slot[i] == item) undo.slot[i] = FM_ED_SLOT_EMPTY;
        else if (undo.slot[i] > item) --undo.slot[i];
    }
    if (bank.loaded == item) bank.loaded = -1;
    else if (bank.loaded > item) --bank.loaded;
    changed();
}

void FM_RecipeStore_remove(const char *file)
{
    const int i = find(file);
    if (i >= 0) drop(i);
}

void FM_RecipeStore_setSlot(int slot, const char *file)
{
    /* While a request is open the bank shows what it asked for. */
    if (slot < 0 || slot >= FM_ED_RECIPE_SLOTS || state != IDLE) return;
    const int item = find(file);
    const int16_t now = (int16_t)(item >= 0 ? item : file[0] ? FM_ED_SLOT_UNREADABLE : FM_ED_SLOT_EMPTY);
    if (bank.slot[slot] == now) return;
    bank.slot[slot] = now;
    changed();
}

void FM_RecipeStore_setLoaded(const char *file, int with_changes)
{
    const int16_t item = (int16_t)find(file);
    if (bank.loaded == item && bank.loaded_changed == (with_changes != 0)) return;
    bank.loaded = item;
    bank.loaded_changed = with_changes != 0;
    changed();
}

void FM_RecipeStore_setUsed(const char *file, unsigned int order)
{
    const int i = find(file);
    if (i < 0 || items[i].used == order) return;
    items[i].used = (uint16_t)order;
    changed();
}

const struct FM_RecipeStoreRequest *FM_RecipeStore_request(void)
{
    return __atomic_load_n(&state, __ATOMIC_ACQUIRE) == REQUESTED ? &request : 0;
}

/* The recipe a save added, which has no file yet. */
static int added(void)
{
    for (int i = bank.count - 1; i >= 0; --i)
        if (!items[i].file[0]) return i;
    return -1;
}

void FM_RecipeStore_complete(int done, const char *file)
{
    if (state == IDLE) return;
    const int fresh = request.op == FM_RECIPE_SAVE && !request.file[0];
    const int item = fresh ? added() : find(request.file);
    if (done && item >= 0) {
        if (fresh) copy(items[item].file, file, sizeof items[item].file);
        else if (request.op == FM_RECIPE_ERASE) drop(item);
    } else if (!done) {
        ++failures;
        if (item >= 0) {
            if (fresh) drop(item);
            else if (request.op == FM_RECIPE_SAVE) items[item].look = undo.look;
            else if (request.op == FM_RECIPE_RENAME) memcpy(items[item].name, undo.name, sizeof undo.name);
            else if (request.op == FM_RECIPE_LOCK) items[item].is_protected = undo.is_protected;
        }
        memcpy(bank.slot, undo.slot, sizeof bank.slot);
    }
    changed();
    state = IDLE;
}
