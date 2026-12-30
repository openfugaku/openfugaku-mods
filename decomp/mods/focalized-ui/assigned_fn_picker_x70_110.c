/* Present an enrolled Fn value over the recording display. The enrollment
 * keeps ownership of the temporary value and of the final setting write. */
#include "target_facts.generated.h"

#if FOCALIZED_FOCAL_OWNED_CONTROLLERS
#include "api.h"
#include "assets.h"
#include "Artwork.h"
#include "fm_action.h"
#include "fm_event.h"
#include "fm_menu_declarations.h"
#include "fm_menu_declare.h"
#include "fm_mod_menu.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "menu_live_picker.h"
#include "shooting_shortcuts.h"
#include "x70_action_resources.h"
#include "x70_menu.h"
#include "x70_qfn.h"

typedef void (*fn_committed)(const struct x70_qfn_binding *, unsigned int);
extern int ui_apply_record_params_after_avout(void);

static X70_SHARED struct {
    unsigned int reserved;
    const struct x70_qfn_binding *binding;
    fn_committed committed;
} request;

static X70_SHARED struct {
    const struct x70_qfn_binding *binding;
    FM_ActionId action;
    unsigned int setting;
    uint16_t generation;
} picker;

/* A late cleanup from a previous menu instance cannot touch a newly
 * opened transaction. The action provider owns the number, not the handle. */
static FM_ActionId picker_action(void)
{
    return FM_Id_make(FM_ID_FOCAL_FN_PICKER, picker.generation);
}

static int picker_active(FM_ActionId id)
{
    return picker.binding && id == picker_action();
}

/* The declaration has real action keys. The legacy Q/Fn transaction may
 * stage different keys for the same options, so translate by position. */
static enum FM_Result get(void *self, FM_ActionId id, struct FM_Action *out)
{
    struct FM_ActionOption option;
    unsigned int staged;
    (void)self;
    if (!picker_active(id) || FM_Action_get(picker.action, out) != FM_Result_DONE)
        return FM_Result_REJECTED;
    if (x70_qfn_current(picker.setting, &staged)) {
        const int index = action_index(&picker.binding->action, staged);
        if (FM_Action_getOption(picker.action, index, &option) == FM_Result_DONE)
            out->current = option.key;
    }
    return FM_Result_DONE;
}

static enum FM_Result get_option(void *self, FM_ActionId id, int index, struct FM_ActionOption *out)
{
    (void)self;
    return picker_active(id) ? FM_Action_getOption(picker.action, index, out) : FM_Result_REJECTED;
}

static enum FM_Result stage(uint32_t key)
{
    unsigned int staged;
    const int index = FM_Action_optionIndex(picker.action, key);
    if (index < 0) return FM_Result_REJECTED;
    const unsigned int value = action_key(&picker.binding->action, (unsigned int)index);
    if (value == ACTION_VALUE_NONE ||
        !action_allowed(&picker.binding->action, value) ||
        !x70_qfn_apply(picker.setting, value) ||
        !x70_qfn_current(picker.setting, &staged) || staged != value)
        return FM_Result_REJECTED;
    return FM_Result_DONE;
}

static enum FM_Result preview(void *self, FM_ActionId id, uint32_t key)
{
    (void)self;
    if (!picker_active(id)) return FM_Result_REJECTED;
    if (key == FM_ACTION_NONE) {
        x70_qfn_snapshot(0x51, picker.setting);
    } else {
        const enum FM_Result result = stage(key);
        if (result != FM_Result_DONE) return result;
    }
    x70_menu_redraw();
    FM_FocalHost_changed();
    return FM_Result_DONE;
}

static enum FM_Result apply(void *self, FM_ActionId id, uint32_t key)
{
    (void)self;
    if (!picker_active(id) || stage(key) != FM_Result_DONE) return FM_Result_REJECTED;
    FM_QFn_endDirectPicker(1);
    ui_apply_record_params_after_avout();
    return FM_Result_DONE;
}

static const struct FM_ActionProvider provider = {get, get_option, preview, apply};
static void register_action(void)
{
    (void)FM_Action_registerProvider(&provider, FM_ID_FOCAL_FN_PICKER, FM_ID_FOCAL_FN_PICKER);
}
FM_ON(FM_BootScreenOn, register_action);

int Focalized_assignedFnCount(uint32_t parent)
{
    (void)parent;
    return picker.binding != 0;
}

void Focalized_assignedFnNode(uint32_t item, struct FM_MenuNode *out)
{
    struct FM_Action action;
    (void)item;
    out->kind = FM_MenuKind_VALUE;
    out->detail_view = FM_VIEW_MenuLivePicker;
    out->action = picker_action();
    if (get(0, out->action, &action) == FM_Result_DONE) out->label = action.label;
}

FM_MENU(focalized_assigned_fn, PAGE("FUNCTION",
    ROWS(Focalized_assignedFnCount, Focalized_assignedFnNode)), INTERFACE);

static FM_MenuId picker_row(void)
{
    return FM_ModMenu_computedRow(FM_MENU_focalized_assigned_fn__rows, 0);
}

static int picker_artwork(const struct FM_ActionOption *option,
                          struct Focal_ResolvedArtwork *artwork)
{
    const struct FM_Icon icon = option->artwork.kind == FM_IconKind_NONE ?
        option->q_artwork : option->artwork;
    if (icon.kind != FM_IconKind_ARTWORK) return 0;
    Focalized_x70ResolveArtwork(icon.value, artwork);
    return artwork->id && artwork->width && artwork->height;
}

static void picker_option_at(int index, struct Focal_PickerOption *out)
{
    struct FM_ActionOption option;
    struct Focal_ResolvedArtwork artwork;
    if (FM_Action_getOption(picker.action, index, &option) != FM_Result_DONE) return;
    struct x70_qfn_stock_choice stock;
    const struct x70_qfn_binding *binding = picker.binding;
    const unsigned int key = action_key(&binding->action, (unsigned int)index);
    if (binding->stock_choice && key != ACTION_VALUE_NONE &&
        binding->stock_choice(binding->setting->context, key, &stock) &&
        Focalized_stockPickerOption(stock.setting, stock.key, out)) return;

    Focal_textSet(&out->name, option.caption.utf8[0] || !option.caption.resource ?
        option.caption.utf8 : x70_action_resource_caption(option.caption.resource, 1));
    Focal_textSet(&out->description, option.description.resource ?
        x70_action_resource_caption(option.description.resource, 0) : option.description.utf8);
    if (picker_artwork(&option, &artwork)) {
        out->artwork = artwork.id;
        out->artwork_width = artwork.width;
        out->artwork_height = artwork.height;
    } else {
        out->text_chip = 1;
        out->fit_text_chip = 1;
        out->text_preview = 1;
    }
}

static void picker_option(FM_MenuId row, uint32_t key, struct Focal_PickerOption *out)
{
    (void)row;
    picker_option_at(FM_Action_optionIndex(picker.action, key), out);
}

const struct Focalized_MenuLivePickerBody *Focalized_assignedFnPicker(FM_MenuId row)
{
    static const struct Focalized_MenuLivePickerBody list = {.option = picker_option};
    static const struct Focalized_MenuLivePickerBody strip = {
        .option = picker_option, .focus_marker_only = 1,
    };
    if (!picker.binding || row != picker_row()) return 0;

    struct FM_Action action;
    if (FM_Action_get(picker.action, &action) != FM_Result_DONE) return &list;
    /* Choose the wheel presentation at open. One option may lack artwork
     * in a stock strip, so its checkmark must not depend on the focused row. */
    for (int index = 0; index < action.count; ++index) {
        struct Focal_PickerOption option = {0};
        picker_option_at(index, &option);
        if (option.artwork) return &strip;
    }
    return &list;
}

void Focalized_assignedFnPickerCancel(void)
{
    if (!picker.binding) return;
    FM_QFn_endDirectPicker(0);
    picker.binding = 0;
}

static void open_picker(void)
{
    const struct x70_qfn_binding *binding = request.binding;
    const fn_committed committed = request.committed;
    __sync_lock_release(&request.reserved);
    struct FM_Action action;
    const FM_ActionId id = FM_Action_find(binding->name);
    if (picker.binding || FM_Action_get(id, &action) != FM_Result_DONE ||
        !action.enabled || action.busy || !action.count ||
        FM_QFn_beginDirectPicker(binding, committed)) return;
    ++picker.generation;
    picker.action = id;
    picker.setting = x70_mod_setting_id_for_owner(binding->owner);
    picker.binding = binding;
    if (!Focalized_openShootingPicker(picker_row()))
        Focalized_assignedFnPickerCancel();
}

int FM_QFn_openDirectPicker(const struct x70_qfn_binding *binding, fn_committed committed)
{
    if (!__sync_bool_compare_and_swap(&request.reserved, 0, 1)) return -16;
    request.binding = binding;
    request.committed = committed;
    const int result = x70_menu_post(open_picker);
    if (result) __sync_lock_release(&request.reserved);
    return result;
}
#endif
