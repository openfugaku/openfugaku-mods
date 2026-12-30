/* The adjustment column's saved CUSTOM SETTING store. Editable values are
 * held locally during SD card writes; the preview owns a live snapshot. */
#include "api.h"
#include "fm_recipe_editor.h"
#include "recipes.h"
#include "x70_mod_settings.h"
#include "x70_qfn.h"
#include "x70mod.h"
#include <string.h>

static const char *const actions[RECIPE_KEYS] = {
    [RECIPE_FILM] = "film_simulation", [RECIPE_WB] = "white_balance",
    [RECIPE_RED] = "wb_tuning_r", [RECIPE_BLUE] = "wb_tuning_b",
    [RECIPE_DR] = "drange", [RECIPE_HIGHLIGHT] = "highlight",
    [RECIPE_SHADOW] = "shadow", [RECIPE_COLOR] = "stillcolor",
    [RECIPE_SHARPNESS] = "sharpness", [RECIPE_NR] = "nr",
};

struct edit_store {
    struct recipe initial, draft;
    char filename[13];
    int folder, active, pending, written;
};
X70_SHARED static struct edit_store store;
extern int ui_apply_record_params_after_avout(void);

static int field_for(const struct FM_RecipeRow *row)
{
    const char *name = FM_Action_name(row->action);
    int i;
    for (i = 0; name && i < RECIPE_KEYS; ++i)
        if (actions[i] && !strcmp(name, actions[i])) return i;
    return -1;
}

/* Q/Fn enrollments backed by a menu expose positions as their action keys.
 * Recipes store the native setting keys, including registered extensions. */
static unsigned int option_key(const struct FM_RecipeRow *row,
                               const struct x70_qfn_binding *binding, unsigned int position)
{
    if (binding && binding->setting && binding->stock_choice) {
        const unsigned int index = row->reverse ? row->count - 1u - position : position;
        const unsigned int key = action_key(&binding->action, index);
        struct x70_qfn_stock_choice native;
        return binding->stock_choice(binding->setting->context, key, &native) ?
            native.key : X70_MOD_VALUE_NONE;
    }
    struct FM_ActionOption option;
    return FM_RecipeEditor_option(row, position, &option) ? option.key : X70_MOD_VALUE_NONE;
}

static int read_value(void *context, const struct FM_RecipeRow *row)
{
    const struct recipe *draft = &((struct edit_store *)context)->draft;
    if (row->source == FM_RecipeRow_CUSTOM) {
        if (!FM_CustomValues_has(&draft->custom, row->setting)) return -1;
        return FM_CustomValue_position(row->value, FM_CustomValues_get(&draft->custom, row->value));
    }
    const int field = field_for(row);
    if (field < 0) return -1;
    if ((field == RECIPE_RED || field == RECIPE_BLUE) && FM_BITS_TEST(draft->present,field))
        return row->zero + draft->values[field];
    const uint32_t key = recipes_edit_key(draft, field);
    if (key != X70_MOD_VALUE_NONE) {
        const struct x70_qfn_binding *binding = x70_qfn_binding_named(FM_Action_name(row->action));
        unsigned int i;
        for (i = 0; i < row->count; ++i)
            if (option_key(row, binding, i) == key) return (int)i;
        return -1;
    }
    /* An omitted stock field inherits its entry setting in the preview. */
    struct FM_Action action;
    if (FM_Action_get(row->action, &action) != FM_Result_DONE) return -1;
    return FM_RecipeEditor_position(row, action.current);
}

static int file_index(const struct edit_store *edit)
{
    int i;
    for (i = 0; i < recipes_catalog_count(); ++i) {
        const struct recipes_file *file = recipes_catalog_file(i);
        if (file && file->folder == edit->folder && !strcmp(file->file, edit->filename)) return i;
    }
    return -1;
}

/* Run this from the existing card service, including after the page closes. */
int recipes_edit_store_flush(void)
{
    if (!store.pending || recipes_status.busy) return 0;
    const int result = recipes_write(file_index(&store), &store.draft);
    if (result == -1) return 0;
    store.pending = 0;
    if (!result) store.written = 1;
    return result;
}

int recipes_edit_store_pending(void) { return store.pending; }

static int write_value(void *context, const struct FM_RecipeRow *row, unsigned int value)
{
    struct edit_store *edit = context;
    if (row->source == FM_RecipeRow_CUSTOM) {
        if (!recipes_edit_store_custom(&edit->draft, row->value, value)) return 0;
    } else {
        const int field = field_for(row);
        if (field < 0) return 0;
        if (field == RECIPE_RED || field == RECIPE_BLUE) {
            edit->draft.values[field] = (int)value - row->zero;
            FM_BITS_SET(edit->draft.present,field);
        } else {
            const struct x70_qfn_binding *binding = x70_qfn_binding_named(FM_Action_name(row->action));
            const unsigned int key = option_key(row, binding, value);
            if (key == X70_MOD_VALUE_NONE || !recipes_edit_choose_key(&edit->draft, field, key)) return 0;
        }
    }
    recipes_scope_update(&edit->draft);
    ui_apply_record_params_after_avout();
    edit->pending = 1;
    recipes_wake();
    return 1;
}

static void close_store(void *context, int keep)
{
    struct edit_store *edit = context;
    if (!keep) {
        edit->draft = edit->initial;
        /* A queued edit can be dropped until the first write starts. */
        edit->pending = edit->written;
        if (edit->pending) recipes_wake();
    }
    recipes_scope_end();
    ui_apply_record_params_after_avout();
    edit->active = 0;
}

int recipes_edit_store_open(int index, struct FM_RecipeEditorStore *out)
{
    const struct recipes_file *file = recipes_catalog_file(index);
    if (!file || file->protected || store.active || store.pending || recipes_status.busy) return 0;
    const struct recipe *recipe = recipes_recipe(index);
    if (!recipe) {
        (void)recipes_load(index);
        return 0;
    }
    store.initial = store.draft = *recipe;
    strcpy(store.filename, file->file);
    store.folder = file->folder;
    if (recipes_scope_begin(&store.draft) != 0) return 0;
    ui_apply_record_params_after_avout();
    store.active = 1;
    store.written = 0;
    *out = (struct FM_RecipeEditorStore){
        .read = read_value, .write = write_value, .close = close_store,
        .context = &store, .title = store.initial.name,
    };
    return 1;
}
