/* No-op menu-tree entry points for XP4 bodies without the X-T3 menu tree
 * (mod.json xp4.sources). On xt3-511, xt3_menu_tree.c and xt3_live_views.c
 * define these symbols. */
#include "xt3_menu_style.h"

int Focalized_xt3StyleCount(void) { return FOCALIZED_XT3_STYLE_STOCK + 1; }

void Focalized_xt3TreeMenu(void (*closed)(void *), void *context)
{
    (void)closed;
    (void)context;
}

void Focalized_xt3TreeOpenAtStyle(void) {}
void Focalized_xt3TreeClosed(void) {}
void Focalized_xt3TreeOpening(void) {}
int Focalized_xt3TreeWarmTab(unsigned int tab) { (void)tab; return 0; }
int Focalized_xt3TreeLive(void) { return 0; }
int Focalized_xt3TreeAnswersOwed(void) { return 0; }
void Focalized_xt3TreeAnswersCheck(void) {}
