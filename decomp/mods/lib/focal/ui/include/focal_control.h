#ifndef FOCAL_CONTROL_H
#define FOCAL_CONTROL_H

/* Controls: a value editor's row of fields or a slider, after UIKit's
 * UIDatePicker and UISlider, taking keys through focus like any other
 * component. A control owns its layer and is modal: every key that reaches
 * it is its own. LEFT and RIGHT move between its fields, UP, DOWN and the
 * dial step the focused one, ACTIVATE accepts and BACK cancels; the app
 * keeps the values and decides what each does. A control declared while
 * nothing is focused (the page holding it was just pushed) takes focus.
 *
 *   FOCAL_CONTROL(id, &props, .sizing = ...) { the control's content }
 *
 * Nothing here knows about menus. */

#include "focal_ui.h"

struct Focal_ControlProps {
    /* LEFT (-1) and RIGHT (+1); 0 ignores them. */
    void (*on_move)(void *context, int delta);
    /* UP (+1), DOWN (-1), or the dial (`dial` set): its detents times
     * `dial_steps`. */
    void (*on_step)(void *context, int steps, uint8_t dial);
    void (*on_accept)(void *context); /* ACTIVATE */
    void (*on_cancel)(void *context); /* BACK */
    /* An app-specific key (FOCAL_KEY): nonzero takes it, zero lets it
     * continue to ancestors. */
    int (*on_key)(void *context, unsigned int key);
    /* A tap on element `element` in the control's layer or its inline
     * sublayers (its fields, arrows and buttons); 0 for none. */
    void (*on_tap)(void *context, uint32_t element);
    /* Where callbacks run after the pass: the caller's storage, valid while
     * the control is declared. */
    void *context;
    /* Steps one dial detent makes: 1, or -1 for a dial that raises a value
     * when turned toward the smaller number; 0 ignores the dial. */
    int8_t dial_steps;
};

/* Private toolkit state keyed by the control's element id. */
struct Focal_Control;

/* Declarations: the content goes between open and close. The declaration's
 * layout is the control layer's. `props` is copied. Returns 0 when no state
 * slot is available; the element still opens and must be closed. */
struct Focal_Control *Focal_Control_open(Clay_ElementId id,
                                           const struct Focal_ControlProps *props,
                                           Clay_LayoutConfig layout);
void Focal_Control_close(void);

#define FOCAL_CONTROL(id, props, ...) \
    for (int Focal_Control_latch = (Focal_Control_open(\
             id, props, (Clay_LayoutConfig){__VA_ARGS__}), 1); \
         Focal_Control_latch; \
         Focal_Control_close(), Focal_Control_latch = 0)

/* A key handler about to show control `control`: focus it at once, so keys
 * wait for its layout instead of reaching what it covers. Its focus record
 * must have been prepared in a parent pass. Not during a pass. */
void Focal_Control_prepare(uint32_t control);
/* Whether a control was prepared or has a declared state record. */
int Focal_Control_prepared(uint32_t control);
void Focal_Control_takeFocus(uint32_t control);
/* The control is going: give back the focus it took, if focus is still the
 * control's (or nobody's), and forget it. */
void Focal_Control_returnFocus(uint32_t control);

#endif
