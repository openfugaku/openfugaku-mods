/* An image whose mods declare no action for a control still builds the adapter. */
#include "../../xpp/declared.c"

#include <assert.h>

volatile unsigned char ui_capture_state, ui_capture_block;
unsigned int bindings_double_tap_ms = 300;
int x70_menu_rec_without_active_menu(void) { return 0; }
fujimod_binding_t fujimod_binding_from_name(const char *name) { (void)name; return FUJIMOD_BINDING_STOCK; }
int bindings_xpp_register_provider(const struct xpp_binding_provider *provider) { (void)provider; return -1; }
bool FM_Action_isEnabled(FM_ActionId id) { (void)id; return false; }
enum FM_Result FM_Action_get(FM_ActionId id, struct FM_Action *out) { (void)id; (void)out; return FM_Result_REJECTED; }
int FM_Action_optionIndex(FM_ActionId id, uint32_t key) { (void)id; (void)key; return -1; }
enum FM_Result FM_Action_getOption(FM_ActionId id, int index, struct FM_ActionOption *out)
{ (void)id; (void)index; (void)out; return FM_Result_REJECTED; }
enum FM_Result FM_Action_apply(FM_ActionId id, uint32_t key) { (void)id; (void)key; return FM_Result_REJECTED; }

int main(void)
{
    struct FM_ControlHold hold = {.action = "snap_focus"};
    boot_subscriber();
    FM_ControlHold_register(&hold);
    assert(!bindings_declared_status && FM_ControlHold_doubleTapMs() == 300);
    return 0;
}
