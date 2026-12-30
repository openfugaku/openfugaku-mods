#include "xt1_menu_root.h"
#include "x70_mod_settings.h"
#include "fm_memory_range.h"

#define BUILD_MAGIC 0x58543152u
#define NO_ACTIVE_TABLE ((unsigned int)-1)
#define RANGE_LIMIT 24u

struct memory_range {
    const void *pointer;
    size_t bytes;
};

static int disjoint(const struct memory_range *first,
                    const struct memory_range *second)
{
    uintptr_t first_start, first_end, second_start, second_end;
    if (!FM_memoryRange(first->pointer, first->bytes, &first_start, &first_end) ||
        !FM_memoryRange(second->pointer, second->bytes, &second_start, &second_end))
        return 0;
    return first_start >= second_end || second_start >= first_end;
}

static int add_range(struct memory_range *ranges, unsigned int *count,
                     const void *pointer, size_t bytes)
{
    if (!pointer && !bytes) return 1;
    if (*count >= RANGE_LIMIT || !pointer || !bytes) return 0;
    ranges[*count].pointer = pointer;
    ranges[*count].bytes = bytes;
    ++*count;
    return 1;
}

static int add_node_tables(struct memory_range *ranges, unsigned int *count,
                           const struct xt1_option_node *node,
                           unsigned int rows)
{
    const struct xt1_option_child *children;
    const struct xt1_menu_record *records;
    if (!node || rows > XT1_MENU_TABLE_MAX_ROWS ||
        !node->word[8] || (node->word[8] & 3u) ||
        !node->word[9] || (node->word[9] & 3u))
        return 0;
    children = (const struct xt1_option_child *)(uintptr_t)node->word[8];
    records = (const struct xt1_menu_record *)(uintptr_t)node->word[9];
    return add_range(ranges, count, node, sizeof(*node)) &&
        add_range(ranges, count, children,
                  ((size_t)rows + 1u) * sizeof(*children)) &&
        add_range(ranges, count, records,
                  (size_t)rows * sizeof(*records));
}

static int option_storage_ranges(
    const struct xt1_menu_root_option_storage *storage,
    struct memory_range *ranges, unsigned int *count)
{
    size_t child_bytes;
    if (!storage || !storage->node || !storage->children || !storage->records ||
        !storage->child_capacity || !storage->record_bytes ||
        ((uintptr_t)storage->node & 3u) ||
        ((uintptr_t)storage->children & 3u) ||
        ((uintptr_t)storage->records & 3u) ||
        (uintptr_t)storage->node > UINT32_MAX ||
        (uintptr_t)storage->children > UINT32_MAX ||
        (uintptr_t)storage->records > UINT32_MAX ||
        storage->child_capacity > (size_t)-1 / sizeof(*storage->children))
        return 0;
    child_bytes = (size_t)storage->child_capacity * sizeof(*storage->children);
    return add_range(ranges, count, storage->node, sizeof(*storage->node)) &&
        add_range(ranges, count, storage->children, child_bytes) &&
        add_range(ranges, count, storage->records, storage->record_bytes);
}

static int page_storage_ranges(const struct xt1_menu_root_page_storage *storage,
    struct memory_range *ranges, unsigned int *count)
{
    if (!storage || !storage->node || !storage->children || !storage->records ||
        storage->child_capacity < 2u || !storage->record_capacity ||
        ((uintptr_t)storage->node & 3u) ||
        ((uintptr_t)storage->children & 3u) ||
        ((uintptr_t)storage->records & 3u) ||
        (uintptr_t)storage->node > UINT32_MAX ||
        (uintptr_t)storage->children > UINT32_MAX ||
        (uintptr_t)storage->records > UINT32_MAX ||
        storage->child_capacity > (size_t)-1 / sizeof(*storage->children) ||
        storage->record_capacity > (size_t)-1 / sizeof(*storage->records))
        return 0;
    return add_range(ranges, count, storage->node, sizeof(*storage->node)) &&
        add_range(ranges, count, storage->children,
                  (size_t)storage->child_capacity * sizeof(*storage->children)) &&
        add_range(ranges, count, storage->records,
                  (size_t)storage->record_capacity * sizeof(*storage->records)) &&
        option_storage_ranges(&storage->option, ranges, count);
}

static int disjoint_sets(const struct memory_range *first,
                         unsigned int first_count,
                         const struct memory_range *second,
                         unsigned int second_count)
{
    unsigned int left, right;
    for (left = 0; left < first_count; ++left)
        for (right = 0; right < second_count; ++right)
            if (!disjoint(&first[left], &second[right])) return 0;
    return 1;
}

static int pairwise_disjoint(const struct memory_range *ranges,
                             unsigned int count)
{
    unsigned int first, second;
    for (first = 0; first < count; ++first)
        for (second = 0; second < first; ++second)
            if (!disjoint(&ranges[first], &ranges[second])) return 0;
    return 1;
}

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
    unsigned int allocation_capacity)
{
    struct memory_range inputs[12], outputs[6];
    unsigned int input_count = 0u, output_count = 0u;
    size_t child_bytes, record_bytes, allocation_bytes;
    uintptr_t start, end;

    if (!build || ((uintptr_t)build & 3u) || (uintptr_t)build > UINT32_MAX ||
        build->magic || !root_slot || ((uintptr_t)root_slot & 3u) ||
        (uintptr_t)root_slot > UINT32_MAX || !stock_root ||
        ((uintptr_t)stock_root & 3u) || (uintptr_t)stock_root > UINT32_MAX ||
        !option_template || ((uintptr_t)option_template & 3u) ||
        (uintptr_t)option_template > UINT32_MAX || !stock_rows ||
        stock_rows > XT1_MENU_TABLE_MAX_ROWS || !option_template_rows ||
        option_template_rows > XT1_MENU_TABLE_MAX_ROWS ||
        ((!page_template) != (!page_template_rows)) ||
        page_template_rows > XT1_MENU_TABLE_MAX_ROWS ||
        (page_template && (((uintptr_t)page_template & 3u) ||
                           (uintptr_t)page_template > UINT32_MAX)) ||
        ((!page_parent_template) != (!page_parent_template_rows)) ||
        ((!page_template) != (!page_parent_template)) ||
        page_parent_template_rows > XT1_MENU_TABLE_MAX_ROWS ||
        (page_parent_template &&
         (((uintptr_t)page_parent_template & 3u) ||
          (uintptr_t)page_parent_template > UINT32_MAX)) ||
        !children_a || !children_b || !records_a || !records_b || !allocations ||
        ((uintptr_t)children_a & 3u) || ((uintptr_t)children_b & 3u) ||
        ((uintptr_t)records_a & 3u) || ((uintptr_t)records_b & 3u) ||
        ((uintptr_t)allocations & 3u) || child_capacity < stock_rows + 2u ||
        record_capacity < stock_rows + 1u || !allocation_capacity ||
        child_capacity > (size_t)-1 / sizeof(*children_a) ||
        record_capacity > (size_t)-1 / sizeof(*records_a) ||
        allocation_capacity > (size_t)-1 / sizeof(*allocations) ||
        *root_slot != stock_root)
        return -1;

    child_bytes = (size_t)child_capacity * sizeof(*children_a);
    record_bytes = (size_t)record_capacity * sizeof(*records_a);
    allocation_bytes = (size_t)allocation_capacity * sizeof(*allocations);
    if (!FM_memoryRange(build, sizeof(*build), &start, &end) ||
        !FM_memoryRange((const void *)(uintptr_t)root_slot,
               sizeof(*root_slot), &start, &end) ||
        !FM_memoryRange(allocations, allocation_bytes, &start, &end))
        return -1;

    if (!add_node_tables(inputs, &input_count, stock_root, stock_rows) ||
        !add_node_tables(inputs, &input_count, option_template,
                         option_template_rows) ||
        (page_template &&
         !add_node_tables(inputs, &input_count, page_template,
                          page_template_rows)) ||
        (page_parent_template &&
         !add_node_tables(inputs, &input_count, page_parent_template,
                          page_parent_template_rows)) ||
        !add_range(outputs, &output_count, build, sizeof(*build)) ||
        !add_range(outputs, &output_count,
                   (const void *)(uintptr_t)root_slot, sizeof(*root_slot)) ||
        !add_range(outputs, &output_count, children_a, child_bytes) ||
        !add_range(outputs, &output_count, children_b, child_bytes) ||
        !add_range(outputs, &output_count, records_a, record_bytes) ||
        !add_range(outputs, &output_count, records_b, record_bytes))
        return -1;
    /* The ledger and root slot are also protected from every output table. */
    {
        struct memory_range ledger = { allocations, allocation_bytes };
        if (!disjoint_sets(outputs, output_count, inputs, input_count) ||
            !pairwise_disjoint(outputs, output_count) ||
            !disjoint_sets(outputs, output_count, &ledger, 1u) ||
            !disjoint(&ledger, &outputs[0]) ||
            !disjoint(&ledger, &outputs[1]) ||
            !disjoint_sets(&ledger, 1u, inputs, input_count))
            return -1;
    }

    build->root_slot = root_slot;
    build->stock_root = stock_root;
    build->option_template = option_template;
    build->page_template = page_template;
    build->page_parent_template = page_parent_template;
    build->root = *stock_root;
    build->children[0] = children_a;
    build->children[1] = children_b;
    build->records[0] = records_a;
    build->records[1] = records_b;
    build->allocations = allocations;
    build->child_capacity = child_capacity;
    build->record_capacity = record_capacity;
    build->allocation_capacity = allocation_capacity;
    build->initial_row_count = stock_rows;
    build->row_count = stock_rows;
    build->setting_count = 0u;
    build->option_template_rows = option_template_rows;
    build->page_template_rows = page_template_rows;
    build->page_parent_template_rows = page_parent_template_rows;
    build->active_table = NO_ACTIVE_TABLE;
    build->magic = BUILD_MAGIC;
    return 0;
}

static int append_state_valid(const struct xt1_menu_root_build *build)
{
    if (!build || build->magic != BUILD_MAGIC || !build->stock_root ||
        !build->root_slot || !build->allocations ||
        build->initial_row_count > XT1_MENU_TABLE_MAX_ROWS ||
        build->setting_count >= build->allocation_capacity ||
        build->setting_count > XT1_MENU_TABLE_MAX_ROWS - build->initial_row_count ||
        build->row_count != build->initial_row_count + build->setting_count ||
        build->row_count >= XT1_MENU_TABLE_MAX_ROWS ||
        build->child_capacity < build->row_count + 2u ||
        build->record_capacity < build->row_count + 1u)
        return 0;
    if (build->active_table == NO_ACTIVE_TABLE)
        return !build->setting_count &&
            build->root.word[8] == build->stock_root->word[8] &&
            build->root.word[9] == build->stock_root->word[9];
    return build->active_table < 2u && build->setting_count &&
        build->root.word[8] == (uint32_t)(uintptr_t)
            build->children[build->active_table] &&
        build->root.word[9] == (uint32_t)(uintptr_t)
            build->records[build->active_table];
}

static int storage_disjoint(const struct xt1_menu_root_build *build,
    const struct memory_range *new_ranges, unsigned int new_count)
{
    struct memory_range protected_ranges[RANGE_LIMIT];
    unsigned int protected_count = 0u, index, prior;
    size_t child_bytes, record_bytes, allocation_bytes;

    if (new_count > RANGE_LIMIT || !pairwise_disjoint(new_ranges, new_count) ||
        !append_state_valid(build))
        return 0;
    child_bytes = (size_t)build->child_capacity * sizeof(*build->children[0]);
    record_bytes = (size_t)build->record_capacity * sizeof(*build->records[0]);
    allocation_bytes = (size_t)build->allocation_capacity * sizeof(*build->allocations);
    if (!add_range(protected_ranges, &protected_count, build, sizeof(*build)) ||
        !add_range(protected_ranges, &protected_count,
                   (const void *)(uintptr_t)build->root_slot,
                   sizeof(*build->root_slot)) ||
        !add_range(protected_ranges, &protected_count, build->allocations,
                   allocation_bytes) ||
        !add_range(protected_ranges, &protected_count, build->children[0], child_bytes) ||
        !add_range(protected_ranges, &protected_count, build->children[1], child_bytes) ||
        !add_range(protected_ranges, &protected_count, build->records[0], record_bytes) ||
        !add_range(protected_ranges, &protected_count, build->records[1], record_bytes) ||
        !add_node_tables(protected_ranges, &protected_count, build->stock_root,
                         build->initial_row_count) ||
        !add_node_tables(protected_ranges, &protected_count, build->option_template,
                         build->option_template_rows) ||
        (build->page_template &&
         !add_node_tables(protected_ranges, &protected_count, build->page_template,
                          build->page_template_rows)) ||
        (build->page_parent_template &&
         !add_node_tables(protected_ranges, &protected_count,
                          build->page_parent_template,
                          build->page_parent_template_rows)))
        return 0;
    if (!disjoint_sets(new_ranges, new_count, protected_ranges, protected_count))
        return 0;

    for (prior = 0; prior < build->setting_count; ++prior) {
        const struct xt1_menu_root_page_storage *previous =
            &build->allocations[prior].storage;
        struct memory_range prior_ranges[6];
        unsigned int prior_count = 0u;
        if (previous->node) {
            if (!page_storage_ranges(previous, prior_ranges, &prior_count)) return 0;
        } else if (!option_storage_ranges(&previous->option, prior_ranges,
                                         &prior_count)) {
            return 0;
        }
        if (!disjoint_sets(new_ranges, new_count, prior_ranges, prior_count)) return 0;
    }
    for (index = 0; index < new_count; ++index) {
        uintptr_t start, end;
        if (!FM_memoryRange(new_ranges[index].pointer, new_ranges[index].bytes, &start, &end))
            return 0;
    }
    return 1;
}

static int root_key_available(const struct xt1_menu_root_build *build,
                              unsigned int row_key)
{
    const struct xt1_option_child *children;
    unsigned int index;
    if (row_key == XT1_MENU_TABLE_END_KEY || !append_state_valid(build)) return 0;
    if (build->active_table == NO_ACTIVE_TABLE)
        children = (const struct xt1_option_child *)(uintptr_t)
            build->stock_root->word[8];
    else
        children = build->children[build->active_table];
    for (index = 0; index < build->row_count; ++index)
        if (children[index].key == row_key) return 0;
    return children[build->row_count].key == XT1_MENU_TABLE_END_KEY &&
        children[build->row_count].child_pointer == 0u;
}

static int setting_id_available(const struct xt1_menu_root_build *build,
                                unsigned int setting_id)
{
    unsigned int index;
    for (index = 0; index < build->setting_count; ++index)
        if (build->allocations[index].setting_id == setting_id ||
            build->allocations[index].child_setting_id == setting_id)
            return 0;
    return 1;
}

static const struct xt1_option_node *root_table_source(
    const struct xt1_menu_root_build *build, struct xt1_option_node *copy,
    unsigned int *output_table)
{
    if (build->active_table == NO_ACTIVE_TABLE) {
        *output_table = 0u;
        return build->stock_root;
    }
    *copy = build->root;
    *output_table = build->active_table ^ 1u;
    return copy;
}

static void store_root_allocation(struct xt1_menu_root_build *build,
    unsigned int setting_id, unsigned int row_key,
    unsigned int child_setting_id, unsigned int child_row_key,
    const struct xt1_menu_root_page_storage *storage)
{
    struct xt1_menu_root_allocation allocation;
    unsigned int byte;
    for (byte = 0; byte < sizeof(allocation); ++byte)
        ((uint8_t *)&allocation)[byte] = 0u;
    allocation.setting_id = setting_id;
    allocation.row_key = row_key;
    allocation.child_setting_id = child_setting_id;
    allocation.child_row_key = child_row_key;
    allocation.storage = *storage;
    build->allocations[build->setting_count] = allocation;
}

int xt1_menu_root_build_append(struct xt1_menu_root_build *build,
    unsigned int setting_id, unsigned int row_key,
    const struct xt1_menu_record *row_record,
    const struct xt1_menu_root_option_storage *option_storage)
{
    struct xt1_option_node current_root;
    struct xt1_menu_root_page_storage page_storage;
    struct xt1_menu_record record_copy;
    struct memory_range new_ranges[3];
    unsigned int new_count = 0u, output_table;
    const struct xt1_option_node *root_template;
    int choice_count, row_count;
    unsigned int byte;

    for (byte = 0; byte < sizeof(page_storage); ++byte)
        ((uint8_t *)&page_storage)[byte] = 0u;

    if (!append_state_valid(build) || !row_record ||
        ((uintptr_t)row_record & 3u) || (uintptr_t)row_record > UINT32_MAX ||
        !x70_mod_setting_is_registered(setting_id) ||
        !setting_id_available(build, setting_id) || !root_key_available(build, row_key) ||
        !option_storage_ranges(option_storage, new_ranges, &new_count) ||
        !storage_disjoint(build, new_ranges, new_count))
        return -1;

    record_copy = *row_record;
    choice_count = xt1_option_node_build(build->option_template, setting_id,
        (uint32_t)(uintptr_t)&build->root, option_storage->node,
        option_storage->children, option_storage->child_capacity,
        option_storage->records, option_storage->record_bytes);
    if (choice_count < 0) return -1;

    root_template = root_table_source(build, &current_root, &output_table);
    row_count = xt1_menu_node_append_child(root_template, build->row_count,
        row_key, option_storage->node, &record_copy, &build->root,
        build->children[output_table], build->child_capacity,
        build->records[output_table], build->record_capacity);
    if (row_count < 0) return -1;

    page_storage.option = *option_storage;
    store_root_allocation(build, setting_id, row_key, 0u, 0u, &page_storage);
    build->active_table = output_table;
    build->row_count = (unsigned int)row_count;
    ++build->setting_count;
    return choice_count;
}

int xt1_menu_root_build_append_page(struct xt1_menu_root_build *build,
    unsigned int page_setting_id, unsigned int page_row_key,
    const struct xt1_menu_record *page_row_record,
    unsigned int child_setting_id, unsigned int child_row_key,
    const struct xt1_menu_record *child_row_record,
    const struct xt1_menu_root_page_storage *page_storage)
{
    struct xt1_option_node current_root, page_result;
    struct xt1_menu_root_page_storage storage_copy;
    struct xt1_option_child page_child, page_sentinel;
    struct xt1_menu_record root_record_copy, child_record_copy;
    struct memory_range new_ranges[6];
    unsigned int new_count = 0u, output_table, word;
    const struct xt1_option_node *root_template;
    int choice_count, row_count;

    if (!append_state_valid(build) || !build->page_template || !page_storage ||
        !build->page_template_rows || !page_row_record || !child_row_record ||
        ((uintptr_t)page_row_record & 3u) ||
        ((uintptr_t)child_row_record & 3u) ||
        (uintptr_t)page_row_record > UINT32_MAX ||
        (uintptr_t)child_row_record > UINT32_MAX ||
        child_row_key == XT1_MENU_TABLE_END_KEY ||
        page_setting_id == child_setting_id ||
        !x70_mod_setting_owns_row(page_setting_id, build->root.word[2],
                                  page_row_key) ||
        !x70_mod_setting_owns_row(child_setting_id, page_setting_id,
                                  child_row_key) ||
        !setting_id_available(build, page_setting_id) ||
        !setting_id_available(build, child_setting_id) ||
        !root_key_available(build, page_row_key))
        return -1;

    storage_copy = *page_storage;
    if (!page_storage_ranges(&storage_copy, new_ranges, &new_count) ||
        !storage_disjoint(build, new_ranges, new_count))
        return -1;
    root_record_copy = *page_row_record;
    child_record_copy = *child_row_record;

    choice_count = xt1_option_node_build(build->option_template,
        child_setting_id, (uint32_t)(uintptr_t)storage_copy.node,
        storage_copy.option.node, storage_copy.option.children,
        storage_copy.option.child_capacity, storage_copy.option.records,
        storage_copy.option.record_bytes);
    if (choice_count < 0) return -1;

    page_child.key = child_row_key;
    page_child.child_pointer = (uint32_t)(uintptr_t)storage_copy.option.node;
    page_sentinel.key = XT1_MENU_TABLE_END_KEY;
    page_sentinel.child_pointer = 0u;
    storage_copy.children[0] = page_child;
    storage_copy.children[1] = page_sentinel;
    storage_copy.records[0] = child_record_copy;

    for (word = 0; word < 11u; ++word)
        page_result.word[word] = build->page_template->word[word];
    page_result.word[2] = page_setting_id;
    page_result.word[7] = (uint32_t)(uintptr_t)&build->root;
    page_result.word[8] = (uint32_t)(uintptr_t)storage_copy.children;
    page_result.word[9] = (uint32_t)(uintptr_t)storage_copy.records;
    for (word = 0; word < 11u; ++word)
        storage_copy.node->word[word] = page_result.word[word];

    root_template = root_table_source(build, &current_root, &output_table);
    row_count = xt1_menu_node_append_child(root_template, build->row_count,
        page_row_key, storage_copy.node, &root_record_copy, &build->root,
        build->children[output_table], build->child_capacity,
        build->records[output_table], build->record_capacity);
    if (row_count < 0) return -1;

    store_root_allocation(build, page_setting_id, page_row_key,
        child_setting_id, child_row_key, &storage_copy);
    build->active_table = output_table;
    build->row_count = (unsigned int)row_count;
    ++build->setting_count;
    return choice_count;
}

int xt1_menu_root_build_publish(struct xt1_menu_root_build *build)
{
    struct xt1_option_node * volatile *root_slot;
    const struct xt1_option_child *children;
    uintptr_t start, end;
    size_t child_bytes, record_bytes;
    unsigned int word;

    if (!build || build->magic != BUILD_MAGIC || !build->root_slot ||
        ((uintptr_t)build->root_slot & 3u) ||
        (uintptr_t)build->root_slot > UINT32_MAX || !build->stock_root ||
        !build->setting_count || build->setting_count > build->allocation_capacity ||
        build->initial_row_count > XT1_MENU_TABLE_MAX_ROWS ||
        build->setting_count > XT1_MENU_TABLE_MAX_ROWS - build->initial_row_count ||
        build->active_table > 1u || build->row_count > XT1_MENU_TABLE_MAX_ROWS ||
        build->row_count != build->initial_row_count + build->setting_count ||
        build->child_capacity < build->row_count + 1u ||
        build->record_capacity < build->row_count ||
        !build->children[build->active_table] || !build->records[build->active_table] ||
        build->child_capacity > (size_t)-1 / sizeof(*build->children[0]) ||
        build->record_capacity > (size_t)-1 / sizeof(*build->records[0]) ||
        build->root.word[8] != (uint32_t)(uintptr_t)build->children[build->active_table] ||
        build->root.word[9] != (uint32_t)(uintptr_t)build->records[build->active_table])
        return -1;

    child_bytes = ((size_t)build->row_count + 1u) * sizeof(*build->children[0]);
    record_bytes = (size_t)build->row_count * sizeof(*build->records[0]);
    if ((uintptr_t)build->children[build->active_table] > UINT32_MAX ||
        (uintptr_t)build->records[build->active_table] > UINT32_MAX ||
        !FM_memoryRange(build->children[build->active_table], child_bytes, &start, &end) ||
        !FM_memoryRange(build->records[build->active_table], record_bytes, &start, &end))
        return -1;
    for (word = 0; word < 11u; ++word) {
        if (word == 8u || word == 9u) continue;
        if (build->root.word[word] != build->stock_root->word[word]) return -1;
    }
    children = build->children[build->active_table];
    root_slot = build->root_slot;
    if (children[build->row_count].key != XT1_MENU_TABLE_END_KEY ||
        children[build->row_count].child_pointer != 0u ||
        *root_slot != build->stock_root)
        return -1;

    __asm__ volatile("dmb" ::: "memory");
    *root_slot = &build->root;
    return 0;
}
