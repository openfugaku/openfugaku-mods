/* focal/xpp-menu-model on a body with one set of Q slots and no Q tile count setting (the X-T3
 * 5.11 names 16 slot properties and no other set): the 16 tiles of the caller's first slot
 * property. The lib.json "xpp" "target_sources" wiring builds this file on those bodies. */
#include "quick_slot_set.h"
#include "focal_xt3_quick_model.h"

unsigned int Focalized_xt3QuickSlotSet(unsigned int *first_property)
{
    (void)first_property;
    return FOCALIZED_XT3_QUICK_TILES;
}
