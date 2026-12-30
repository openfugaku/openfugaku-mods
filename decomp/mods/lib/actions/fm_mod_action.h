#ifndef FM_MOD_ACTION_H
#define FM_MOD_ACTION_H

#include "fm_action.h"

enum FM_Result FM_ModAction_get(FM_ActionId id, struct FM_Action *out);
enum FM_Result FM_ModAction_describe(FM_ActionId id, struct FM_Action *out);
enum FM_Result FM_ModAction_getOption(FM_ActionId id, int index, struct FM_ActionOption *out);
/* The instance the action belongs to now and a revision of its options. */
struct FM_ActionReading FM_ModAction_reading(FM_ActionId id);
enum FM_Result FM_ModAction_preview(FM_ActionId id, uint32_t key);
enum FM_Result FM_ModAction_apply(FM_ActionId id, uint32_t key);
/* For an action that declares them; restoring counts as a change. */
void FM_ModAction_checkpoint(FM_ActionId id);
void FM_ModAction_restore(FM_ActionId id);
FM_ActionId FM_ModAction_find(const char *name);
const char *FM_ModAction_savedName(FM_ActionId id);
FM_ActionId FM_ModAction_next(FM_ActionId after, unsigned int assign);

#endif
