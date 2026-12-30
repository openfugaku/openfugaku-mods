/* Announce a bound control's applied option. Subscribers may present it
 * themselves; the stock indicator draws only when none does. */
#include "fujimod_bindings.h"
#include "x70_qfn.h"
#include "change.h"

static volatile int presented;

void FM_bindingChangePresented(void)
{
    presented = 1;
}

int bindings_announce_change(const struct x70_qfn_binding *binding,
                             unsigned int key)
{
    struct x70_qfn_stock_choice native;
    struct FM_BindingChanged change = {0, key};
    if (binding) {
        change.setting = x70_mod_setting_id_for_owner(binding->owner);
        if (binding->stock_choice && binding->setting &&
            binding->stock_choice(binding->setting->context, key, &native)) {
            change.setting = native.setting;
            change.key = native.key;
        }
    }
    presented = 0;
    FM_BindingChanged_emit(&change);
    return presented;
}
