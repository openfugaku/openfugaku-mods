/* The question the menu asks before a declared operation, from the row's
 * dialog (rows_x70_110.c); the operation itself is a direct action. */
#include "menu_question.h"

#include "direct_actions.h"
#include "fm_stock_menu_native.h"
#include "menu_rows.h"
#include "rows_x70_110.h"
#include "x70_action_resources.h"
#include "../lib/menu/include/x70_menu.h"
#include <string.h>

/* Row dialogs declare when a confirmation is needed and which first line to
 * use when stock's current condition selects an alternate. */
static const struct Focalized_RowDeclaration *Focalized_menuRowDeclaration(
    FM_MenuId row, const struct x70_menu_node **parent)
{
    unsigned int raw;
    if (!FM_StockMenu_nativeRow(row, parent, &raw) || !*parent || !(*parent)->children_18) return 0;
    return Focalized_RowDeclaration_x70_110(*parent, (*parent)->children_18[raw].node,
                                           (*parent)->children_18[raw].key);
}

int Focalized_menuQuestion(FM_MenuId row, struct Focal_Confirmation *out)
{
    const struct x70_menu_node *parent = 0;
    const struct Focalized_RowDeclaration *declaration =
        Focalized_menuRowDeclaration(row, &parent);
    const struct Focalized_RowDialog *spec;
    struct Focalized_MenuItem title = {0};
    unsigned int first;
    if (!out || !declaration || !declaration->direct_confirmation) return 0;
    spec = Focalized_RowDialog_x70_110((enum Focalized_DirectConfirmation)
        (declaration->direct_confirmation - 1));
    if (!spec) return 0;
    first = spec->first;
    if (spec->alternate && spec->alternate()) first = spec->alternate_first;
    memset(out, 0, sizeof *out);
    out->node = parent;
    title.label = spec->title;
    Focalized_menuRowLabel(&out->title, &title);
    Focalized_menuTextSet(&out->lines[0], x70_action_resource_caption(first, 0));
    out->line_count = 1;
    if (spec->second) {
        Focalized_menuTextSet(&out->lines[1], x70_action_resource_caption(spec->second, 0));
        out->line_count = 2;
    }
    Focalized_menuTextSet(&out->accept, x70_action_resource_caption(spec->accept, 0));
    Focalized_menuTextSet(&out->cancel, x70_action_resource_caption(spec->cancel, 0));
    return 1;
}

int Focalized_menuQuestionAccepted(FM_MenuId row)
{
    const struct x70_menu_node *parent = 0;
    const struct Focalized_RowDeclaration *declaration =
        Focalized_menuRowDeclaration(row, &parent);
    if (!declaration || !declaration->direct_confirmation) return 0;
    return Focalized_directConfirm((enum Focalized_DirectConfirmation)
        (declaration->direct_confirmation - 1)) == FOCALIZED_DIRECT_DONE;
}
