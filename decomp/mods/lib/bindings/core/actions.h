#ifndef FUJIMOD_BINDINGS_CORE_ACTIONS_H
#define FUJIMOD_BINDINGS_CORE_ACTIONS_H
#include "fm_action.h"

/* Apply an allowed value as a control binding and report its indicator. */
int binding_apply(FM_ActionId id, unsigned int key);

/* The action's options, read through FM_Action_get and FM_Action_getOption.
 * A rejected read is no options, no key, or no name. An option is found by
 * its key or its saved name with FM_Action_optionIndex and
 * FM_Action_optionNamed, which do not read every option. */
int action_option_count(FM_ActionId id);
unsigned int action_option_key(FM_ActionId id, int index);
unsigned int action_current_key(FM_ActionId id);
/* What a position map saves for an option and reads back: the option's saved
 * name, or its key's decimal when it has none, as the enrollment record
 * saved it. */
int action_named_index(FM_ActionId id, const char *name);
unsigned int action_named_key(FM_ActionId id, const char *name);
int action_option_name_at(FM_ActionId id, int index,
                          char *out, unsigned int capacity);
#endif
