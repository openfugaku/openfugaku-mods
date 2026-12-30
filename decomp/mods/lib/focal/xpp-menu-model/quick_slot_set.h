/* The Q slot set stock's Q screen shows, by body (lib.json "xpp" "target_sources" builds one
 * definition per target). */
#ifndef FOCAL_QUICK_SLOT_SET_H
#define FOCAL_QUICK_SLOT_SET_H

/* The tiles of the slot set in use. A body with a Q tile count setting keeps one slot set per count
 * and writes the first slot property of the set in use to `first_property`; a body with one set
 * leaves it as the caller set it. */
unsigned int Focalized_xt3QuickSlotSet(unsigned int *first_property);

#endif
