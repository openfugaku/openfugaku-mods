#ifndef X70_CLAY_H
#define X70_CLAY_H

#include <stdint.h>

/* Forget the element ids earlier passes of the current Clay context
 * declared. Clay drops an id only when a later pass ends without it, and its
 * id map counts its high-water mark against the element capacity, so two
 * consecutive passes over different elements share that capacity. A caller
 * whose passes are independent forgets the ids before each pass, and every
 * pass has the whole capacity. Focal owns scrolling, so the clip records
 * keyed by those IDs also belong to the discarded pass. */
void x70_clay_forget_element_ids(void);

/* The layer id (Clay's layerId) of the element enclosing the open element:
 * the layer its render commands are drawn in, which is 0 inside an element
 * floating at the root. 0 when no element encloses the open one. */
uint32_t x70_clay_enclosing_layer(void);

#endif
