/* What the build writes for an image whose mods declare no action. */
#include "fm_action_declare.h"
#include "fm_menu_events.h"

const struct FM_ActionDecl *const FM_modActions[1];
const char *const FM_modActionNames[1];
const uint16_t FM_modActionCount;
void (*FM_MenuChanged_actions)(void);
void FM_MenuChanged_emit(void) {}
