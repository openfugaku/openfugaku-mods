/* The page's groups and rows as sections, with room for custom item views
 * such as the build grid. */
#include "setup_page_parts.h"

static void MenuSections(const struct FM_MenuView *view)
{
    CLAY(FOCAL_ID("sections"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM,
                   .padding = {0, 0, 12, 10}},
    }) {
        for (int index = 0; index < view->node->child_count; ++index) {
            const FM_MenuId id = FM_Menu_getChildId(view->id, index);
            struct FM_MenuNode child;
            if (FM_Menu_getNode(id, &child) != FM_Result_DONE) continue;
            /* A link takes the kind of the node it refers to and is hidden
             * when either is. */
            if (child.kind == FM_MenuKind_LINK) {
                const enum FM_MenuStatus status = child.status;
                if (FM_Menu_getNode(child.target, &child) != FM_Result_DONE) continue;
                if (status == FM_MenuStatus_HIDDEN) child.status = status;
            }
            if (child.status == FM_MenuStatus_HIDDEN) continue;
            if (child.kind == FM_MenuKind_GROUP) {
                FM_Menu_slot(id);
            } else FOCAL_KEYED(id) {
                FOCAL_GROUP("row") { FM_Menu_slot(id); }
            }
        }
    }
}
FM_MENU_VIEW(MenuSections);
