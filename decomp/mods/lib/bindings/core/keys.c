/* lib/bindings: a button acting as another button (fujimod_key_bindings.h).
 * The selected body's catalog lists the buttons it has. */
#include "bindings_catalog.h"
#include "fujimod_bindings.h"
#include "fujimod_key_bindings.h"
#include "fm_input.h"

int bindings_key_control(int binding)
{
    switch (binding) {
#define KEY_CONTROL(binding_id, control_id, label) \
    case FUJIMOD_BINDING_##binding_id: return FUJIMOD_CONTROL_##control_id;
    FUJIMOD_KEY_BINDINGS(KEY_CONTROL)
#undef KEY_CONTROL
    default: return -1;
    }
}

const char *bindings_key_label(int binding)
{
    switch (binding) {
#define KEY_LABEL(binding_id, control_id, label) case FUJIMOD_BINDING_##binding_id: return label;
    FUJIMOD_KEY_BINDINGS(KEY_LABEL)
#undef KEY_LABEL
    default: return 0;
    }
}

int bindings_key_allowed(int control, int binding)
{
    int target = bindings_key_control(binding);
    return target >= 0 && target != control && control >= 0 && control < FUJIMOD_CONTROL_COUNT &&
        fujimod_controls[control].kind == FUJIMOD_CONTROL_BUTTON;
}

int bindings_key_answer(int binding, int pressed)
{
    /* A body whose catalog offers no key binding has no target at all. */
    int target = bindings_key_control(binding);
    if (target < 0 || !pressed || (!bindings_stock_shooting() &&
        !(binding == FUJIMOD_BINDING_AS_QUICK_MENU_BUTTON && bindings_stock_quick_menu_open()))) return 0;
    return FM_INPUT_KEY_TO_STOCK(fujimod_controls[target].increase);
}

int bindings_fn_key_answer(unsigned int code, int pressed)
{
    int quick = bindings_key_control(FUJIMOD_BINDING_AS_QUICK_MENU_BUTTON);
    if (!pressed || quick < 0 || code == fujimod_controls[quick].increase ||
        !bindings_stock_fn_quick_menu(code)) return 0;
    return bindings_key_answer(FUJIMOD_BINDING_AS_QUICK_MENU_BUTTON, pressed);
}

unsigned int FM_Binding_keyActingAs(unsigned int code)
{
    int index, quick;
    for (index = 0; index < FUJIMOD_CONTROL_COUNT; ++index) {
        const struct fujimod_control *control = &fujimod_controls[index];
        int binding = fujimod_bindings[index];
        if (control->kind != FUJIMOD_CONTROL_BUTTON || code != control->increase) continue;
        if (bindings_key_allowed(index, binding))
            return fujimod_controls[bindings_key_control(binding)].increase;
        /* A button's own binding goes before its Fn function. */
        if (binding != FUJIMOD_BINDING_STOCK) return code;
        break;
    }
    quick = bindings_key_control(FUJIMOD_BINDING_AS_QUICK_MENU_BUTTON);
    return quick >= 0 && bindings_stock_fn_quick_menu(code) ? fujimod_controls[quick].increase : code;
}
