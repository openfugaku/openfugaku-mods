/* X70-family stock-choice preview context using the X70 menu cursor ABI. */
#include "../include/x70_settings_preview.h"
#include "ui/core/ui_core_frame_state.h"

extern int FM_StockAction_livePreviewContext(unsigned int id) __attribute__((weak));

int x70_settings_preview_is_ordinary(unsigned int id)
{
    const struct tree_node *node = menu_cursor.node_0;
    return menu_cursor.active_1368 && node && node->index_0 != 0xad &&
        (unsigned int)node->id_8 == id;
}

int x70_settings_preview_context(unsigned int id)
{
    const struct tree_node *node = menu_cursor.node_0;

    if (!menu_cursor.active_1368 || !node)
        return FM_StockAction_livePreviewContext && FM_StockAction_livePreviewContext(id);
    if (node->index_0 != 0xad && (unsigned int)node->id_8 == id) return 1;
    else if (node->index_0 == 0xad && node->children_18 &&
             node->children_18[menu_cursor.start_8].node &&
             (unsigned int)node->children_18[menu_cursor.start_8].node->id_8 == id)
        return 2;
    return 0;
}

const unsigned int x70_settings_preview_quick_kind = 0xad;
