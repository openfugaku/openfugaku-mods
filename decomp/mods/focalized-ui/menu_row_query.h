#ifndef FOCALIZED_MENU_ROW_QUERY_H
#define FOCALIZED_MENU_ROW_QUERY_H

#include "focal_list_page.h"
#include <stdint.h>

#define FOCALIZED_ROW_QUERY_INDEX_MASK UINT16_MAX
#define FOCALIZED_ROW_QUERY_OPTION (1u << 16)

/* Tool-only mailbox. Publish requested_row, then a new request_id. The UI
 * task prepares the row and publishes completed_id last. One outstanding
 * query; bit 16 of requested_row asks for an option of the open picker. */
struct Focalized_MenuRowQuery {
    volatile unsigned int request_id, completed_id;
    unsigned int requested_row, found;
    struct Focal_Row row;
};
extern struct Focalized_MenuRowQuery Focalized_menuRowQuery;

void Focalized_MenuRowQuery_answer(void);

#endif
