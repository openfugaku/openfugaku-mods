/* Host stand-in for the generated control catalog and binding store: one dial, one button, two stock actions and
 * three mod actions. */
#ifndef TEST_CONTROL_ROWS_BINDINGS_H
#define TEST_CONTROL_ROWS_BINDINGS_H

enum {
    FUJIMOD_BINDING_STOCK, FUJIMOD_BINDING_ISO, FUJIMOD_BINDING_FILM, FUJIMOD_BINDING_STOCK_ACTIONS = FUJIMOD_BINDING_FILM,
    FUJIMOD_BINDING_CLARITY, FUJIMOD_BINDING_FRAMING_GUIDELINE, FUJIMOD_BINDING_NEXT_FRAMING_GUIDELINE,
    FUJIMOD_BINDING_ACT_AS_AEL, FUJIMOD_BINDING_COUNT,
    FUJIMOD_STOCK_ACTION_COUNT = 2, FUJIMOD_BINDING_VALUE_CHOICES = 7, FUJIMOD_BINDING_POSITION_COUNT = 3,
};
/* The preprocessor compares these, as in the generated catalog. */
#define FUJIMOD_CONTROL_DIAL 0
#define FUJIMOD_CONTROL_QUICK_MENU_BUTTON 1
#define FUJIMOD_CONTROL_COUNT 2
enum { FUJIMOD_CONTROL_BUTTON, FUJIMOD_CONTROL_TURNING, FUJIMOD_CONTROL_POSITION };
typedef int fujimod_binding_t;

struct fujimod_binding_choice { int value; };
struct fujimod_control { int kind; };
extern const struct fujimod_binding_choice fujimod_binding_choices[];
extern const struct fujimod_control fujimod_controls[];
extern volatile int fujimod_bindings[];
extern struct x70_settings_file fujimod_bindings_settings;
void fujimod_binding_set(int control, int binding);

#define FUJIMOD_BINDING_CHOICE_ALLOWED(control, binding) 1
#define FUJIMOD_BINDING_DIAL_MENU_ROWS(X) X(dial, DIAL, 1, "DIAL", TURNING)
#define FUJIMOD_KEY_BINDINGS(X) X(ACT_AS_AEL, 0, "AE LOCK")
#define FUJIMOD_XPP_PROVIDER_ACTIONS(X) X(CLARITY) X(FRAMING_GUIDELINE) X(NEXT_FRAMING_GUIDELINE)

#endif
