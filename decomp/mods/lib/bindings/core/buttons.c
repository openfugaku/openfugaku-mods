/* Physical trigger lifetimes. Timers post; callbacks execute on the UI task. */
#include "api.h"
#include <string.h>
#include "x70_menu.h"
#include "x70_qfn.h"
#include "bindings_catalog.h"
#include "buttons.h"
#include "button_lifetime.h"
#include "x70_lifetime.h"
#include "fm_control_hold.h"

#define HOLD_MESSAGE 0x464d4800u
#define SLOTS (FUJIMOD_CONTROL_COUNT + X70_QFN_BUTTONS)
X70_SHARED unsigned int bindings_hold_ms = 400;
X70_SHARED unsigned int bindings_double_tap_ms = 300;
X70_SHARED int bindings_trigger_status;
extern volatile int fujimod_binding_actions_applied;
struct button {
    struct fm_button_lifetime lifetime;
    struct x70_timer timer;
};
X70_SHARED static struct button buttons[SLOTS];

static void due(unsigned int slot)
{
    struct button *button = &buttons[slot];
    if (fm_button_due(&button->lifetime))
        if (ui_send_event(button->lifetime.key, HOLD_MESSAGE | slot)) bindings_trigger_status = -5;
}
#define CONTROL_TIMER(id, name) static void due_##name(void) { due(FUJIMOD_CONTROL_##id); }
FUJIMOD_CONTROL_FIELDS(CONTROL_TIMER)
#undef CONTROL_TIMER
#define FN_TIMER(n) static void due_fn##n(void) { due(FUJIMOD_CONTROL_COUNT + n); }
FN_TIMER(0) FN_TIMER(1) FN_TIMER(2) FN_TIMER(3)
FN_TIMER(4) FN_TIMER(5) FN_TIMER(6) FN_TIMER(7)
static void (*const timers[SLOTS])(void) = {
#define CONTROL_TIMER(id, name) due_##name,
    FUJIMOD_CONTROL_FIELDS(CONTROL_TIMER)
#undef CONTROL_TIMER
    due_fn0, due_fn1, due_fn2, due_fn3, due_fn4, due_fn5, due_fn6, due_fn7
};

int bindings_button_event(unsigned int key, unsigned int operation, unsigned int phase, int shooting)
{
    unsigned int slot;
    if (!shooting)
        for (slot = 0; slot < SLOTS; ++slot)
            fm_button_cancel(&buttons[slot].lifetime);
    if ((operation & ~31u) == HOLD_MESSAGE) {
        slot = operation & 31u;
        if (slot < SLOTS) {
            struct button *button = &buttons[slot];
            if (key == button->lifetime.key) fm_button_notify(&button->lifetime, shooting);
        }
        return 1; /* A stale timer message never becomes a stock press. */
    }
    for (slot = 0; slot < SLOTS; ++slot) {
        struct button *button = &buttons[slot];
        if (!button->lifetime.held || key != button->lifetime.key) continue;
        if (phase == X70_MENU_KEY_RELEASE) fm_button_release(&button->lifetime, shooting);
        return 1;
    }
    return 0;
}

static struct FM_ControlHold *holds;

void FM_ControlHold_register(struct FM_ControlHold *hold)
{
    hold->next = holds;
    holds = hold;
}

unsigned int FM_ControlHold_doubleTapMs(void) { return READ(bindings_double_tap_ms); }

static const struct FM_ControlHold *hold_of(const char *action)
{
    const struct FM_ControlHold *hold;
    for (hold = holds; hold; hold = hold->next)
        if (!strcmp(hold->action, action)) return hold;
    return 0;
}

static void hold_phase(void *context, enum x70_trigger_phase phase, unsigned int key)
{
    const struct FM_ControlHold *hold = context;
    hold->phase(phase, key);
}

int bindings_button_start(unsigned int slot, unsigned int key,
                          const struct x70_qfn_binding *action)
{
    const struct FM_ControlHold *hold;
    struct button *button;
    unsigned int holds_time;
    if (slot >= SLOTS || !action) return 0;
    hold = action->trigger_phase || !action->name ? 0 : hold_of(action->name);
    if (!action->trigger_phase && !hold) return 0;
    holds_time = hold ? 1 : action->trigger_hold;
    button = &buttons[slot];
    if (button->lifetime.held) return 1;
    /* Denied actions still own repeats and their paired release. */
    if (hold) fm_button_begin(&button->lifetime, key, 1, 1, hold_phase, (void *)hold);
    else fm_button_begin(&button->lifetime, key, 1,
        action->trigger_hold, action->trigger_phase, action->setting->context);
    button->lifetime.canceled = action->setting->row_status &&
        action->setting->row_status(action->setting->context) >= 2;
    if (button->lifetime.canceled) return 1;
    if (holds_time) {
        ++button->lifetime.started;
        if (x70_timer_start(&button->timer, X70_TIMER_ONESHOT, bindings_hold_ms, timers[slot])) {
            --button->lifetime.started;
            bindings_trigger_status = -16;
            button->lifetime.canceled = 1; /* Still own repeats and the paired release. */
            return 1;
        }
    }
    fm_button_phase(&button->lifetime, X70_TRIGGER_PRESS);
    WRITE(fujimod_binding_actions_applied, READ(fujimod_binding_actions_applied) + 1);
    return 1;
}
