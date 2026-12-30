/* Row and option artwork as Focalized UI draws it (menu_structure_x70_110.h). */
#include "menu_structure_x70_110.h"
#include "x70_bitmaps.h"
#include "x70_resources.h"
#include "x70_action_resources.h"

/* The icon lib/resources draws beside mod text resource `resource` (its
 * row-label and popup hooks): a bound bitmap or the resource's own icon,
 * else the glyph its text begins with. */
static unsigned int text_artwork(const struct x70_text_resource *text, unsigned int resource)
{
    const struct x70_bitmap_text_icon *binding = x70_bitmap_text_icon(resource);
    unsigned int icon = binding ? binding->bitmap_id : text->icon;
    if (icon && icon != resource) return Focalized_x70Artwork(icon);
    return x70_action_resource_artwork(resource);
}

unsigned int Focalized_x70Artwork(unsigned int resource)
{
    struct x70_text_view view;
    const struct x70_text_resource *text;
    if (!resource) return 0;
    if (x70_bitmap_resource(resource)) {
        /* Rectangle declarations record their vector when prepared. */
        x70_bitmap_prepare(resource);
        return resource;
    }
    text = x70_text_view(resource, &view);
    return text ? text_artwork(text, resource) : x70_action_resource_artwork(resource);
}
