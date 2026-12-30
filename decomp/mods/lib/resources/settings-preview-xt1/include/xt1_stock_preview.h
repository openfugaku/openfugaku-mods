#ifndef XT1_STOCK_PREVIEW_H
#define XT1_STOCK_PREVIEW_H

#include <stddef.h>
#include <stdint.h>

#define XT1_STOCK_PREVIEW_DESCRIPTOR_BYTES 44u
#define XT1_STOCK_PREVIEW_CHILD_BYTES 8u
#define XT1_STOCK_PREVIEW_Q_ROOT 0xa2u
#define XT1_STOCK_PREVIEW_Q_ROOT_ADDRESS 0x00a22358u
#define XT1_STOCK_PREVIEW_Q_CHILD_TABLE_ADDRESS 0x00a02788u
#define XT1_STOCK_PREVIEW_Q_CHILD_COUNT 16u
#define XT1_STOCK_PREVIEW_END_KEY 0x7ffffffeu

#define XT1_STOCK_PREVIEW_CURSOR_NODE_ADDRESS 0x00c17980u
#define XT1_STOCK_PREVIEW_CURSOR_SELECTION_ADDRESS 0x00c17988u
#define XT1_STOCK_PREVIEW_CURSOR_ACTIVE_ADDRESS 0x00c18cdcu

struct xt1_stock_preview_descriptor {
    uint32_t menu_id;
    uint32_t type_code;
    uint32_t setting_id;
    uint32_t rows_per_page;
    uint32_t flags_word;
    uint32_t opaque_14;
    uint32_t opaque_18;
    uint32_t parent_pointer;
    uint32_t child_array_pointer;
    uint32_t record_table_pointer;
    uint32_t opaque_28;
};

struct xt1_stock_preview_child {
    uint32_t key;
    uint32_t child_pointer;
};

enum xt1_stock_preview_context {
    XT1_STOCK_PREVIEW_NONE = 0,
    XT1_STOCK_PREVIEW_ORDINARY = 1,
    XT1_STOCK_PREVIEW_Q_SELECTION = 2,
};

/* Read complete byte spans from the selected XT1 address space. */
typedef int (*xt1_stock_preview_read_fn)(void *context, uint32_t address,
                                        void *destination, uint32_t size);

typedef char xt1_stock_preview_descriptor_size_check[
    sizeof(struct xt1_stock_preview_descriptor) ==
        XT1_STOCK_PREVIEW_DESCRIPTOR_BYTES ? 1 : -1];
typedef char xt1_stock_preview_setting_offset_check[
    offsetof(struct xt1_stock_preview_descriptor, setting_id) == 8 ? 1 : -1];
typedef char xt1_stock_preview_child_array_offset_check[
    offsetof(struct xt1_stock_preview_descriptor, child_array_pointer) == 32 ? 1 : -1];
typedef char xt1_stock_preview_child_size_check[
    sizeof(struct xt1_stock_preview_child) == XT1_STOCK_PREVIEW_CHILD_BYTES ? 1 : -1];
typedef char xt1_stock_preview_child_pointer_offset_check[
    offsetof(struct xt1_stock_preview_child, child_pointer) == 4 ? 1 : -1];

/* Return the matching active XT1 native-preview context, or NONE when the
 * cursor, descriptor, child table, or selected child cannot be verified. */
enum xt1_stock_preview_context xt1_stock_preview_classify(
    xt1_stock_preview_read_fn read, void *context, uint32_t setting_id);

#endif
