/* Resource adapter for stock and mod action providers. */
#include "x70_action_resources.h"
#include "x70_resources.h"

const char *x70_action_resource_caption(unsigned int resource, int omit_icon)
{
    return x70_resource_caption(resource, omit_icon);
}

unsigned int x70_action_resource_artwork(unsigned int resource)
{
    return x70_resource_artwork(resource);
}
