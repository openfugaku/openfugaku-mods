/* Resource ids are declaration addresses. Large images move whole
 * zero-filled inputs out of the primary region into spill ranges
 * (decomp/tools/mod.py select_spill_sections); those inputs include
 * declarations such as each menu setting binding's value text. */
#ifndef X70_RESOURCE_SPILL_H
#define X70_RESOURCE_SPILL_H
#include "x70_resources.h"
/* `size` bytes at `address` lie wholly in one of the image's spill ranges. */
int x70_resource_spilled(x70_resource_id address, unsigned int size);
#endif
