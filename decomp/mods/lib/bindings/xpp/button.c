#include "button.h"

static void event(void *context, enum x70_trigger_phase phase, unsigned int key)
{
    struct xpp_binding_button *button = context;
    if (button->trigger->phase) button->trigger->phase(phase, key);
    else if (phase == X70_TRIGGER_PRESS) button->trigger->invoke();
}

int xpp_binding_button_event(struct xpp_binding_button *button, unsigned int key,
    unsigned int phase, int configured, int context, const struct xpp_binding_trigger *trigger,
    int (*arm_hold)(void))
{
    if (!context) fm_button_cancel(&button->lifetime);
    if (button->lifetime.held) {
        if (key != button->lifetime.key) return 0;
        if (phase == 0x80u) fm_button_release(&button->lifetime, context);
        return 1;
    }
    if (phase != 0 || !configured || !context || !trigger ||
        !trigger->permitted || !trigger->invoke || (trigger->hold && !trigger->phase)) return 0;
    if (trigger->claims && !trigger->claims()) return 0;     /* this press stays stock's */
    button->trigger = trigger;
    fm_button_begin(&button->lifetime, key, 1, trigger->hold, event, button);
    button->lifetime.canceled = !trigger->permitted();
    if (button->lifetime.canceled) return 1;
    if (trigger->hold) {
        ++button->lifetime.started;
        if (!arm_hold || arm_hold()) {
            --button->lifetime.started;
            button->lifetime.canceled = 1;
            return 1;
        }
    }
    fm_button_phase(&button->lifetime, X70_TRIGGER_PRESS);
    return 1;
}

int xpp_binding_button_press_only(unsigned int phase, int context,
    const struct xpp_binding_trigger *trigger)
{
    if (!context || !trigger || !trigger->permitted || !trigger->invoke) return 0;
    if (trigger->claims && !trigger->claims()) return 0;
    if (phase == 0 && trigger->permitted()) trigger->invoke();
    return 1;
}

int xpp_binding_button_due(struct xpp_binding_button *button)
{
    return fm_button_due(&button->lifetime);
}

void xpp_binding_button_notify(struct xpp_binding_button *button, int context)
{
    fm_button_notify(&button->lifetime, context);
}

void xpp_binding_button_cancel(struct xpp_binding_button *button)
{
    fm_button_cancel(&button->lifetime);
}
