#include "xt1_setup_menu.h"
#include "x70_mod_settings.h"
#include "fm_memory_range.h"

#define SETUP_ROOT_SETTING_ID 5u
#define SETUP_TEMPLATE_ROW_KEY 0x90u
#define SETUP_TEMPLATE_SETTING_ID 0x3eu
#define SETUP_TEMPLATE_ROWS 35u
#define SETUP_CATEGORY_SETTING_ID 0x41u
#define SETUP_CATEGORY_ROWS 6u
#define SETUP_LEAF_SETTING_ID 0x42u
#define SETUP_LEAF_ROWS 3u

extern struct xt1_option_node ui_setup_menu_node;
extern struct xt1_option_node *menu_tree_roots[];

static struct xt1_option_node * volatile *setup_root_slot(void)
{
    return (struct xt1_option_node * volatile *)(void *)
        &menu_tree_roots[XT1_SETUP_ROOT_INDEX];
}

static int stock_setup_valid(const struct xt1_option_node *root,
    const struct xt1_option_node **option_template,
    const struct xt1_option_node **page_template,
    const struct xt1_option_node **page_parent_template)
{
    static const uint32_t setup_row_keys[XT1_SETUP_STOCK_ROWS] = {
        0x7fu, 0xa0u, 0x90u, 0xa8u, 0x4du, 0x80u, 0x81u,
        0x62u, 0xaeu, 0x68u, 0x82u, 0xb0u, 0x4bu, 0x6cu,
        0x0cu, 0x65u, 0xafu, 0x91u, 0x8fu
    };
    static const uint32_t template_choice_keys[SETUP_TEMPLATE_ROWS] = {
        0x1u, 0x2u, 0x3u, 0x4u, 0xau, 0x5u, 0xbu, 0x9u,
        0x16u, 0x6u, 0x7u, 0x8u, 0x0u, 0xcu, 0x13u, 0x12u,
        0x10u, 0x14u, 0xfu, 0xeu, 0xdu, 0x15u, 0x19u, 0x17u,
        0x18u, 0x11u, 0x1au, 0x1bu, 0x1cu, 0x1du, 0x1eu, 0x1fu,
        0x20u, 0x21u, 0x22u
    };
    const struct xt1_option_child *children;
    const struct xt1_menu_record *records;
    const struct xt1_option_child *template_children;
    const struct xt1_menu_record *template_records;
    const struct xt1_option_node *category;
    const struct xt1_option_child *category_children;
    const struct xt1_menu_record *category_records;
    const struct xt1_option_node *leaf;
    const struct xt1_option_child *leaf_children;
    const struct xt1_menu_record *leaf_records;
    uintptr_t start, end;
    unsigned int index, previous;

    if (root != &ui_setup_menu_node ||
        root->word[0] != XT1_SETUP_ROOT_INDEX || root->word[1] != 0u ||
        root->word[2] != SETUP_ROOT_SETTING_ID || root->word[3] != 7u ||
        root->word[4] != 0u || root->word[5] != 0u || root->word[6] != 1u ||
        !root->word[7] || (root->word[7] & 3u) || root->word[10] != 0xe2u ||
        !root->word[8] || (root->word[8] & 3u) ||
        !root->word[9] || (root->word[9] & 3u))
        return 0;

    children = (const struct xt1_option_child *)(uintptr_t)root->word[8];
    records = (const struct xt1_menu_record *)(uintptr_t)root->word[9];
    if (!FM_memoryRange(children, (XT1_SETUP_STOCK_ROWS + 1u) * sizeof(*children),
               &start, &end) ||
        !FM_memoryRange(records, XT1_SETUP_STOCK_ROWS * sizeof(*records), &start, &end) ||
        children[XT1_SETUP_STOCK_ROWS].key != XT1_MENU_TABLE_END_KEY ||
        children[XT1_SETUP_STOCK_ROWS].child_pointer != 0u)
        return 0;
    for (index = 0; index < XT1_SETUP_STOCK_ROWS; ++index) {
        if (children[index].key != setup_row_keys[index] ||
            children[index].key == XT1_MENU_TABLE_END_KEY)
            return 0;
        for (previous = 0; previous < index; ++previous)
            if (children[previous].key == children[index].key) return 0;
    }
    if (!children[2].child_pointer || (children[2].child_pointer & 3u) ||
        !children[0].child_pointer || (children[0].child_pointer & 3u))
        return 0;

    /* Follow the checked SETUP key 0x7f through its stock category page to
     * the leaf-page descriptor used as metadata for caller-owned pages. */
    category = (const struct xt1_option_node *)(uintptr_t)
        children[0].child_pointer;
    if (!FM_memoryRange(category, sizeof(*category), &start, &end) ||
        category->word[0] != 0x4bu || category->word[1] != 5u ||
        category->word[2] != SETUP_CATEGORY_SETTING_ID ||
        category->word[3] != 6u || category->word[4] != 1u ||
        category->word[5] != 0u || category->word[6] != 0u ||
        category->word[7] != (uint32_t)(uintptr_t)root ||
        category->word[10] != 0x1afu || !category->word[8] ||
        (category->word[8] & 3u) || !category->word[9] ||
        (category->word[9] & 3u))
        return 0;
    category_children = (const struct xt1_option_child *)(uintptr_t)
        category->word[8];
    category_records = (const struct xt1_menu_record *)(uintptr_t)
        category->word[9];
    if (!FM_memoryRange(category_children,
            (SETUP_CATEGORY_ROWS + 1u) * sizeof(*category_children),
            &start, &end) ||
        !FM_memoryRange(category_records,
            SETUP_CATEGORY_ROWS * sizeof(*category_records), &start, &end) ||
        category_children[SETUP_CATEGORY_ROWS].key != XT1_MENU_TABLE_END_KEY ||
        category_children[SETUP_CATEGORY_ROWS].child_pointer != 0u ||
        category_children[0].key != 0u || !category_children[0].child_pointer ||
        (category_children[0].child_pointer & 3u))
        return 0;
    for (index = 0; index < SETUP_CATEGORY_ROWS; ++index) {
        if (category_children[index].key != index ||
            category_children[index].key == XT1_MENU_TABLE_END_KEY)
            return 0;
        for (previous = 0; previous < index; ++previous)
            if (category_children[previous].key == category_children[index].key)
                return 0;
    }

    leaf = (const struct xt1_option_node *)(uintptr_t)
        category_children[0].child_pointer;
    if (!FM_memoryRange(leaf, sizeof(*leaf), &start, &end) ||
        leaf->word[0] != 0x4bu || leaf->word[1] != 5u ||
        leaf->word[2] != SETUP_LEAF_SETTING_ID || leaf->word[3] != 6u ||
        leaf->word[4] != 0u || leaf->word[5] != 0u || leaf->word[6] != 0u ||
        leaf->word[7] != (uint32_t)(uintptr_t)category ||
        leaf->word[10] != 0x1b0u || !leaf->word[8] || (leaf->word[8] & 3u) ||
        !leaf->word[9] || (leaf->word[9] & 3u))
        return 0;
    leaf_children = (const struct xt1_option_child *)(uintptr_t)leaf->word[8];
    leaf_records = (const struct xt1_menu_record *)(uintptr_t)leaf->word[9];
    if (!FM_memoryRange(leaf_children,
               (SETUP_LEAF_ROWS + 1u) * sizeof(*leaf_children), &start, &end) ||
        !FM_memoryRange(leaf_records, SETUP_LEAF_ROWS * sizeof(*leaf_records),
               &start, &end) ||
        leaf_children[SETUP_LEAF_ROWS].key != XT1_MENU_TABLE_END_KEY ||
        leaf_children[SETUP_LEAF_ROWS].child_pointer != 0u)
        return 0;
    for (index = 0; index < SETUP_LEAF_ROWS; ++index)
        if (leaf_children[index].key != index ||
            leaf_children[index].child_pointer != 0u)
            return 0;
    *page_template = leaf;
    *page_parent_template = category;

    *option_template = (const struct xt1_option_node *)(uintptr_t)
        children[2].child_pointer;
    if ((*option_template)->word[0] != 0x4cu ||
        (*option_template)->word[1] != 0u ||
        (*option_template)->word[2] != SETUP_TEMPLATE_SETTING_ID ||
        (*option_template)->word[3] != 6u ||
        (*option_template)->word[4] != 0u || (*option_template)->word[5] != 0u ||
        (*option_template)->word[6] != 0u ||
        (*option_template)->word[7] != (uint32_t)(uintptr_t)root ||
        (*option_template)->word[10] != 0x1aeu ||
        !(*option_template)->word[8] || ((*option_template)->word[8] & 3u) ||
        !(*option_template)->word[9] || ((*option_template)->word[9] & 3u))
        return 0;
    template_children = (const struct xt1_option_child *)(uintptr_t)
        (*option_template)->word[8];
    template_records = (const struct xt1_menu_record *)(uintptr_t)
        (*option_template)->word[9];
    if (!FM_memoryRange(template_children, (SETUP_TEMPLATE_ROWS + 1u) * sizeof(*template_children),
               &start, &end) ||
        !FM_memoryRange(template_records, SETUP_TEMPLATE_ROWS * sizeof(*template_records),
               &start, &end) ||
        template_children[SETUP_TEMPLATE_ROWS].key != XT1_MENU_TABLE_END_KEY ||
        template_children[SETUP_TEMPLATE_ROWS].child_pointer != 0u)
        return 0;
    for (index = 0; index < SETUP_TEMPLATE_ROWS; ++index) {
        if (template_children[index].key != template_choice_keys[index] ||
            template_children[index].child_pointer != 0u)
            return 0;
        for (previous = 0; previous < index; ++previous)
            if (template_children[previous].key == template_children[index].key)
                return 0;
    }
    return 1;
}

int xt1_setup_menu_begin(struct xt1_menu_root_build *build,
    struct xt1_option_child *children_a,
    struct xt1_option_child *children_b,
    unsigned int child_capacity,
    struct xt1_menu_record *records_a,
    struct xt1_menu_record *records_b,
    unsigned int record_capacity,
    struct xt1_menu_root_allocation *allocations,
    unsigned int allocation_capacity)
{
    const struct xt1_option_node *option_template;
    const struct xt1_option_node *page_template;
    const struct xt1_option_node *page_parent_template;
    if (!stock_setup_valid(&ui_setup_menu_node, &option_template,
                           &page_template, &page_parent_template)) return -1;
    return xt1_menu_root_build_begin(build, setup_root_slot(),
        &ui_setup_menu_node, option_template, XT1_SETUP_STOCK_ROWS,
        SETUP_TEMPLATE_ROWS, page_template, SETUP_LEAF_ROWS,
        page_parent_template, SETUP_CATEGORY_ROWS,
        children_a, children_b, child_capacity,
        records_a, records_b, record_capacity, allocations,
        allocation_capacity);
}

int xt1_setup_menu_append_page(struct xt1_menu_root_build *build,
    unsigned int page_setting_id, unsigned int page_row_key,
    const struct xt1_menu_record *page_row_record,
    unsigned int child_setting_id, unsigned int child_row_key,
    const struct xt1_menu_record *child_row_record,
    const struct xt1_menu_root_page_storage *page_storage)
{
    if (!build || build->stock_root != &ui_setup_menu_node ||
        build->root_slot != setup_root_slot())
        return -1;
    if (!x70_mod_setting_owns_row(page_setting_id, SETUP_ROOT_SETTING_ID,
                                  page_row_key) ||
        !x70_mod_setting_owns_row(child_setting_id, page_setting_id,
                                  child_row_key))
        return -1;
    return xt1_menu_root_build_append_page(build, page_setting_id,
        page_row_key, page_row_record, child_setting_id, child_row_key,
        child_row_record, page_storage);
}

int xt1_setup_menu_append(struct xt1_menu_root_build *build,
    unsigned int setting_id, unsigned int row_key,
    const struct xt1_menu_record *row_record,
    const struct xt1_menu_root_option_storage *option_storage)
{
    if (!build || build->stock_root != &ui_setup_menu_node ||
        build->root_slot != setup_root_slot()) return -1;
    if (!x70_mod_setting_owns_row(setting_id, SETUP_ROOT_SETTING_ID, row_key))
        return -1;
    return xt1_menu_root_build_append(build, setting_id, row_key, row_record,
                                      option_storage);
}

int xt1_setup_menu_publish(struct xt1_menu_root_build *build)
{
    if (!build || build->stock_root != &ui_setup_menu_node ||
        build->root_slot != setup_root_slot())
        return -1;
    return xt1_menu_root_build_publish(build);
}
