/* Bodies without the X-T3 5.11 movie Q-menu item remap (xe4-201, xs10-311).
 * The lib.json "xpp" "target_sources" wiring builds this file on those bodies
 * and xt3_quick_movie.c on xt3-511; definitions match include/focal_xt3_quick_model.h. */
#include "focal_xt3_quick_model.h"

unsigned int Focal_xt3QuickMovieItem(unsigned int item)
{
    return item;
}

int Focal_xt3QuickIsMoviePopupProperty(unsigned int property)
{
    (void)property;
    return 0;
}

const struct menu_table *Focal_xt3QuickMovieList(void) { return 0; }

enum Focal_Xt3QuickWords Focal_xt3QuickWords(const struct menu_table *popup)
{
    (void)popup;
    return FOCAL_XT3_QUICK_ARTWORK;
}

unsigned int Focal_xt3QuickCustomProperty(void) { return FOCAL_XP4_PROPERTY_CUSTOM_SELECT; }
volatile unsigned char *Focal_xt3QuickCustomHeld(void) { return 0; }
void Focal_xt3QuickCustomBaseCopy(void) {}

int Focal_xt3QuickMovieFixed(unsigned int property)
{
    (void)property;
    return 0;
}

int Focal_xt3QuickMovieHeld(unsigned int property, unsigned int *key)
{
    (void)property;
    (void)key;
    return 0;
}
