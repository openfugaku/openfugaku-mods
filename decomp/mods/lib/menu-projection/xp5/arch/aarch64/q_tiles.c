#define FM_PROJECTION_Q_ATTACH_PROVIDER
#include "fm_xp5_projection.h"
#include "fm_xp5_q_tiles.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fm_action.h"
#include "fm_action_declare.h"
#include "fm_event.h"
#include "fm_lifetime_drain.h"
#include "fm_menu_shadow_choices.h"
#include "fm_menu_stock.h"
#include "fm_menu_stock_choices.h"
#include "fm_menu_xp5.h"
#include "fm_uilib_text.h"
#include "menu_projection_xp5_target.generated.h"

/* A body whose target names no Q menu nodes has no Q tiles: nothing below is compiled for it, and the
 * projection's attach binding (fm_xp5_q_tiles.h) stays unbound. */
#ifdef MENU_PROJECTION_XP5_Q_MENU_NODE

extern const volatile uint32_t ui_record_mode;

enum {
    Q_MAX_ACTIONS = 16,
    Q_MAX_OPTIONS = 16,
    Q_POOL_OPTIONS = 64,        /* options of all Q actions together */
    Q_MAX_BANKS = 8,
    Q_STOCK_MAX = 64,
    Q_KEY_BASE = 0x1000,
    Q_TILES = MENU_PROJECTION_XP5_Q_TILES_COUNT,
    Q_MENU_NODE = MENU_PROJECTION_XP5_Q_MENU_NODE,
    Q_EDIT_NODE = MENU_PROJECTION_XP5_Q_EDIT_NODE,
    Q_EDIT_ITEM_NODE = MENU_PROJECTION_XP5_Q_EDIT_ITEM_NODE,
    RECORD_WORDS = FM_MENU_RECORD_BYTES / sizeof(uint32_t),
    SHORT_TEXT = 2,
    LONG_TEXT = 4,
    PICTURE = 8,                /* a value record's tile picture */
    STOCK_PICTURE = 0xff,       /* top byte of a picture stock holds itself */
    LABEL_CHARS = 27,
};

_Static_assert(Q_MAX_ACTIONS == FM_PROJECTION_Q_ACTIONS_MAX, "the Q tile interface names the action limit");
/* The XP5 walkthrough reads Q tiles and action declarations from guest memory with these values
 * (emulator/viewer/xp5/walkthrough.py: Q_ACTION_KEY_BASE, MENU_RECORD_BYTES, ACTION_DECL_LABEL,
 * ACTION_DECL_VALUE); XP5 builds carry no DWARF to read them from. */
_Static_assert(Q_KEY_BASE == 0x1000, "walkthrough.py Q_ACTION_KEY_BASE");
_Static_assert(FM_MENU_RECORD_BYTES == 0x60, "walkthrough.py MENU_RECORD_BYTES");
_Static_assert(offsetof(struct FM_ActionDecl, label) == 0, "walkthrough.py ACTION_DECL_LABEL");
_Static_assert(offsetof(struct FM_ActionDecl, value) == 0x28, "walkthrough.py ACTION_DECL_VALUE");
_Static_assert(Q_MAX_BANKS == FM_PROJECTION_Q_BANKS, "the Q tile interface names the bank count");
_Static_assert(Q_TILES <= FM_PROJECTION_Q_TILES_MAX, "the Q tile interface bounds the tiles of a bank");

FM_ActionId FM_Projection_qActions[Q_MAX_ACTIONS];
unsigned int FM_Projection_qActionCount;
const unsigned int FM_Projection_qTileCount = Q_TILES;
#define q_actions FM_Projection_qActions
#define q_action_count FM_Projection_qActionCount
static uint16_t action_captions[Q_MAX_ACTIONS][LABEL_CHARS];
/* One caption per distinct option text: actions that offer the same options
 * share them, and the text IDs they publish. */
static uint16_t option_captions[Q_POOL_OPTIONS][LABEL_CHARS];
static unsigned int option_caption_count;

static struct fm_menu_node q_edit_item_shadow;
static struct fm_menu_row q_edit_item_rows[Q_STOCK_MAX + Q_MAX_ACTIONS + 1];
static _Alignas(16) uint32_t q_edit_item_records[Q_STOCK_MAX + Q_MAX_ACTIONS + 1][RECORD_WORDS];
static int q_edit_item_keys[Q_STOCK_MAX + Q_MAX_ACTIONS];
static unsigned int q_stock_count;

static struct fm_menu_shadow_choice q_choices[Q_MAX_ACTIONS];
/* The choice lists of all actions, one after another: each takes its options
 * and an end row. */
enum { Q_CHOICE_ROWS = Q_POOL_OPTIONS + Q_MAX_ACTIONS };
static struct fm_menu_row q_choice_rows[Q_CHOICE_ROWS];
static _Alignas(16) uint32_t q_choice_records[Q_CHOICE_ROWS][RECORD_WORDS];
static unsigned int q_choice_rows_used;

/* Assigned action per (bank, tile); 0 means the stock tile owns that slot. */
static FM_ActionId q_tiles[Q_MAX_BANKS][Q_TILES];

FM_ActionId FM_Projection_qTile(unsigned int bank, unsigned int tile)
{
    return bank < Q_MAX_BANKS && tile < Q_TILES ? q_tiles[bank][tile] : 0;
}

bool FM_Projection_qTileAssign(unsigned int bank, unsigned int tile, FM_ActionId action)
{
    if (bank >= Q_MAX_BANKS || tile >= Q_TILES)
        return false;
    q_tiles[bank][tile] = action;
    return true;
}
static unsigned int editing_tile;
static unsigned int q_ready;
static unsigned int q_none;         /* attached: the build has no action for a Q tile */
static unsigned int q_extensions_registered;

/* The bank of the quick menu stock shows: stock keeps one quick menu for
 * stills (0) and one for movies (1). */
static unsigned int current_bank(void)
{
    return ui_record_mode == MENU_PROJECTION_XP5_STOCK_RECORD_MODE_MOVIE ? 1u : 0u;
}

static FM_ActionId current_tile(unsigned int tile)
{
    return FM_Projection_qTile(current_bank(), tile);
}

static int copy_ascii(uint16_t *destination, const char *utf8)
{
    unsigned int i;
    for (i = 0; i < LABEL_CHARS - 1 && utf8[i]; ++i) {
        if ((unsigned char)utf8[i] >= 0x80)
            return -1;
        destination[i] = (unsigned char)utf8[i];
    }
    if (utf8[i])
        return -1;
    destination[i] = 0;
    return 0;
}

static int q_choice_current(unsigned int context)
{
    struct FM_Action action;
    int index;
    if (context >= q_action_count ||
        FM_Action_get(q_actions[context], &action) != FM_Result_DONE)
        return 0;
    index = FM_Action_optionIndex(q_actions[context], action.current);
    return index < 0 ? 0 : index;
}

static int q_choice_apply(unsigned int context, unsigned int value)
{
    struct FM_ActionOption option;
    if (context >= q_action_count)
        return 0;
    if (FM_Action_getOption(q_actions[context], (int)value, &option) != FM_Result_DONE)
        return 0;
    return FM_Action_apply(q_actions[context], option.key) == FM_Result_DONE;
}

static int action_slot(FM_ActionId id)
{
    for (unsigned int i = 0; i < q_action_count; ++i)
        if (q_actions[i] == id)
            return (int)i;
    return -1;
}

/* What a tile's own node says about its item: stock draws the tile's title, value and picture
 * from these, through the value rows and their records. */
struct tile_item {
    int kind, setting, rows_per_page, flags;
    struct fm_menu_row *children;
    unsigned char *records;
};

static struct tile_item tile_item(const struct fm_menu_node *node)
{
    return (struct tile_item){node->kind, node->setting, node->rows_per_page, node->flags,
                              node->children, node->records};
}

static void show_tile_item(struct fm_menu_node *node, const struct tile_item *item)
{
    node->kind = item->kind;
    node->setting = item->setting;
    node->rows_per_page = item->rows_per_page;
    node->flags = item->flags;
    node->children = item->children;
    node->records = item->records;
}

/* The stock row a FujiMod tile covers. Stock fills every tile when the quick menu opens and
 * leaves it alone until the next time, so a tile is given back by restoring what it held. */
static struct {
    uint32_t key, short_text, long_text;
    struct tile_item item;
} q_stock_tiles[Q_TILES];

/* Write the tiles the current bank assigns into the stock Q grid node, and
 * give the others back to stock. */
/* Put stock's item back on a tile a FujiMod action covers. */
static void give_tile_back(struct fm_menu_node *q_node, unsigned int tile)
{
    if (q_node->children[tile].key < Q_KEY_BASE)
        return;
    uint32_t *rec = (uint32_t *)(q_node->records + tile * FM_MENU_RECORD_BYTES);
    struct fm_menu_node *own = q_node->children[tile].child;
    q_node->children[tile].key = q_stock_tiles[tile].key;
    rec[SHORT_TEXT] = q_stock_tiles[tile].short_text;
    rec[LONG_TEXT] = q_stock_tiles[tile].long_text;
    if (own)
        show_tile_item(own, &q_stock_tiles[tile].item);
}

/* TEARDOWN: stock's tile nodes must not keep rows and records of this image. */
static void give_tiles_back(void)
{
    struct fm_menu_node *q_node = q_ready ? FM_MenuStock_lookup(Q_MENU_NODE) : 0;
    if (!q_node || !q_node->children || !q_node->records)
        return;
    for (unsigned int tile = 0; tile < Q_TILES; ++tile)
        give_tile_back(q_node, tile);
}

static void sync_q_menu_node(void)
{
    /* The hooks still answer draws after give_tiles_back: cover no tile again. */
    if (x70_lifetime_stopping())
        return;
    if (FM_Projection_qTilesSync)
        FM_Projection_qTilesSync();
    struct fm_menu_node *q_node = FM_MenuStock_lookup(Q_MENU_NODE);
    if (!q_node || !q_node->children || !q_node->records)
        return;
    for (unsigned int tile = 0; tile < Q_TILES && tile < (unsigned int)q_node->rows_per_page; ++tile) {
        FM_ActionId id = current_tile(tile);
        int slot = id ? action_slot(id) : -1;
        uint32_t *rec = (uint32_t *)(q_node->records + tile * FM_MENU_RECORD_BYTES);
        struct fm_menu_node *own = q_node->children[tile].child;
        bool covered = q_node->children[tile].key >= Q_KEY_BASE;
        if (slot < 0) {
            give_tile_back(q_node, tile);
            continue;
        }
        if (!covered) {
            q_stock_tiles[tile].key = q_node->children[tile].key;
            q_stock_tiles[tile].short_text = rec[SHORT_TEXT];
            q_stock_tiles[tile].long_text = rec[LONG_TEXT];
            if (own)
                q_stock_tiles[tile].item = tile_item(own);
        }
        q_node->children[tile].key = Q_KEY_BASE + (uint32_t)slot;
        if (own) {
            const struct tile_item item = tile_item(&q_choices[slot].node);
            show_tile_item(own, &item);
        }
        uint32_t title = *(const uint32_t *)q_choices[slot].node.records;
        rec[SHORT_TEXT] = title;
        rec[LONG_TEXT] = title;
    }
}

static void ensure_q_ready(void)
{
    if (!q_ready && !q_none)
        (void)FM_Projection_attachQTiles();
}

static struct fm_menu_node *q_enter(struct fm_menu_node *node, const struct fm_menu_node *active,
                                    const struct fm_menu_row *siblings)
{
    (void)siblings;
    ensure_q_ready();
    const struct fm_menu_node *edit_node = FM_MenuStock_lookup(Q_EDIT_NODE);
    const struct fm_menu_node *item_node = FM_MenuStock_lookup(Q_EDIT_ITEM_NODE);
    const struct fm_menu_node *q_node = FM_MenuStock_lookup(Q_MENU_NODE);
    if (q_ready && active == edit_node && node == item_node) {
        unsigned int row = FM_MenuStock_choiceCursorRow();
        if (row < Q_TILES)
            editing_tile = row;
        return &q_edit_item_shadow;
    }
    if (q_ready && active == q_node) {
        unsigned int tile = FM_MenuStock_choiceCursorRow();
        if (tile < Q_TILES) {
            int slot = action_slot(current_tile(tile));
            if (slot >= 0)
                return &q_choices[slot].node;
        }
    }
    return node;
}

static struct fm_menu_node *q_lookup(int index, const struct fm_menu_node *active)
{
    if (index == Q_MENU_NODE || index == Q_EDIT_ITEM_NODE)
        ensure_q_ready();
    if (!q_ready)
        return 0;
    if (index == Q_MENU_NODE) {
        sync_q_menu_node();
        return 0;
    }
    if (index == Q_EDIT_ITEM_NODE)
        return &q_edit_item_shadow;
    for (unsigned int i = 0; i < q_action_count; ++i)
        if (active == &q_choices[i].node && index == q_choices[i].node.index)
            return &q_choices[i].node;
    return 0;
}

static struct fm_menu_node *q_draw(int index, struct fm_menu_node *registered,
                                   const struct fm_menu_node *active)
{
    (void)active;
    if (index == Q_MENU_NODE) {
        ensure_q_ready();
        if (q_ready)
            sync_q_menu_node();
        return registered;
    }
    if (index == Q_EDIT_ITEM_NODE) {
        ensure_q_ready();
        if (q_ready)
            return &q_edit_item_shadow;
    }
    return registered;
}

static const struct fm_menu_node *q_list_info(int index, int setting)
{
    (void)setting;
    if (index == Q_EDIT_ITEM_NODE) {
        ensure_q_ready();
        if (q_ready)
            return &q_edit_item_shadow;
    }
    return 0;
}

static const struct FM_MenuStockExtension q_stock_extension = {
    .enter = q_enter,
    .lookup = q_lookup,
    .draw = q_draw,
    .list_info = q_list_info,
};

static const struct fm_menu_shadow_choice *q_choice_for(const struct fm_menu_node *active)
{
    ensure_q_ready();
    for (unsigned int i = 0; i < q_action_count; ++i)
        if (active == &q_choices[i].node)
            return &q_choices[i];
    if (q_ready && active == FM_MenuStock_lookup(Q_MENU_NODE)) {
        unsigned int tile = FM_MenuStock_choiceCursorRow();
        if (tile < Q_TILES) {
            int slot = action_slot(current_tile(tile));
            if (slot >= 0)
                return &q_choices[slot];
        }
    }
    return 0;
}

static bool q_suppress_commit(const struct fm_menu_node *active, unsigned int row)
{
    return q_ready && active == &q_edit_item_shadow && row >= q_stock_count;
}

static bool q_confirm(const struct fm_menu_node *active, unsigned int row)
{
    if (!q_ready || active != &q_edit_item_shadow)
        return false;
    unsigned int bank = current_bank();
    if (bank >= Q_MAX_BANKS || editing_tile >= Q_TILES)
        return false;
    if (row >= q_stock_count && row < q_stock_count + q_action_count) {
        q_tiles[bank][editing_tile] = q_actions[row - q_stock_count];
        /* Record the change before a pending load is applied over the table. */
        if (FM_Projection_qTilesChanged)
            FM_Projection_qTilesChanged();
        sync_q_menu_node();
        return true;
    }
    if (row < q_stock_count) {
        q_tiles[bank][editing_tile] = 0;
        if (FM_Projection_qTilesChanged)
            FM_Projection_qTilesChanged();
        sync_q_menu_node();
    }
    return false;
}

/* The item list of a tile holds rows stock does not know. */
static bool q_stores_on_confirm(const struct fm_menu_node *active)
{
    return q_ready && active == &q_edit_item_shadow;
}

static const struct FM_MenuStockChoiceExtension q_choice_extension = {
    .choice = q_choice_for,
    .suppress_commit = q_suppress_commit,
    .stores_on_confirm = q_stores_on_confirm,
    .restore = give_tiles_back,
    .confirm = q_confirm,
    .shadow_setting = true,
};

/* The stored caption equal to `text`, added when it is new; null when the
 * captions are full. */
static const uint16_t *option_caption(const uint16_t *text)
{
    for (unsigned int i = 0; i < option_caption_count; ++i) {
        unsigned int at = 0;
        while (option_captions[i][at] == text[at] && text[at])
            ++at;
        if (option_captions[i][at] == text[at])
            return option_captions[i];
    }
    if (option_caption_count == Q_POOL_OPTIONS)
        return 0;
    uint16_t *stored = option_captions[option_caption_count++];
    unsigned int at = 0;
    do stored[at] = text[at]; while (text[at++]);
    return stored;
}

static int build_choice(unsigned int slot, FM_ActionId id, const struct FM_Action *action,
                        const struct fm_menu_node *layout, struct fm_menu_node *q_menu)
{
    if (action->count < 1 || action->count > Q_MAX_OPTIONS ||
        (unsigned int)action->count + 1 > Q_CHOICE_ROWS - q_choice_rows_used)
        return -1;
    const uint16_t *opt_ptrs[Q_MAX_OPTIONS];
    uint32_t opt_ids[Q_MAX_OPTIONS], pictures[Q_MAX_OPTIONS];
    const unsigned int captions_before = option_caption_count;
    for (int i = 0; i < action->count; ++i) {
        struct FM_ActionOption opt;
        uint16_t text[LABEL_CHARS];
        if (FM_Action_getOption(id, i, &opt) != FM_Result_DONE || opt.caption.resource ||
            copy_ascii(text, opt.caption.utf8) || !(opt_ptrs[i] = option_caption(text))) {
            option_caption_count = captions_before;     /* nothing published points at them yet */
            return -1;
        }
        /* Stock draws a tile's picture by its own number only. */
        pictures[i] = opt.q_artwork.kind == FM_IconKind_ARTWORK &&
                      opt.q_artwork.value >> 24 == STOCK_PICTURE ? opt.q_artwork.value : 0;
    }
    unsigned int first_opt = FM_UilibText_publish(opt_ptrs, (size_t)action->count);
    if (!first_opt)
        return -1;
    for (int i = 0; i < action->count; ++i)
        opt_ids[i] = first_opt + (uint32_t)i;

    if (action->label.resource || copy_ascii(action_captions[slot], action->label.utf8))
        return -1;
    const uint16_t *title_ptr[1] = {action_captions[slot]};
    unsigned int title_id = FM_UilibText_publish(title_ptr, 1);
    if (!title_id)
        return -1;

    q_choices[slot].count = (unsigned int)action->count;
    q_choices[slot].context = slot;
    q_choices[slot].current = q_choice_current;
    q_choices[slot].apply = q_choice_apply;
    if (FM_MenuShadow_choice(&q_choices[slot], layout, q_menu,
                             FM_MenuStock_choiceSetting(slot), title_id, opt_ids,
                             q_choice_rows + q_choice_rows_used, q_choice_records + q_choice_rows_used) != 0)
        return -1;
    for (int i = 0; i < action->count; ++i)
        q_choice_records[q_choice_rows_used + (unsigned int)i][PICTURE] = pictures[i];
    q_choice_rows_used += (unsigned int)action->count + 1;
    return 0;
}

static int register_q_extensions(void)
{
    if (q_extensions_registered)
        return 0;
    if (!FM_MenuStock_extend(&q_stock_extension) ||
        !FM_MenuStock_extendChoices(&q_choice_extension))
        return -1;
    q_extensions_registered = 1;
    return 0;
}

int FM_Projection_attachQTiles(void)
{
    if (q_ready)
        return 0;
    if (register_q_extensions() != 0)
        return -1;
    const struct fm_menu_node *item_node = FM_MenuStock_lookup(Q_EDIT_ITEM_NODE);
    struct fm_menu_node *q_menu = FM_MenuStock_lookup(Q_MENU_NODE);
    const struct fm_menu_node *layout = FM_MenuStock_choiceLayout();
    if (!item_node || !q_menu || !layout || !item_node->records)
        return -1;

    q_action_count = 0;
    FM_ActionId id = FM_ACTION_NONE;
    while (q_action_count < Q_MAX_ACTIONS &&
           (id = FM_Action_nextAssignable(id, FM_ASSIGN_Q)) != FM_ACTION_NONE) {
        struct FM_Action action;
        if (FM_Action_get(id, &action) != FM_Result_DONE)
            continue;
        if (action.kind != FM_ActionKind_CHOICE &&
            action.kind != FM_ActionKind_TOGGLE &&
            action.kind != FM_ActionKind_RANGE)
            continue;
        if (build_choice(q_action_count, id, &action, layout, q_menu) != 0)
            continue;
        q_actions[q_action_count++] = id;
    }
    if (!q_action_count) {
        q_none = 1;
        return 0;
    }

    q_stock_count = (unsigned int)fm_menu_row_count(item_node);
    if (q_stock_count == 0 || q_stock_count > Q_STOCK_MAX)
        return -1;
    for (unsigned int i = 0; i < q_stock_count; ++i)
        q_edit_item_keys[i] = item_node->children[i].key;

    static struct fm_menu_row added[Q_MAX_ACTIONS];
    static uint32_t added_records[Q_MAX_ACTIONS][RECORD_WORDS];
    for (unsigned int i = 0; i < q_action_count; ++i) {
        int key = Q_KEY_BASE + (int)i;
        q_edit_item_keys[q_stock_count + i] = key;
        added[i] = (struct fm_menu_row){.key = key, .child = 0};
        fm_menu_copy_bytes(added_records[i], item_node->records, FM_MENU_RECORD_BYTES);
        uint32_t title = *(const uint32_t *)q_choices[i].node.records;
        added_records[i][SHORT_TEXT] = title;
        added_records[i][LONG_TEXT] = title;
    }

    if (!fm_menu_insert_rows(&q_edit_item_shadow, q_edit_item_rows,
                             (unsigned char *)q_edit_item_records,
                             q_stock_count + q_action_count + 1, item_node,
                             q_edit_item_keys, q_stock_count, q_stock_count,
                             added, added_records, q_action_count))
        return -1;

    q_ready = 1;
    sync_q_menu_node();
    return 0;
}

static void init_q_tiles(void)
{
    (void)FM_Projection_attachQTiles();
}
FM_ON(FM_BootBackground, init_q_tiles);

#endif /* MENU_PROJECTION_XP5_Q_MENU_NODE */
