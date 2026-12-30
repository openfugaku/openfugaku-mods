#ifndef XT1_OPTION_NODE_H
#define XT1_OPTION_NODE_H

#include <stddef.h>
#include <stdint.h>

#define XT1_OPTION_NODE_BYTES 44u
#define XT1_OPTION_CHILD_BYTES 8u
#define XT1_OPTION_RECORD_BYTES 20u

/* X-T1 5.52 menu-node words. Only the setting id, parent, child table, and
 * record table are replaced; the remaining stock template words stay opaque. */
struct xt1_option_node {
    uint32_t word[11];
};

struct xt1_option_child {
    uint32_t key;
    uint32_t child_pointer;
};

/* Build a registered setting's ordinary choice node from a caller-supplied
 * stock node template. All output storage is caller-owned and must be suitable
 * for the target's 32-bit address space. Child capacity includes its sentinel;
 * record_bytes must cover the writer's rows (or one fallback record if empty).
 * The destination descriptor is copied only after every table succeeds.
 * Returns the logical row count, or -1 with destination unchanged. */
int xt1_option_node_build(const struct xt1_option_node *template_node,
    uint32_t setting_id, uint32_t parent_address,
    struct xt1_option_node *destination, struct xt1_option_child *children,
    unsigned int child_capacity, void *records, size_t record_bytes);

typedef char xt1_option_node_size_check[
    sizeof(struct xt1_option_node) == XT1_OPTION_NODE_BYTES ? 1 : -1];
typedef char xt1_option_child_size_check[
    sizeof(struct xt1_option_child) == XT1_OPTION_CHILD_BYTES ? 1 : -1];

#endif
