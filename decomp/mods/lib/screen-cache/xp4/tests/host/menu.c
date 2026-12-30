#include "x70_menu.h"
const struct x70_menu_item dev_tools_item = { .label = "DEVTOOLS" };
unsigned int redraws, preference_saves;
void x70_menu_redraw(void) { ++redraws; }
void fujimod_overlay_preference_changed(void) { ++preference_saves; }
