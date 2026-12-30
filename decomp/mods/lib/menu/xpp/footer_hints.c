/* The X-Processor Pro's footer-hint extent is not tracked: no hint is known, so callers keep
 * their default placement (x70_menu.h). */
#include "x70_menu.h"

int x70_menu_footer_hints(int *left, int *right)
{
    (void)left;
    (void)right;
    return 0;
}
