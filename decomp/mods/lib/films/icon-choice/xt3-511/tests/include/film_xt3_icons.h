/* Host build of the test: the real film list (lib/films/xt3-icons), with the link-time icon ids
 * replaced by numbers (an address does not fit an initializer on a 64-bit host). */
#include_next "film_xt3_icons.h"
#undef XPP_ICON_WORD
#define XPP_ICON_WORD(name) (0xff000ce7u + __COUNTER__)
