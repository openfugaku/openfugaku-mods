/* XT1 5.52 native stock-choice preview context; this ABI is not X70's. */
#include "../include/x70_settings_preview.h"
#include "xt1_stock_preview.h"
#include "fm_word_access.h"

static int add_address(uint32_t base, uint32_t offset, uint32_t *address)
{
    if (!base || (base & 3u) || offset > UINT32_MAX - base) return 0;
    *address = base + offset;
    return 1;
}

static int read_word(xt1_stock_preview_read_fn read, void *context,
                     uint32_t address, uint32_t *value)
{
    unsigned char bytes[4];

    if (!read || !value || !address || (address & 3u) ||
        address > UINT32_MAX - 3u || !read(context, address, bytes, 4u))
        return 0;
    *value = FM_readLe32(bytes);
    return 1;
}

static int read_descriptor(xt1_stock_preview_read_fn read, void *context,
                           uint32_t address,
                           struct xt1_stock_preview_descriptor *descriptor)
{
    unsigned char bytes[XT1_STOCK_PREVIEW_DESCRIPTOR_BYTES];
    uint32_t checked_address;

    if (!read || !descriptor ||
        !add_address(address, 0u, &checked_address) ||
        checked_address > UINT32_MAX - (sizeof(bytes) - 1u) ||
        !read(context, checked_address, bytes, sizeof(bytes)))
        return 0;

    descriptor->menu_id = FM_readLe32(bytes + 0u);
    descriptor->type_code = FM_readLe32(bytes + 4u);
    descriptor->setting_id = FM_readLe32(bytes + 8u);
    descriptor->rows_per_page = FM_readLe32(bytes + 12u);
    descriptor->flags_word = FM_readLe32(bytes + 16u);
    descriptor->opaque_14 = FM_readLe32(bytes + 20u);
    descriptor->opaque_18 = FM_readLe32(bytes + 24u);
    descriptor->parent_pointer = FM_readLe32(bytes + 28u);
    descriptor->child_array_pointer = FM_readLe32(bytes + 32u);
    descriptor->record_table_pointer = FM_readLe32(bytes + 36u);
    descriptor->opaque_28 = FM_readLe32(bytes + 40u);
    return 1;
}

enum xt1_stock_preview_context xt1_stock_preview_classify(
    xt1_stock_preview_read_fn read, void *context, uint32_t setting_id)
{
    uint32_t active, node;
    struct xt1_stock_preview_descriptor descriptor;

    if (!read || !setting_id ||
        !read_word(read, context, XT1_STOCK_PREVIEW_CURSOR_ACTIVE_ADDRESS,
                   &active) || !active ||
        !read_word(read, context, XT1_STOCK_PREVIEW_CURSOR_NODE_ADDRESS,
                   &node) || !node || (node & 3u) ||
        !read_descriptor(read, context, node, &descriptor))
        return XT1_STOCK_PREVIEW_NONE;

    if (descriptor.menu_id != XT1_STOCK_PREVIEW_Q_ROOT)
        return descriptor.setting_id == setting_id ?
            XT1_STOCK_PREVIEW_ORDINARY :
            XT1_STOCK_PREVIEW_NONE;

    /* The catalog root at 0x00a079d8 also has menu_id 0xa2. Only slot A2's
     * descriptor is the opened Q cursor root; reject other same-ID nodes. */
    if (node != XT1_STOCK_PREVIEW_Q_ROOT_ADDRESS ||
        descriptor.rows_per_page != XT1_STOCK_PREVIEW_Q_CHILD_COUNT ||
        descriptor.child_array_pointer !=
            XT1_STOCK_PREVIEW_Q_CHILD_TABLE_ADDRESS)
        return XT1_STOCK_PREVIEW_NONE;

    {
        uint32_t selection, child_array, row_offset, child_address;
        uint32_t child_key, child_node;
        struct xt1_stock_preview_descriptor child_descriptor;

        if (!read_word(read, context,
                XT1_STOCK_PREVIEW_CURSOR_SELECTION_ADDRESS, &selection) ||
            selection >= XT1_STOCK_PREVIEW_Q_CHILD_COUNT ||
            (child_array = descriptor.child_array_pointer) == 0u ||
            (child_array & 3u) ||
            child_array > UINT32_MAX - 4u ||
            selection > (UINT32_MAX - child_array - 4u) /
                XT1_STOCK_PREVIEW_CHILD_BYTES)
            return XT1_STOCK_PREVIEW_NONE;

        row_offset = selection * XT1_STOCK_PREVIEW_CHILD_BYTES;
        if (!add_address(child_array, row_offset, &child_address) ||
            !read_word(read, context, child_address, &child_key) ||
            child_key == XT1_STOCK_PREVIEW_END_KEY ||
            !add_address(child_address, 4u, &child_address) ||
            !read_word(read, context, child_address, &child_node) ||
            !child_node || (child_node & 3u) ||
            !read_descriptor(read, context, child_node, &child_descriptor))
            return XT1_STOCK_PREVIEW_NONE;

        return child_descriptor.setting_id == setting_id ?
            XT1_STOCK_PREVIEW_Q_SELECTION :
            XT1_STOCK_PREVIEW_NONE;
    }
}

/* Runtime access uses the selected firmware's mapped address space. */
static int read_firmware_memory(void *context, uint32_t address,
                                void *destination, uint32_t size)
{
    const volatile unsigned char *source =
        (const volatile unsigned char *)(uintptr_t)address;
    unsigned char *out = destination;
    uint32_t index;
    (void)context;
    for (index = 0; index < size; ++index) out[index] = source[index];
    return 1;
}

int x70_settings_preview_context(unsigned int setting_id)
{
    return (int)xt1_stock_preview_classify(read_firmware_memory, 0, setting_id);
}

int x70_settings_preview_is_ordinary(unsigned int setting_id)
{
    uint32_t active, node;
    struct xt1_stock_preview_descriptor descriptor;
    return setting_id &&
        read_word(read_firmware_memory, 0, XT1_STOCK_PREVIEW_CURSOR_ACTIVE_ADDRESS,
                  &active) && active &&
        read_word(read_firmware_memory, 0, XT1_STOCK_PREVIEW_CURSOR_NODE_ADDRESS,
                  &node) && read_descriptor(read_firmware_memory, 0, node, &descriptor) &&
        descriptor.menu_id != XT1_STOCK_PREVIEW_Q_ROOT &&
        descriptor.setting_id == setting_id;
}

const unsigned int x70_settings_preview_quick_kind = XT1_STOCK_PREVIEW_Q_ROOT;
