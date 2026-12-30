/* The actions the mods declare for controls (FM_ASSIGN_CONTROL), enrolled as
 * this adapter's providers. A press runs a command, or steps a value to its
 * next option, while the action is enabled. */
#include "x70mod.h"
#include "fm_action_declare.h"
#include "fm_action_declarations.h"
#include "fm_event.h"
#include "x70_menu.h"
#include "fujimod_binding_provider.h"
#include "fujimod_bindings.h"
#include "fm_control_hold.h"
#include <string.h>

/* The capture bytes lib/settings' save gate reads. */
extern volatile unsigned char ui_capture_state, ui_capture_block;

__attribute__((unused)) static int permitted(const struct FM_ActionDecl *action, FM_ActionId id)
{
    if (!x70_menu_rec_without_active_menu() || !FM_Action_isEnabled(id)) return 0;
    if (!action->run) {
        /* A value changes between captures only. */
        const unsigned int capture = READ(ui_capture_state);
        if ((capture != 0 && capture != 2) || READ(ui_capture_block)) return 0;
    }
    return 1;
}

/* The next option after the current one that the action takes, wrapping. */
static void step(FM_ActionId id)
{
    static struct FM_Action state;
    static struct FM_ActionOption option;
    int count, index, tries;
    if (FM_Action_get(id, &state) != FM_Result_DONE) return;
    count = state.count;
    index = state.current == FM_ACTION_NONE ? -1 : FM_Action_optionIndex(id, state.current);
    for (tries = 0; tries < count; ++tries) {
        index = index + 1 < count ? index + 1 : 0;
        if (FM_Action_getOption(id, index, &option) == FM_Result_DONE &&
            FM_Action_apply(id, option.key) == FM_Result_DONE) return;
    }
}

__attribute__((unused)) static void invoke(const struct FM_ActionDecl *action, FM_ActionId id)
{
    if (action->run) (void)FM_Action_apply(id, FM_ACTION_NONE);
    else step(id);
}

#define DECLARED_ACTION(name, saved) \
    extern const struct FM_ActionDecl FM_actionDecl_##name; \
    static const char *label_##name(const struct fujimod_action *action) \
    { (void)action; return FM_actionDecl_##name.label; } \
    static int permitted_##name(void) \
    { return permitted(&FM_actionDecl_##name, FM_Id_make(FM_ACTION_##name, 0)); } \
    static void invoke_##name(void) \
    { invoke(&FM_actionDecl_##name, FM_Id_make(FM_ACTION_##name, 0)); } \
    static const struct fujimod_action_ops operations_##name = {.label = label_##name}; \
    static const struct fujimod_action action_##name = {&operations_##name, 0}; \
    static struct xpp_binding_provider provider_##name = { \
        .action = &action_##name, .trigger = {.permitted = permitted_##name, .invoke = invoke_##name}};
FM_MOD_CONTROL_ACTIONS(DECLARED_ACTION)

int bindings_declared_status;

/* The providers are this file's, so a hold reaches the press handling
 * whichever of its registration and the enrollment runs first. */
void FM_ControlHold_register(struct FM_ControlHold *hold)
{
#define DECLARED_HOLD(name, saved) \
    if (!strcmp(saved, hold->action)) { \
        provider_##name.trigger.claims = hold->claims; \
        provider_##name.trigger.phase = hold->phase; \
        provider_##name.trigger.hold = 1; \
    }
    FM_MOD_CONTROL_ACTIONS(DECLARED_HOLD)
    (void)hold;
}

unsigned int FM_ControlHold_doubleTapMs(void) { return READ(bindings_double_tap_ms); }

/* A computed value that lists nothing on this body (one that follows an action
 * the body does not have) would be a choice that does nothing. */
static int lists_options(const struct FM_ActionDecl *action)
{ return !action->count || action->count(0) > 0; }

__attribute__((unused)) static void enroll(struct xpp_binding_provider *provider, const struct FM_ActionDecl *action, const char *saved)
{
    int result;
    if (!action->run && !((action->value || (action->read && action->write)) && lists_options(action))) return;
    provider->binding = (int)fujimod_binding_from_name(saved);
    result = bindings_xpp_register_provider(provider);
    if (result) bindings_declared_status = result;
}

static void initialize(void)
{
#define DECLARED_ENROLL(name, saved) enroll(&provider_##name, &FM_actionDecl_##name, saved);
    FM_MOD_CONTROL_ACTIONS(DECLARED_ENROLL)
}
FM_ON(FM_BootSettings, initialize);
