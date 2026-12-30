#ifndef FUJIMOD_BINDING_ACTIONS_H
#define FUJIMOD_BINDING_ACTIONS_H
#include "fm_action.h"
/* All value semantics belong to the action the binding's saved name enrolls;
 * a trigger is an action without choices. A binding with no action yet is
 * looked up again while its provider may still enroll. */
FM_ActionId bindings_action(int binding);
void bindings_action_step(int binding, int direction);
int bindings_action_open(int binding);
/* The stock caption resource id stock draws for one value, or 0 when the
 * action's caption is literal text (no stock resource exists). */
unsigned int bindings_stock_caption_resource(int binding, unsigned int key);

/* The controls editor's reads of the action a binding names. The binding
 * core answers them through FM_Action_get and FM_Action_getOption; the
 * X-Processor Pro port keeps its record and answers through it. */
/* Whether the binding's name is enrolled yet. The editor lists an enrolled
 * row even when its provider has not been asked for an id. */
int bindings_action_enrolled(int binding);
int bindings_action_present(int binding);
int bindings_action_label(int binding, char *out, unsigned int capacity);
/* The menu icon FUJIMOD draws beside the action in an option list, or 0. */
unsigned int bindings_action_artwork(int binding);
unsigned int bindings_action_options(int binding);
unsigned int bindings_action_key_at(int binding, unsigned int index);
int bindings_action_option_label(int binding, unsigned int index,
                                 char *out, unsigned int capacity);
int bindings_action_current_index(int binding);
int bindings_action_option_allowed(int binding, unsigned int index);
int bindings_action_index(int binding, unsigned int key);
#endif
