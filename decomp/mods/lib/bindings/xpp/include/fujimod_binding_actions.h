#ifndef FUJIMOD_BINDING_ACTIONS_XPP_H
#define FUJIMOD_BINDING_ACTIONS_XPP_H
#include "fujimod_actions.h"
/* The X-Processor Pro port keeps the record its providers enroll. The shared
 * controls editor reads the same binding-level presentation calls on either
 * backend. */
const struct fujimod_action *bindings_action(int binding);
void bindings_action_step(int binding, int direction);
/* A button's press: the next value, and the first one after the last. */
void bindings_action_press(int binding);
int bindings_action_open(int binding);
unsigned int bindings_stock_caption_resource(int binding, unsigned int key);

int bindings_action_enrolled(int binding);
int bindings_action_present(int binding);
int bindings_action_label(int binding, char *out, unsigned int capacity);
/* The name on a button: a press selects a setting's next value, "NEXT ISO". */
int bindings_action_press_label(int binding, char *out, unsigned int capacity);
unsigned int bindings_action_options(int binding);
unsigned int bindings_action_key_at(int binding, unsigned int index);
int bindings_action_option_label(int binding, unsigned int index,
                                 char *out, unsigned int capacity);
int bindings_action_current_index(int binding);
int bindings_action_option_allowed(int binding, unsigned int index);
int bindings_action_index(int binding, unsigned int key);
#endif
