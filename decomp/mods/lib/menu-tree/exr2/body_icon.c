/* The row icon a declared page shows: the artwork the build attached to its
 * body record (fm_mod_menu.h, FM_ModMenu_bodyIcon), and that record's setting. */
#include "fm_projection.h"
#include "../include/fm_mod_menu.h"
#include "x70_menu.h"

/* Only the record's artwork is read: a record's icon function asks the tree,
 * which asks here. */
void FM_ModMenu_bodyIcon(FM_MenuId node, struct FM_Icon *out)
{
    const struct x70_menu_item *record = FM_Projection_record(node);
    const struct x70_menu_artwork *art =
        record ? x70_menu_artwork_find(record, -1, X70_MENU_ICON) : 0;
    if (!art || !art->resource) return;
    out->kind = FM_IconKind_ARTWORK;
    out->value = art->resource;
}

unsigned int FM_ModMenu_bodySetting(FM_MenuId node)
{
    const struct x70_menu_item *record = FM_Projection_record(node);
    return record ? x70_menu_item_setting(record) : 0;
}
