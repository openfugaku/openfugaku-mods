/* Public read-only view of the selected body's generated control catalog. */
#include "fujimod_controls.h"

unsigned int FM_Control_count(void)
{
    return fujimod_control_catalog_count;
}

int FM_Control_get(unsigned int index, struct FM_Control *out)
{
    if (!out || index >= fujimod_control_catalog_count) return 0;
    *out = fujimod_control_catalog[index];
    return 1;
}
