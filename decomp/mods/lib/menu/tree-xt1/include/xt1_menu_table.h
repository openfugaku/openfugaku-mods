#ifndef XT1_MENU_TABLE_H
#define XT1_MENU_TABLE_H

#include <stdint.h>
#include "xt1_option_node.h"

#define XT1_MENU_TABLE_MAX_ROWS 1024u
#define XT1_MENU_TABLE_END_KEY 0x7ffffffeu

struct xt1_menu_record {
    uint32_t word[5];
};

typedef char xt1_menu_record_size_check[
    sizeof(struct xt1_menu_record) == XT1_OPTION_RECORD_BYTES ? 1 : -1];

/* Clone a caller-validated XT1 parent descriptor, copy its `source_rows`
 * native child and record rows, then append one registered option node and its
 * complete caller-supplied 20-byte record. The source child table must have
 * exactly `source_rows` non-sentinel rows followed by the native end row.
 * Child capacity includes the appended row and terminator; record capacity is
 * measured in rows. The descriptor is published last. This routine does not
 * identify a particular root or stock firmware address; callers establish
 * the template identity and row count for their target binding.
 * Returns the new non-sentinel row count, or -1 with outputs unchanged. */
int xt1_menu_node_append_child(const struct xt1_option_node *template_node,
    unsigned int source_rows, uint32_t row_key,
    const struct xt1_option_node *option_node,
    const struct xt1_menu_record *option_record,
    struct xt1_option_node *destination_node,
    struct xt1_option_child *children, unsigned int child_capacity,
    struct xt1_menu_record *records, unsigned int record_capacity);

#endif
