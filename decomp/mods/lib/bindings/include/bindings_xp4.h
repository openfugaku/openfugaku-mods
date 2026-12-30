/* lib/bindings on the X-Processor 4 bodies: the two controls every XP4 backend binds, in fujimod_bindings[] order
 * (the controls.dial schema's names: command_control, fn1_button). The body's key map stays in
 * xt4_controls.h / xt30_controls.h; xp4/bindings_xp4.c is the shared implementation, built with
 * -DBINDINGS_XP4_TARGET_<BODY>. The choice API below is the one behind the
 * controls rows (fm_control_bindings.h). */
#ifndef XPP_BINDINGS_XP4_H
#define XPP_BINDINGS_XP4_H

enum {
    FUJIMOD_CONTROL_COMMAND_CONTROL,
    FUJIMOD_CONTROL_FN1_BUTTON,
    FUJIMOD_CONTROL_COUNT
};

/* DEFAULT and the actions linked into this card that `control` can take (triggers: the button only). */
unsigned int bindings_xp4_choice_count(int control);
/* The binding value of choice `index` (0 = DEFAULT = FUJIMOD_BINDING_STOCK) for `control`, or -1 past the end. */
int bindings_xp4_choice(int control, unsigned int index);
/* The saved binding of a control. */
int bindings_xp4_configured(int control);
/* A binding's row and choice text: DEFAULT, or the action's own title. */
const char *bindings_xp4_label(int binding);
/* Debug/tests: [0] steps and triggers run, [1] events taken, [2] bound events left to stock (not on the REC
 * screen, or a trigger that does not act now). */
extern X70_SHARED volatile unsigned int bindings_xp4_counts[3];

#endif
