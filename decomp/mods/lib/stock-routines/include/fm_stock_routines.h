/* Replace one of stock's own routines, named neutrally, with an equivalent.
 *
 * A body's provider declares the replacement as a build-time hook on the
 * located stock routine; the build fails for a body where the routine is not
 * located, and a body with no provider has no replacement. */
#ifndef FM_STOCK_ROUTINES_H
#define FM_STOCK_ROUTINES_H

#include <stdbool.h>

/* True when stock's unsigned 64-bit divide (__aeabi_uldivmod) is replaced by
 * the processor's hardware divide for operands it can take. */
bool FM_StockRoutines_divideReplaced(void);

/* True when stock's per-frame live-view exposure steps this body has located
 * (a logarithm's exponent, and where they can be replaced the profile sort and
 * template copy) are replaced by equivalents with fewer instructions. */
bool FM_StockRoutines_liveViewReplaced(void);

#endif
