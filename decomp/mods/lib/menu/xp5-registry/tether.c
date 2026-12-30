#include "tether.h"
#include "fm_uilib_text.h"

extern bool FM_TetherEnabled(void) __attribute__((weak));

enum {
    SHORT_TEXT = 0x08 / sizeof(uint32_t),
    LONG_TEXT = 0x10 / sizeof(uint32_t),
    RECORD_WORDS = FM_MENU_RECORD_BYTES / sizeof(uint32_t),
    SHADOW_ROWS = 7,
    PARENT_ROWS = 10,
};

/* X-T5 4.31 stock captions for CONNECTION MODE key 5. */
static const uint16_t wireless_short[] = u"WIRELESS...";
static const uint16_t wireless_long[] = u"WIRELESS TETHER SHOOTING FIXED";
static const uint16_t *const wireless_captions[] = {wireless_short, wireless_long};

static struct {
    struct fm_menu_node node;
    struct fm_menu_node parent;
    struct fm_menu_row parent_rows[PARENT_ROWS];
    struct fm_menu_row rows[SHADOW_ROWS];
    _Alignas(16) uint32_t records[SHADOW_ROWS][RECORD_WORDS];
} shadow;

static unsigned int building;
static unsigned int ready;

static bool build_shadow(const struct fm_menu_tether_occurrence *occurrence)
{
    static const int stock_keys[] = {0, 2, 6};
    static const struct fm_menu_row added[] = {{.key = 3}, {.key = 4}, {.key = 5}};
    enum { BEFORE = 2, ADDITIONS = sizeof added / sizeof *added };
    const struct fm_menu_node *node = occurrence->picker;
    const struct fm_menu_node *parent = occurrence->parent;

    if (!node || !parent || node->parent != parent || parent->index != occurrence->index ||
        node->index != occurrence->index || node->setting != occurrence->setting ||
        node->kind != 0 || node->rows_per_page != 8 || !node->records ||
        fm_menu_row_count(parent) != PARENT_ROWS - 1)
        return false;
    int choice = fm_menu_row_index(parent, occurrence->parent_key);
    if (choice < 0 || parent->children[choice].child != node)
        return false;

    /* The X-E5 stock leaf and X-T5 tether records share this layout.
     * Keep the stock leaf metadata and replace only the two caption IDs. */
    uint32_t records[ADDITIONS][RECORD_WORDS];
    for (size_t i = 0; i < ADDITIONS; ++i)
        fm_menu_copy_bytes(records[i], node->records, FM_MENU_RECORD_BYTES);
    records[0][SHORT_TEXT] = 0x09d8;
    records[0][LONG_TEXT] = 0x0f36;
    records[1][SHORT_TEXT] = 0x09d9;
    records[1][LONG_TEXT] = 0x0f37;

    if (!fm_menu_insert_rows(&shadow.node, shadow.rows, (unsigned char *)shadow.records,
                             SHADOW_ROWS, node, stock_keys, sizeof stock_keys / sizeof *stock_keys,
                             BEFORE, added, records, ADDITIONS))
        return false;
    unsigned int wireless = FM_UilibText_publish(wireless_captions, 2);
    if (!wireless)
        return false;
    shadow.records[BEFORE + 2][SHORT_TEXT] = wireless;
    shadow.records[BEFORE + 2][LONG_TEXT] = wireless + 1;

    shadow.parent = *parent;
    fm_menu_copy_bytes(shadow.parent_rows, parent->children, sizeof shadow.parent_rows);
    shadow.parent_rows[choice].child = &shadow.node;
    shadow.parent.children = shadow.parent_rows;
    return true;
}

/* The cursor and renderer can reach the same immutable copy. Publish it
 * once, after the records and UILIB captions are ready. Retry on a later
 * lookup if the text overlay was still loading. */
static bool prepare(const struct fm_menu_tether_occurrence *occurrence)
{
    if (__atomic_load_n(&ready, __ATOMIC_ACQUIRE))
        return true;
    if (__atomic_exchange_n(&building, 1u, __ATOMIC_ACQUIRE))
        return false;
    bool built = __atomic_load_n(&ready, __ATOMIC_RELAXED) || build_shadow(occurrence);
    if (built)
        __atomic_store_n(&ready, 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&building, 0u, __ATOMIC_RELEASE);
    return built;
}

static bool enabled(void)
{
    return FM_TetherEnabled && FM_TetherEnabled();
}

bool fm_menu_tether_parent_matches(const struct fm_menu_node *node,
    const struct fm_menu_tether_occurrence *occurrence)
{
    const struct fm_menu_node *stock = occurrence->parent;
    if (!node || node->index != stock->index || node->ordinal != stock->ordinal ||
        node->parent != stock->parent || node->setting != stock->setting)
        return false;
    int row = fm_menu_row_index(node, occurrence->parent_key);
    return row >= 0 && node->children[row].child == occurrence->picker;
}

struct fm_menu_node *fm_menu_tether_open(struct fm_menu_node *node,
    const struct fm_menu_node *active, const struct fm_menu_row *siblings,
    const struct fm_menu_tether_occurrence *occurrence)
{
    if (!node || node != occurrence->picker || node->parent != occurrence->parent ||
        !fm_menu_tether_parent_matches(active, occurrence) || siblings != active->children ||
        !enabled() || !prepare(occurrence))
        return node;
    return &shadow.node;
}

struct fm_menu_node *fm_menu_tether_draw_parent(struct fm_menu_node *registered,
    const struct fm_menu_node *active, const struct fm_menu_tether_occurrence *occurrence)
{
    if (!registered || registered != occurrence->parent)
        return registered;
    if (active == &shadow.node)
        return &shadow.parent;
    if (active == registered && enabled() && prepare(occurrence))
        return &shadow.parent;
    return registered;
}
