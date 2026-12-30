#ifndef FM_BUTTON_LIFETIME_H
#define FM_BUTTON_LIFETIME_H
#include "../../resources/include/x70_trigger.h"

/* Shared X70/XPP trigger ownership. Only due() runs on a timer thread;
 * phase callbacks are delivered by the body's UI transport or input path. */
struct fm_button_lifetime {
    unsigned int key, delivered, canceled, hold;
    volatile unsigned int held, started, fired;
    void (*phase)(void *, enum x70_trigger_phase, unsigned int);
    void *context;
};

static inline void fm_button_phase(struct fm_button_lifetime *button,
                                   enum x70_trigger_phase phase)
{
    if (!button->canceled) button->phase(button->context, phase, button->key);
    if (phase == X70_TRIGGER_CANCEL) button->canceled = 1;
}

static inline void fm_button_begin(struct fm_button_lifetime *button, unsigned int key,
    int permitted, int hold, void (*phase)(void *, enum x70_trigger_phase, unsigned int),
    void *context)
{
    button->key = key;
    button->held = 1;
    button->delivered = 0;
    button->canceled = !permitted;
    button->hold = !!hold;
    button->phase = phase;
    button->context = context;
}

static inline int fm_button_due(struct fm_button_lifetime *button)
{
    unsigned int generation = ++button->fired;
    return button->held && button->hold && generation == button->started;
}

static inline void fm_button_notify(struct fm_button_lifetime *button, int shooting)
{
    if (button->held && button->hold && button->fired == button->started && !button->delivered) {
        button->delivered = 1;
        fm_button_phase(button, shooting ? X70_TRIGGER_HOLD : X70_TRIGGER_CANCEL);
    }
}

static inline void fm_button_cancel(struct fm_button_lifetime *button)
{
    if (button->held) fm_button_phase(button, X70_TRIGGER_CANCEL);
}

static inline void fm_button_release(struct fm_button_lifetime *button, int shooting)
{
    /* A timer deadline may precede release while its UI post follows it. */
    if (shooting) fm_button_notify(button, 1);
    button->held = 0;
    fm_button_phase(button, shooting ? X70_TRIGGER_RELEASE : X70_TRIGGER_CANCEL);
}
#endif
