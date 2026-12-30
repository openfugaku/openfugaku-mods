/* X-T10 1.31 stock-choice preview context using its verified cursor layout. */
#include "../include/x70_settings_preview.h"

struct xt10_tree_node;

struct xt10_tree_child {
	int key;
	struct xt10_tree_node *node;
};

struct xt10_tree_node {
	int index_0;
	int value_4;
	int id_8;
	int value_c;
	int value_10;
	struct xt10_tree_node *parent_14;
	struct xt10_tree_child *children_18;
	void *records_1c;
	unsigned short value_20;
};

struct xt10_tree_cursor {
	struct xt10_tree_node *node_0;
	unsigned int value_4;
	unsigned int start_8;
	unsigned char opaque_0c[0x1364 - 0x0c];
	int active_1364;
};

typedef char xt10_node_size_check[
	sizeof(struct xt10_tree_node) == 0x24 ? 1 : -1];
typedef char xt10_node_id_offset_check[
	__builtin_offsetof(struct xt10_tree_node, id_8) == 0x08 ? 1 : -1];
typedef char xt10_node_children_offset_check[
	__builtin_offsetof(struct xt10_tree_node, children_18) == 0x18 ? 1 : -1];
typedef char xt10_child_size_check[
	sizeof(struct xt10_tree_child) == 0x08 ? 1 : -1];
typedef char xt10_cursor_start_offset_check[
	__builtin_offsetof(struct xt10_tree_cursor, start_8) == 0x08 ? 1 : -1];
typedef char xt10_cursor_active_offset_check[
	__builtin_offsetof(struct xt10_tree_cursor, active_1364) == 0x1364 ? 1 : -1];

#define XT10_CURSOR ((volatile struct xt10_tree_cursor *)0x00cacc20u)
#define XT10_Q_NODE_INDEX 0xacu

int x70_settings_preview_is_ordinary(unsigned int id)
{
	const struct xt10_tree_node *node = XT10_CURSOR->node_0;
	return XT10_CURSOR->active_1364 && node &&
		node->index_0 != XT10_Q_NODE_INDEX &&
		(unsigned int)node->id_8 == id;
}

int x70_settings_preview_context(unsigned int id)
{
	const struct xt10_tree_node *node = XT10_CURSOR->node_0;

	if (!XT10_CURSOR->active_1364 || !node) return 0;
	if (node->index_0 != XT10_Q_NODE_INDEX &&
	    (unsigned int)node->id_8 == id) return 1;
	else if (node->index_0 == XT10_Q_NODE_INDEX && node->children_18 &&
	         node->children_18[XT10_CURSOR->start_8].node &&
	         (unsigned int)node->children_18[XT10_CURSOR->start_8].node->id_8 == id)
		return 2;
	return 0;
}

const unsigned int x70_settings_preview_quick_kind = XT10_Q_NODE_INDEX;
