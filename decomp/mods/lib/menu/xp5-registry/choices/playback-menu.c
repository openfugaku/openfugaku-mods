#include "fm_menu_shadow_choices.h"
#include "fm_menu_stock_choices.h"
#include "fm_uilib_text.h"
#include "fm_playback_buttons.h"

extern bool FM_PlaybackButtons_prepare(void) __attribute__((weak));
extern unsigned int FM_PlaybackButtons_assignment(void) __attribute__((weak));
extern int FM_PlaybackButtons_setAssignment(unsigned int) __attribute__((weak));

enum {
    FM_PLAYBACK_BUTTON_ROW = 0x254,
    STOCK_OPTIONS = 3,
    OPTIONS = 6,
    BUTTON_ROWS = 20,
    RECORD_WORDS = FM_MENU_RECORD_BYTES / sizeof(uint32_t),
    SHORT_TEXT = 2,
    LONG_TEXT = 4,
};

static const int option_keys[OPTIONS] = {4, 0, 5, 8, 9, 10};

static struct {
    struct fm_menu_node parent;
    struct fm_menu_node fn;
    struct fm_menu_shadow_choice bluetooth;
    struct fm_menu_row parent_rows[BUTTON_ROWS + 2];
    struct fm_menu_row fn_rows[OPTIONS + 1];
    struct fm_menu_row bt_rows[OPTIONS + 1];
    _Alignas(16) uint32_t parent_records[BUTTON_ROWS + 2][RECORD_WORDS];
    _Alignas(16) uint32_t fn_records[OPTIONS + 1][RECORD_WORDS];
    _Alignas(16) uint32_t bt_records[OPTIONS + 1][RECORD_WORDS];
} shadow;

static unsigned int building;
static unsigned int ready;

static int current(unsigned int context)
{
    (void)context;
    unsigned int key = FM_PlaybackButtons_assignment();
    for (unsigned int i = 0; i < OPTIONS; ++i)
        if ((unsigned int)option_keys[i] == key)
            return i;
    /* The stock picker needs a valid initial highlight even when there is
     * no assignment. Only OK persists an assignment. */
    return 0;
}

static int apply(unsigned int context, unsigned int row)
{
    (void)context;
    return row < OPTIONS && FM_PlaybackButtons_setAssignment(option_keys[row]);
}

static bool build(const struct fm_menu_node *parent, const struct fm_menu_node *fn)
{
    const struct fm_menu_node *layout = FM_MenuStock_choiceLayout();
    int existing = fm_menu_row_index(parent, 0x253);
    if (existing < 0 || fm_menu_row_count(parent) != BUTTON_ROWS ||
        !parent->records || parent->children[existing].child != fn ||
        fm_menu_row_index(parent, FM_PLAYBACK_BUTTON_ROW) >= 0 ||
        !layout || fn->parent != parent || fn->setting != FM_PLAYBACK_SETTING ||
        fn->kind != 10 || fn->rows_per_page != 8 || !fn->records)
        return false;

    static const struct fm_menu_row added[] = {{.key = 8}, {.key = 9}, {.key = 10}};
    static const uint32_t text_ids[] = {0x5fb, 0x601, 0x134a};
    uint32_t records[OPTIONS - STOCK_OPTIONS][RECORD_WORDS];
    for (unsigned int i = 0; i < OPTIONS - STOCK_OPTIONS; ++i) {
        fm_menu_copy_bytes(records[i], fn->records, FM_MENU_RECORD_BYTES);
        records[i][SHORT_TEXT] = records[i][LONG_TEXT] = text_ids[i];
    }
    if (!fm_menu_insert_rows(&shadow.fn, shadow.fn_rows, (unsigned char *)shadow.fn_records,
                             OPTIONS + 1, fn, option_keys, STOCK_OPTIONS, STOCK_OPTIONS,
                             added, records, OPTIONS - STOCK_OPTIONS))
        return false;

    static const uint16_t caption[] = u"\uf349BLUETOOTH BUTTON SETTING";
    static const uint16_t *const captions[] = {caption};
    unsigned int title = FM_UilibText_publish(captions, 1);
    if (!title)
        return false;

    /* Both pickers use the stock Button/Dial list renderer. Their settings
     * distinguish them beneath the shared registry index. */
    int insert = existing + 1;
    fm_menu_copy_bytes(shadow.parent_rows, parent->children, insert * sizeof *shadow.parent_rows);
    fm_menu_copy_bytes(shadow.parent_records, parent->records, insert * FM_MENU_RECORD_BYTES);
    fm_menu_copy_bytes(shadow.parent_rows + insert + 1, parent->children + insert,
                       (BUTTON_ROWS + 1 - insert) * sizeof *shadow.parent_rows);
    fm_menu_copy_bytes(shadow.parent_records + insert + 1,
                       parent->records + insert * FM_MENU_RECORD_BYTES,
                       (BUTTON_ROWS + 1 - insert) * FM_MENU_RECORD_BYTES);
    fm_menu_copy_bytes(shadow.parent_records[insert], shadow.parent_records[existing],
                       FM_MENU_RECORD_BYTES);
    shadow.parent_records[insert][LONG_TEXT] = title;
    shadow.parent_rows[existing].child = &shadow.fn;
    shadow.parent_rows[insert] = (struct fm_menu_row){
        .key = FM_PLAYBACK_BUTTON_ROW, .child = &shadow.bluetooth.node,
    };
    shadow.parent = *parent;
    shadow.parent.children = shadow.parent_rows;
    shadow.parent.records = (unsigned char *)shadow.parent_records;
    shadow.fn.parent = &shadow.parent;

    uint32_t labels[OPTIONS];
    for (unsigned int i = 0; i < OPTIONS; ++i)
        labels[i] = shadow.fn_records[i][SHORT_TEXT];
    shadow.bluetooth = (struct fm_menu_shadow_choice){
        .count = OPTIONS, .current = current, .apply = apply,
    };
    if (FM_MenuShadow_choice(&shadow.bluetooth, &shadow.fn, &shadow.parent,
                             FM_MenuStock_choiceSetting(0), title, labels,
                             shadow.bt_rows, shadow.bt_records))
        return false;
    shadow.bluetooth.node.ordinal = layout->ordinal;
    for (unsigned int i = 0; i < OPTIONS; ++i)
        shadow.bt_records[i][LONG_TEXT] = shadow.fn_records[i][LONG_TEXT];
    return true;
}

struct fm_menu_node *FM_PlaybackButtons_mapNode(struct fm_menu_node *node,
    const struct fm_menu_node *active, const struct fm_menu_node *parent,
    const struct fm_menu_node *fn)
{
    if (node != parent && node != fn)
        return node;
    if (node == fn && active != parent && active != &shadow.parent &&
        active != fn && active != &shadow.fn)
        return node;
    if (node == parent && active != parent && active != &shadow.parent &&
        active != fn && active != &shadow.fn && active != &shadow.bluetooth.node &&
        active != parent->parent && (!active || active->parent != parent))
        return node;
    if (!__atomic_load_n(&ready, __ATOMIC_ACQUIRE)) {
        if (!FM_PlaybackButtons_prepare || !FM_PlaybackButtons_prepare() ||
            __atomic_exchange_n(&building, 1u, __ATOMIC_ACQUIRE))
            return node;
        if (build(parent, fn))
            __atomic_store_n(&ready, 1u, __ATOMIC_RELEASE);
        __atomic_store_n(&building, 0u, __ATOMIC_RELEASE);
    }
    if (!__atomic_load_n(&ready, __ATOMIC_ACQUIRE))
        return node;
    return node == fn ? &shadow.fn : &shadow.parent;
}

struct fm_menu_node *FM_PlaybackButtons_lookupNode(int index, const struct fm_menu_node *active)
{
    if (!__atomic_load_n(&ready, __ATOMIC_ACQUIRE))
        return 0;
    if (index == shadow.parent.index &&
        (active == &shadow.parent || active == &shadow.fn || active == &shadow.bluetooth.node))
        return &shadow.parent;
    return 0;
}

const struct fm_menu_shadow_choice *FM_PlaybackButtons_choice(const struct fm_menu_node *active)
{
    return __atomic_load_n(&ready, __ATOMIC_ACQUIRE) &&
           (active == &shadow.parent || active == &shadow.bluetooth.node)
        ? &shadow.bluetooth : 0;
}

void FM_PlaybackButtons_writeMenuSetting(const struct fm_menu_node *active,
    int setting, int option, int bank, void (*stock_write)(int, int, int))
{
    const struct fm_menu_shadow_choice *choice = FM_PlaybackButtons_choice(active);
    if (choice && active == &choice->node && setting == choice->node.setting && bank == 0)
        return;
    stock_write(setting, option, bank);
}

const struct fm_menu_node *FM_PlaybackButtons_listInfoNode(int index, int setting)
{
    if (!__atomic_load_n(&ready, __ATOMIC_ACQUIRE))
        return 0;

    struct fm_menu_node *picker = &shadow.bluetooth.node;
    /* The parent index and Bluetooth setting identify this picker even if
     * UILIB reads the metadata after the stock cursor has moved. */
    if (index == shadow.parent.index && setting == picker->setting)
        return picker;
    return 0;
}
