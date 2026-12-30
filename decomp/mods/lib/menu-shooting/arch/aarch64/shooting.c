#include "fm_menu_stock.h"
#include "fm_menu_shooting.h"

int FM_MenuShooting_attachPage(uint32_t title, uint32_t caption)
{
    static struct fm_menu_shadow_page page;
    struct fm_menu_node *root = FM_MenuStock_lookup(0);
    struct fm_menu_node *layout = FM_MenuStock_lookup(FM_MenuStock_attachment.template_index);
    if (!root || !layout || FM_MenuShadow_attachPage(FM_MenuStock_shadow(), &page, root, layout,
                                                    &FM_MenuStock_attachment, title, caption))
        return -1;
    FM_MenuStock_setPage(&page.node);
    return 0;
}
