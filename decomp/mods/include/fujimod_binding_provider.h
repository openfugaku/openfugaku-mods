/* Optional XPP button operation provider; identities do not imply implementation. */
#ifndef FUJIMOD_BINDING_PROVIDER_H
#define FUJIMOD_BINDING_PROVIDER_H
#include "../lib/actions/include/fujimod_actions.h"
#include "../lib/resources/include/x70_trigger.h"
#include <bindings.generated.h>

/* Wrap real XPP enum references so the declaration reader can admit the same
 * identities without turning this marker into a runtime list. */
#ifdef FM_DECLARATIONS_READ
#define FM_READ_LEGACY_ACTION(name) FM_READ_LEGACY_ACTION(name)
#define FM_READ_LEGACY_BINDING(name) FM_READ_LEGACY_BINDING(name)
#else
#define FM_READ_LEGACY_ACTION(name) X70_ACTION_##name
#define FM_READ_LEGACY_BINDING(name) FUJIMOD_BINDING_##name
#endif

struct xpp_binding_trigger {
    int (*permitted)(void);
    void (*invoke)(void);
    /* Optional physical-button lifecycle; invoke remains the one-shot entry.
     * All phases run on the UI task. hold requests a backend-managed timer. */
    void (*phase)(enum x70_trigger_phase, unsigned int key);
    unsigned int hold;
    /* Optional: 0 at a press leaves that press (and its repeats and release) to stock, as an unbound
     * control. Absent: the provider takes every press it is permitted. */
    int (*claims)(void);
};
struct xpp_menu_item;
struct xpp_binding_provider {
    int binding;
    const struct fujimod_action *action;
    struct xpp_binding_trigger trigger;
    /* Optional control identifier from the selected body's binding catalog.
     * This name avoids target-specific generated indices. The default is used
     * only while that control has no saved user choice. */
    const char *default_control;
    /* The same action in native FUNCTION (Fn) SETTING, when offered there. */
    const struct xpp_menu_item *fn_item;
};
/* Zero-choice actions only. Registration does not perform an action. */
int bindings_xpp_register_provider(const struct xpp_binding_provider *);
#endif
