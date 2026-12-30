#ifndef XT1_MENU_ROOT_H
#define XT1_MENU_ROOT_H

#include <stddef.h>
#include <stdint.h>
#include "xt1_menu_table.h"

struct xt1_menu_root_option_storage {
    struct xt1_option_node *node;
    struct xt1_option_child *children;
    unsigned int child_capacity;
    void *records;
    size_t record_bytes;
};

struct xt1_menu_root_page_storage {
    struct xt1_option_node *node;
    struct xt1_option_child *children;
    unsigned int child_capacity;
    struct xt1_menu_record *records;
    unsigned int record_capacity;
    struct xt1_menu_root_option_storage option;
};

struct xt1_menu_root_allocation {
    unsigned int setting_id;
    unsigned int row_key;
    unsigned int child_setting_id;
    unsigned int child_row_key;
    struct xt1_menu_root_page_storage storage;
};

/* Caller-owned state for a transactional clone of one XT1 menu root. The
 * root-specific binding validates the stock root, option template, root slot,
 * row count, and setting ownership before calling these generic operations.
 * Keep every buffer alive while the published root can be reached. */
struct xt1_menu_root_build {
    uint32_t magic;
    struct xt1_option_node * volatile *root_slot;
    const struct xt1_option_node *stock_root;
    const struct xt1_option_node *option_template;
    const struct xt1_option_node *page_template;
    const struct xt1_option_node *page_parent_template;
    struct xt1_option_node root;
    struct xt1_option_child *children[2];
    struct xt1_menu_record *records[2];
    struct xt1_menu_root_allocation *allocations;
    unsigned int child_capacity;
    unsigned int record_capacity;
    unsigned int allocation_capacity;
    unsigned int initial_row_count;
    unsigned int row_count;
    unsigned int setting_count;
    unsigned int option_template_rows;
    unsigned int page_template_rows;
    unsigned int page_parent_template_rows;
    unsigned int active_table;
};

/* Zero-initialize build. `root_slot` must currently contain `stock_root`.
 * Capacities include the child sentinel and one appended row beyond the stock
 * contents. The option/page templates, their ancestry, and row counts are
 * validated by the caller's target-specific binding. Pass null/zero page
 * templates for roots that do not append pages. */
int xt1_menu_root_build_begin(struct xt1_menu_root_build *build,
    struct xt1_option_node * volatile *root_slot,
    const struct xt1_option_node *stock_root,
    const struct xt1_option_node *option_template,
    unsigned int stock_rows, unsigned int option_template_rows,
    const struct xt1_option_node *page_template,
    unsigned int page_template_rows,
    const struct xt1_option_node *page_parent_template,
    unsigned int page_parent_template_rows,
    struct xt1_option_child *children_a,
    struct xt1_option_child *children_b,
    unsigned int child_capacity,
    struct xt1_menu_record *records_a,
    struct xt1_menu_record *records_b,
    unsigned int record_capacity,
    struct xt1_menu_root_allocation *allocations,
    unsigned int allocation_capacity);

/* Append one registered setting. Target-specific callers check ownership of
 * the setting's parent/key before calling. The complete native row record is
 * supplied by the caller. Failed appends leave the prepared root and active
 * table unchanged. */
int xt1_menu_root_build_append(struct xt1_menu_root_build *build,
    unsigned int setting_id, unsigned int row_key,
    const struct xt1_menu_record *row_record,
    const struct xt1_menu_root_option_storage *option_storage);

/* Append a registered page row and its registered ordinary-option child.
 * The caller owns every buffer in `page_storage` and keeps it alive while the
 * root can be reached. Its page descriptor metadata comes from the template
 * checked by the target-specific binding at build begin. */
int xt1_menu_root_build_append_page(struct xt1_menu_root_build *build,
    unsigned int page_setting_id, unsigned int page_row_key,
    const struct xt1_menu_record *page_row_record,
    unsigned int child_setting_id, unsigned int child_row_key,
    const struct xt1_menu_record *child_row_record,
    const struct xt1_menu_root_page_storage *page_storage);

/* Publish only if the root slot still names the original stock root. Call
 * while the UI is paused and before stock enters this root. */
int xt1_menu_root_build_publish(struct xt1_menu_root_build *build);

typedef char xt1_menu_root_option_storage_size_check[
    sizeof(struct xt1_menu_root_option_storage) == 20u ? 1 : -1];
typedef char xt1_menu_root_allocation_size_check[
    sizeof(struct xt1_menu_root_allocation) == 56u ? 1 : -1];

#endif
