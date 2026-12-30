#include "x70mod.h"
#include "fm_action.h"
#include "fm_mod_menu.h"
#include "x70_drive_modes.h"
#include "x70_menu.h"
#include "x70_stock_actions.h"
#include "fujimod_actions.h"
#include "../../include/fm_drive_offer.h"

#define VALUE_BADGE 0xff0005c7u     /* stock's badge beside "Color 0" */

/* x70_qfn.h, whose types need the build's saved-name tables. */
struct x70_qfn_binding;
extern const struct x70_qfn_binding *x70_qfn_binding_named(const char *name);
extern int x70_qfn_open_picker(const struct x70_qfn_binding *binding,
    void (*committed)(const struct x70_qfn_binding *, unsigned int key));

static struct FM_DriveOffer offer;

/* The setting id of the action's menu row. */
static unsigned int row_setting(FM_ActionId action)
{
    unsigned int i;
    for (i = 0; i < FM_modMenuNodeCount; ++i)
        if (FM_modMenuNodes[i].kind == FM_MenuKind_VALUE && FM_modMenuNodes[i].ref == FM_Id_number(action))
            return FM_ModMenu_bodySetting(FM_Id_make((uint16_t)(FM_ID_MOD_FIRST + i), 0));
    return 0;
}

static void native_apply(const void *context, unsigned int key)
{ x70_stock_action_native_ops.apply(context, key); }
X70_SHARED int FM_DriveOffer_left;
static void request_stock(const struct fujimod_action *action, unsigned int key)
{ FM_DriveOffer_left = offer.leave(native_apply, action, key); }
/* Stock's badge beside the option's value, like stock "Color 0". */
static void tile_value(unsigned int index, struct x70_menu_qtile_value *value)
{
    struct FM_ActionOption option;
    value->secondary = FM_Action_getOption(FM_Action_find(offer.action), (int)index + 1, &option) == FM_Result_DONE ?
        option.q_artwork.value : 0;
    value->primary = value->secondary ? VALUE_BADGE : 0;
}
X70_SHARED struct x70_drive_mode FM_DriveOffer_mode;

int FM_DriveOffer_add(const struct FM_DriveOffer *added)
{
    unsigned int setting;
    struct FM_Action action;
    FM_ActionId id;
    offer = *added;
    id = FM_Action_find(offer.action);
    setting = row_setting(id);
    if (!setting || FM_Action_get(id, &action) != FM_Result_DONE) return -95;
    FM_DriveOffer_mode = (struct x70_drive_mode){
        .icon = action.icon.value, .label = offer.label,
        .setting = setting, .first_key = 1, .count = offer.count,
        .labels = offer.labels, .value_names = offer.names, .tile_value = tile_value,
        .selected = offer.selected, .stock_selected = offer.stock_chosen, .request_stock = request_stock};
    return x70_drive_mode_register(&FM_DriveOffer_mode);
}
unsigned int FM_DriveOffer_commits(void) { return x70_drive_commit_generation(); }
int FM_DriveOffer_openPicker(void)
{
    const struct x70_qfn_binding *binding = x70_qfn_binding_named(offer.action);
    return binding ? x70_qfn_open_picker(binding, 0) : -95;
}
uint32_t FM_DriveOffer_icon(void) { return FM_DriveOffer_mode.icon; }
