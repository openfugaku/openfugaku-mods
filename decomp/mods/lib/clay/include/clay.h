/* Clay (repos/clay, our pinned fork), with one change for the camera: every
 * element's declaration reaches Clay by address. Clay's own macros pass the
 * 212-byte struct by value, which copies it to the stack at every element
 * only for Clay to take that copy's address. */
#ifndef FM_CLAY_H
#define FM_CLAY_H

/* Clay includes it: the build finds a library's dependencies in the headers of
 * its own package. */
#include <stdint.h>
#include "../../../../../repos/clay/clay.h"

#define Clay__ConfigureOpenElement(...) Clay__ConfigureOpenElementPtr(&(__VA_ARGS__))

#endif
