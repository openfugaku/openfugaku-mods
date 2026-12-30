#include "x70_menu_setup.h"
#include "target_facts.generated.h"

int x70_menu_style_has_focalized_ui(void) { return 1; }

#if FOCALIZED_FOCAL_OWNED_CONTROLLERS
const unsigned char x70_menu_style_focalized_only = 1;
#endif
