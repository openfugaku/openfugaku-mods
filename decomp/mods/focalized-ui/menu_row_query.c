/* Format diagnostic rows on the UI task, after a frame step. */
#include "menu_row_query.h"
#include "fm_mod_declarations.h"

#include "MenuStack.h"
#include "menu_observation.h"
#include "menu_rows.h"
#include <string.h>

#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))

/* The tool writes its request from outside the processor, which no cached copy would see. */
X70_SHARED struct Focalized_MenuRowQuery Focalized_menuRowQuery;

void Focalized_MenuRowQuery_answer(void)
{
    const struct Focalized_MenuObservation *seen = &Focalized_observedMenuTree;
    const unsigned int id = READ(Focalized_menuRowQuery.request_id);
    const unsigned int request = READ(Focalized_menuRowQuery.requested_row);
    const unsigned int index = request & FOCALIZED_ROW_QUERY_INDEX_MASK;
    struct Focal_Row row;
    int found = 0;
    if (id == READ(Focalized_menuRowQuery.completed_id)) return;
    if (seen->live_picker) {
        /* The live picker's wheel lists the row's options, and its grid the
         * two axes as stock's editor names and sets them. */
        if (seen->live_shift) {
            if (index < 2u) {
                memset(&row, 0, sizeof row);
                Focal_textSet(&row.label, seen->live_axis[index].utf8);
                Focalized_menuTextInteger(&row.value, seen->live_values[(int)index]);
                row.kind = FOCAL_ITEM_VALUE;
                found = 1;
            }
        } else if (index < (unsigned int)seen->live_count) {
            found = Focalized_MenuPicker_describe(seen->live_row, (int)index, &row);
        }
    } else if (request & FOCALIZED_ROW_QUERY_OPTION) {
        /* The options over the page are a value's, or a page's operations. */
        struct FM_MenuNode node;
        if (seen->picker && Focalized_resolveNode(seen->picker_node, &node))
            found = node.kind == FM_MenuKind_PAGE ?
                Focalized_MenuActions_describe(seen->picker_node, (int)index, &row) :
                Focalized_MenuPicker_describe(seen->picker_node, (int)index, &row);
    } else if (seen->depth && index < (unsigned int)seen->row_count &&
               index < FOCALIZED_MENU_OBSERVED_ROWS) {
        found = Focalized_MenuRows_describe(seen->rows[index], &row);
    }
    if (found) Focalized_menuRowQuery.row = row;
    WRITE(Focalized_menuRowQuery.found, found);
    __sync_synchronize();
    WRITE(Focalized_menuRowQuery.completed_id, id);
}
