/* A declared physical button owns its complete press/repeat/release lifetime. */
#ifndef XPP_BINDING_BUTTON_H
#define XPP_BINDING_BUTTON_H
#include "fujimod_binding_provider.h"
#include "../core/button_lifetime.h"
struct xpp_binding_button {
    struct fm_button_lifetime lifetime;
    const struct xpp_binding_trigger *trigger;
};
int xpp_binding_button_event(struct xpp_binding_button *, unsigned int key, unsigned int phase,
    int configured, int context, const struct xpp_binding_trigger *, int (*arm_hold)(void));
/* A button stock sends without a release: each press runs the one-shot entry once. No press is
 * held, so there is no HOLD, RELEASE or CANCEL to wait for. */
int xpp_binding_button_press_only(unsigned int phase, int context, const struct xpp_binding_trigger *);
int xpp_binding_button_due(struct xpp_binding_button *);
void xpp_binding_button_notify(struct xpp_binding_button *, int context);
void xpp_binding_button_cancel(struct xpp_binding_button *);
#endif
