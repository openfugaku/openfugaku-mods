/* A color setting as a row: its name and a well of its current color. */
#include "setup_page_parts.h"

static void Swatch(const struct FM_MenuView *view)
{
    struct FM_Action action;
    if (FM_Action_get(view->node->action, &action) != FM_Result_DONE) return;
    const Clay_Color color = FM_SetupPage_choiceColor(view->node->action, action.current);
    FM_SetupPage_row(view, (struct Focal_GroupRowProps){
        .label = view->node->label.utf8, .swatch = &color});
}
FM_MENU_VIEW(Swatch);
