/* The catalog's action provider: every Q/Fn enrollment is an action whose id
 * is FM_ID_CATALOG_FIRST plus its place in enrollment order.
 *
 * The enrollment still holds the old record, so this provider reads the old
 * record's calls: count, key, current, allowed, apply, caption, artwork and
 * name. It is the last reader once the Q/Fn library's other consumers move
 * to ids. */
#include "fm_action.h"
#include "fujimod_actions.h"
#include "x70_qfn.h"
#include <string.h>

typedef char catalog_numbers_fit[
    FM_ID_CATALOG_FIRST + X70_QFN_MAX - 1 <= FM_ID_CATALOG_LAST ? 1 : -1];

/* The enrollment an id names, or null: the ids are the enrollments' places,
 * and a declared action (the record's tree_node is set) has no second id. */
static const struct x70_qfn_binding *catalog_binding(FM_ActionId id)
{
    uint16_t number = FM_Id_number(id);
    unsigned int index;
    if (number < FM_ID_CATALOG_FIRST || number > FM_ID_CATALOG_LAST) return 0;
    index = (unsigned int)(number - FM_ID_CATALOG_FIRST);
    if (index >= x70_qfn_binding_count() || x70_qfn_binding_is_declared(index)) return 0;
    return x70_qfn_binding_at(index);
}

/* The enrollment's row status: 2 disabled, 3 hidden, which an action reads
 * as disabled and not as hidden. */
static int catalog_enabled(const struct x70_qfn_binding *binding)
{
    const struct x70_mod_setting *setting = binding->setting;
    return !setting || !setting->row_status || setting->row_status(setting->context) < 2;
}

static void catalog_text(struct FM_Text *out, const char *text)
{
    unsigned int length = 0;
    if (!text) return;
    while (text[length] && length + 1 < sizeof out->utf8) ++length;
    if (text[length])
        while (length && ((unsigned char)text[length] & 0xc0u) == 0x80u) --length;
    memcpy(out->utf8, text, length);
    out->utf8[length] = 0;
}

static enum FM_Result catalog_get(void *self, FM_ActionId id, struct FM_Action *out)
{
    const struct x70_qfn_binding *binding = catalog_binding(id);
    unsigned int count;
    (void)self;
    if (!binding || !out) return FM_Result_REJECTED;
    count = action_count(&binding->action);
    memset(out, 0, sizeof *out);
    out->kind = count ? (binding->action.directional ? FM_ActionKind_RANGE
                                                    : FM_ActionKind_CHOICE)
                      : FM_ActionKind_COMMAND;
    out->enabled = catalog_enabled(binding) != 0;
    out->count = (int)count;
    out->current = count ? action_current(&binding->action) : FM_ACTION_NONE;
    if (out->current == ACTION_VALUE_NONE) out->current = FM_ACTION_NONE;
    /* The old record's label is the row's: its name with the icon it draws.
     * The text id stays for a consumer that resolves stock's text itself. */
    out->label.resource = binding->label;
    catalog_text(&out->label, action_label(&binding->action));
    out->name = binding->name;
    out->short_label = binding->short_label;
    return FM_Result_DONE;
}

static enum FM_Result catalog_getOption(void *self, FM_ActionId id, int index,
                                        struct FM_ActionOption *out)
{
    const struct x70_qfn_binding *binding = catalog_binding(id);
    unsigned int count, key, artwork;
    (void)self;
    if (!binding || !out) return FM_Result_REJECTED;
    count = action_count(&binding->action);
    if (index < 0 || (unsigned int)index >= count) return FM_Result_REJECTED;
    key = action_key(&binding->action, (unsigned int)index);
    if (key == ACTION_VALUE_NONE) return FM_Result_REJECTED;
    memset(out, 0, sizeof *out);
    out->key = key;
    out->allowed = catalog_enabled(binding) && action_allowed(&binding->action, key);
    action_caption(&binding->action, key, out->caption.utf8, sizeof out->caption.utf8);
    artwork = action_artwork(&binding->action, key);
    out->artwork.kind = artwork ? FM_IconKind_ARTWORK : FM_IconKind_NONE;
    out->artwork.value = artwork;
    out->name = action_name(&binding->action, key);
    return FM_Result_DONE;
}

/* The old record finds a key and a saved name without reading each option's
 * caption, artwork and availability. */
static int catalog_optionIndex(void *self, FM_ActionId id, uint32_t key)
{
    const struct x70_qfn_binding *binding = catalog_binding(id);
    (void)self;
    if (!binding || key == FM_ACTION_NONE) return -1;
    return action_index(&binding->action, key);
}

static int catalog_optionNamed(void *self, FM_ActionId id, const char *name)
{
    const struct x70_qfn_binding *binding = catalog_binding(id);
    unsigned int key;
    (void)self;
    if (!binding) return -1;
    key = action_named(&binding->action, name);
    return key == ACTION_VALUE_NONE ? -1 : action_index(&binding->action, key);
}

/* The old record has no preview: a choice is shown by applying it. */
static enum FM_Result catalog_preview(void *self, FM_ActionId id, uint32_t key)
{
    (void)self;
    if (!catalog_binding(id)) return FM_Result_REJECTED;
    return key == FM_ACTION_NONE ? FM_Result_DONE : FM_Result_REJECTED;
}

static enum FM_Result catalog_apply(void *self, FM_ActionId id, uint32_t key)
{
    const struct x70_qfn_binding *binding = catalog_binding(id);
    unsigned int count;
    (void)self;
    if (!binding || !catalog_enabled(binding)) return FM_Result_REJECTED;
    count = action_count(&binding->action);
    if (!count) {
        /* A command: what bindings_action_step does for one today. */
        if (key != FM_ACTION_NONE || !binding->fn_action || !binding->setting)
            return FM_Result_REJECTED;
        binding->fn_action(binding->setting->context);
        return FM_Result_DONE;
    }
    if (key == FM_ACTION_NONE) return FM_Result_REJECTED;
    return action_apply(&binding->action, key) ? FM_Result_DONE : FM_Result_REJECTED;
}

/* A declared action's own provider answers its name: the enrollment the
 * build wrote this record for is that action, not a second one. */
static FM_ActionId catalog_find(void *self, const char *name)
{
    unsigned int index, count = x70_qfn_binding_count();
    (void)self;
    if (!name || !*name) return FM_ACTION_NONE;
    for (index = 0; index < count; ++index) {
        const struct x70_qfn_binding *binding = x70_qfn_binding_at(index);
        if (binding && !x70_qfn_binding_is_declared(index) &&
            !strcmp(binding->name, name))
            return FM_Id_make((uint16_t)(FM_ID_CATALOG_FIRST + index), 0);
    }
    return FM_ACTION_NONE;
}

static const char *catalog_name(void *self, FM_ActionId id)
{
    const struct x70_qfn_binding *binding = catalog_binding(id);
    (void)self;
    return binding ? binding->name : 0;
}

static const struct FM_ActionProvider catalog_provider = {
    catalog_get, catalog_getOption, catalog_preview, catalog_apply, 0, catalog_find,
    catalog_optionIndex, catalog_optionNamed,
    .name = catalog_name,
};

const struct x70_qfn_binding *x70_qfn_binding_for_action(FM_ActionId id)
{
    const struct x70_qfn_binding *binding = catalog_binding(id);
    struct FM_Action action;
    if (binding) return binding;
    if (FM_Action_get(id, &action) != FM_Result_DONE || !action.name) return 0;
    return x70_qfn_binding_named(action.name);
}

void x70_qfn_catalog_boot(void)
{
    (void)FM_Action_registerProvider(&catalog_provider, FM_ID_CATALOG_FIRST,
                                     FM_ID_CATALOG_LAST);
}
