/* focal/xpp-menu-model on a body with a Q tile count setting (the X-S10 3.11): stock keeps one set
 * of Q slots per tile count, and one stock routine names the set in use. Its Q screen calls it for
 * the tiles to draw, and the getter and applier of the function list's property call it for the
 * set an edited tile belongs to. The lib.json "xpp" "target_sources" wiring builds this file on
 * those bodies. */
#include "quick_slot_set.h"

/* Stock's routine: the key of the tile count setting, the set's tile count and its first slot
 * property; the last argument asks for the movie mode's sets, which the Q model does not show. */
extern void quick_slot_set(unsigned char *count_key, unsigned int *tiles,
                           unsigned short *first_property, unsigned int movie);

unsigned int Focalized_xt3QuickSlotSet(unsigned int *first_property)
{
    unsigned char count_key = 0;
    unsigned int tiles = 0;
    unsigned short first = (unsigned short)*first_property;
    quick_slot_set(&count_key, &tiles, &first, 0);
    *first_property = first;
    return tiles;
}
