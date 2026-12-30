/* X-T20 mod Fn action identities have one card-backed owner: lib/menu. */
#include "x70mod.h"
#include "xpp_menu_entries.h"
#include "xpp_settings.h"
#include "../../settings/generated/controls_function.h"

static settings_controls_function_t function_assignments;
static settings_controls_function_t checkpoint_assignments;
static char function_settings_buffer[512];
static unsigned int pending_fn_slots;
static struct x70_settings_file function_settings;

static x70_action_t *function_slot(settings_controls_function_t *assignments,
                                   unsigned int slot)
{
    /* X-T20 order: Fn1–Fn5, AE-L/AF-L, Fn6, Fn7. The common schema also
     * carries fields for function buttons this body does not have. */
    switch (slot) {
    case 0: return &assignments->fn1;
    case 1: return &assignments->fn2;
    case 2: return &assignments->fn3;
    case 3: return &assignments->fn4;
    case 4: return &assignments->fn5;
    case 5: return &assignments->ae_af_l;
    case 6: return &assignments->fn6;
    case 7: return &assignments->fn7;
    default: return 0;
    }
}

const struct xpp_menu_item *xpp_menu_fn_action_item(unsigned int identity)
{
    const struct xpp_menu_item *item;
    extern const struct xpp_menu_item __x70_menu_items_start[];
    extern const struct xpp_menu_item __x70_menu_items_end[];
    if (!identity) return 0;
    for (item = __x70_menu_items_start; item < __x70_menu_items_end; ++item)
        if (item->fn_action_identity == identity && item->fn_action && !item->page &&
            !item->value && !item->choices && !item->dynamic_choices)
            return item;
    return 0;
}

int xpp_menu_fn_assignment_saved(unsigned int slot)
{
    const x70_action_t *value = function_slot(&function_assignments, slot);
    return value && xpp_menu_fn_action_item(*value) != 0;
}

static int decode_function_assignments(const char *text, int length)
{
    settings_controls_function_t candidate;
    unsigned int slot, pending = pending_fn_slots;
    if (json_parse_settings_controls_function_with_len(text, length, &candidate)) return -22;
    /* Preserve edits made before the initial settings read finished. */
    for (slot = 0; slot < 8; ++slot)
        if (pending & (1u << slot))
            *function_slot(&candidate, slot) = *function_slot(&function_assignments, slot);
    function_assignments = candidate;
    for (slot = 0; slot < 8; ++slot)
        if (xpp_menu_fn_assignment_restore(slot, 0)) return -22;
    for (slot = 0; slot < 8; ++slot) {
        x70_action_t identity = *function_slot(&function_assignments, slot);
        const struct xpp_menu_item *item = xpp_menu_fn_action_item(identity);
        /* Keep an identity whose provider is not in this card. If the mod is
         * enabled later, its assignment can be restored from the same section. */
        if (item && xpp_menu_fn_assignment_restore(slot, item)) return -22;
    }
    xpp_menu_fn_assignment_checkpoint();
    xpp_menu_fn_assignment_loaded();
    pending_fn_slots = 0;
    if (pending) FM_NativeSettingsRequestSave(&function_settings, 0);
    return 1;
}

static int encode_function_assignments(struct x70_json_writer *writer)
{
    return json_emit_settings_controls_function(&function_assignments, 0, writer);
}

X70_SHARED static struct x70_settings_file function_settings =
    X70_SETTINGS_SECTION("controls.function", decode_function_assignments,
                         encode_function_assignments, function_settings_buffer,
                         sizeof function_settings_buffer, 0);
XPP_SETTINGS_FILE(function_settings);

void xpp_menu_fn_assignment_selected(unsigned int slot,
                                     const struct xpp_menu_item *item)
{
    x70_action_t *value;
    x70_action_t next;
    if (slot >= 8 || !(value = function_slot(&function_assignments, slot))) return;
    next = item && item->fn_action_identity
        ? (x70_action_t)item->fn_action_identity : X70_ACTION_UNSET;
    if (*value == next) return;
    *value = next;
    if (x70_settings_loaded(&function_settings))
        FM_NativeSettingsRequestSave(&function_settings, 0);
    else
        pending_fn_slots |= 1u << slot;
}

void xpp_menu_fn_assignment_checkpoint(void)
{
    checkpoint_assignments = function_assignments;
}

void xpp_menu_fn_assignment_restore_checkpoint(unsigned int slot)
{
    x70_action_t *value, *checkpoint;
    if (slot >= 8 || !(value = function_slot(&function_assignments, slot)) ||
        !(checkpoint = function_slot(&checkpoint_assignments, slot)) || *value == *checkpoint)
        return;
    *value = *checkpoint;
    if (x70_settings_loaded(&function_settings))
        FM_NativeSettingsRequestSave(&function_settings, 0);
    else
        pending_fn_slots |= 1u << slot;
}
