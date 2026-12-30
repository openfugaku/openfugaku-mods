#ifndef FM_CONTROL_BINDINGS_H
#define FM_CONTROL_BINDINGS_H

/* The controls a person can give a function, as menu rows read and write
 * them. A control is named by its place among the body's rows, from zero.
 *
 * A control's functions are DEFAULT, which leaves it to the camera, then what
 * this body and build offer that control. A control with positions keeps one
 * value of its function for each position. Functions and values are named by
 * their place in those lists; a write applies at once and asks for the save. */
#include "fm_action.h"
#include "fujimod_controls.h"
#include <fm_control_limits.h> /* the family's own first, not the one beside this header */

int FM_ControlBinding_count(void);
/* Return nonzero and fill out for a control the body has. */
int FM_ControlBinding_control(int control, struct FM_Control *out);

int FM_ControlBinding_functionCount(int control);
/* The function's place in the list, DEFAULT when this build does not offer it. */
int FM_ControlBinding_function(int control);
void FM_ControlBinding_functionCaption(int control, int function, struct FM_Text *out);
enum FM_Result FM_ControlBinding_setFunction(int control, int function);

/* The values the control's function has; zero for one that lists none. */
int FM_ControlBinding_valueCount(int control);
/* The value a position holds, or -1. */
int FM_ControlBinding_value(int control, int position);
void FM_ControlBinding_valueCaption(int control, int value, struct FM_Text *out);
enum FM_Result FM_ControlBinding_setValue(int control, int position, int value);

#endif
