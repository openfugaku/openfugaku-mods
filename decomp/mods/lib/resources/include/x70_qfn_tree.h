/* Q/Fn uses the selected native menu ABI. X70 keeps its canonical C tags;
 * forward declarations avoid importing its stock cursor globals into menu API
 * consumers. Instantiate the layout checks where those tags are complete. */
#ifndef X70_QFN_TREE_H
#define X70_QFN_TREE_H
#include <target/fm_qfn_catalog.h>
#if defined(X70_MENU_OPAQUE_QFN)
struct tree_node;
struct tree_child;
struct tree_record;
#define x70_qfn_node struct tree_node
#define x70_qfn_child struct tree_child
#define x70_qfn_record struct tree_record
#else
#include "x70_menu_abi.h"

#if X70_MENU_NODE_BYTES == 0x24
struct tree_node;
struct tree_child;
struct tree_record;
#define x70_qfn_node struct tree_node
#define x70_qfn_child struct tree_child
#define x70_qfn_record struct tree_record
#else
#include "../../menu/include/x70_menu_types.h"
typedef struct x70_menu_node x70_qfn_node;
typedef struct x70_menu_child x70_qfn_child;
typedef struct x70_menu_record x70_qfn_record;
#endif
#endif

#define X70_QFN_CHILD_END_KEY 0x7ffffffe
#define X70_QFN_CHILD_DISABLED 2
#define X70_QFN_CHILD_HIDDEN 3
#define X70_QFN_TREE_ASSERT_LAYOUT() \
    _Static_assert(sizeof(x70_qfn_node) == X70_MENU_NODE_BYTES, "QFn node size"); \
    _Static_assert(__builtin_offsetof(x70_qfn_node, id_8) == 8, "QFn node id"); \
    _Static_assert(__builtin_offsetof(x70_qfn_node, parent_14) == X70_MENU_NODE_BYTES - 4 * X70_MENU_POINTER_BYTES, "QFn node parent"); \
    _Static_assert(__builtin_offsetof(x70_qfn_node, children_18) == X70_MENU_NODE_BYTES - 3 * X70_MENU_POINTER_BYTES, "QFn node children"); \
    _Static_assert(__builtin_offsetof(x70_qfn_node, records_1c) == X70_MENU_NODE_BYTES - 2 * X70_MENU_POINTER_BYTES, "QFn node records"); \
    _Static_assert(__builtin_offsetof(x70_qfn_node, value_20) == X70_MENU_NODE_BYTES - X70_MENU_POINTER_BYTES, "QFn node value"); \
    _Static_assert(sizeof(x70_qfn_child) == 2 * X70_MENU_POINTER_BYTES, "QFn child size"); \
    _Static_assert(__builtin_offsetof(x70_qfn_child, node) == X70_MENU_POINTER_BYTES, "QFn child node"); \
    _Static_assert(sizeof(x70_qfn_record) == 4 * X70_MENU_RECORD_WORDS, "QFn record size")
#endif
