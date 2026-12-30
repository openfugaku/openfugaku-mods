#ifndef XT1_SETUP_MENU_H
#define XT1_SETUP_MENU_H

#include "xt1_menu_root.h"

#define XT1_SETUP_ROOT_INDEX 71u
#define XT1_SETUP_STOCK_ROWS 19u

/* Begin against the checked XT1 5.52 SETUP root, its ordinary option template,
 * and the stock nested page reached through SETUP row 0x7f. Capacities include
 * child sentinels and record rows. Call while UI is paused and before stock
 * enters SETUP. */
int xt1_setup_menu_begin(struct xt1_menu_root_build *build,
    struct xt1_option_child *children_a,
    struct xt1_option_child *children_b,
    unsigned int child_capacity,
    struct xt1_menu_record *records_a,
    struct xt1_menu_record *records_b,
    unsigned int record_capacity,
    struct xt1_menu_root_allocation *allocations,
    unsigned int allocation_capacity);

/* Append one registered ordinary option owned by SETUP setting 5. `row_record`
 * is the complete native 20-byte parent-row record. */
int xt1_setup_menu_append(struct xt1_menu_root_build *build,
    unsigned int setting_id, unsigned int row_key,
    const struct xt1_menu_record *row_record,
    const struct xt1_menu_root_option_storage *option_storage);

/* Append a registered page owned by SETUP and one registered ordinary
 * option owned by that page. All descriptor/table storage stays caller-owned
 * and must remain live while the published root can be reached. */
int xt1_setup_menu_append_page(struct xt1_menu_root_build *build,
    unsigned int page_setting_id, unsigned int page_row_key,
    const struct xt1_menu_record *page_row_record,
    unsigned int child_setting_id, unsigned int child_row_key,
    const struct xt1_menu_record *child_row_record,
    const struct xt1_menu_root_page_storage *page_storage);

/* Publish only when root slot 71 still contains the checked stock SETUP root.
 * Call while UI is paused and before stock enters SETUP. */
int xt1_setup_menu_publish(struct xt1_menu_root_build *build);

#endif
