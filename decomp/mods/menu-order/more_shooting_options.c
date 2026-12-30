/* Selected X-E2 stock leaf choices relocated into one six-row card. Original
 * native tables remain untouched; native input-copy completion belongs to
 * each child's explicit WRAPPED_STOCK transaction, not a manual save. */
#include "api.h"
#include "x70_menu.h"
#include "x70_menu_walkthrough.h"
#include "x70_action_resources.h"
#include "more_shooting_options.generated.h"

#if FM_MENU_ORDER_MORE_SHOOTING_PAGE
#if !FM_MORE_SHOOTING_SUPPORTED
#error "MORE SHOOTING OPTIONS is not qualified for this selected firmware"
#endif
#if FM_MENU_ORDER_AE_AF_PAGE
#error "MORE SHOOTING OPTIONS and AE/AF & SCENE use the same shooting slots"
#endif

extern struct x70_menu_node ui_shooting_menu_node;

#define AVAILABLE 0
#define LOCKED 2
#define HIDDEN 3
#define END_KEY X70_MENU_CHILD_END_KEY
#define MAX_VALUES 3 /* Checked flat native popup maximum. */

struct FM_MoreStockRow {
    unsigned int setting, key;
    const struct x70_menu_node *popup;
};
enum { FM_MORE_ROWS = 6 };
static const struct FM_MoreStockRow FM_More_rows[FM_MORE_ROWS] = {
    {FM_MORE_LONG_NR_SETTING, FM_MORE_LONG_NR_KEY, (const struct x70_menu_node *)FM_MORE_LONG_NR_POPUP},
    {FM_MORE_AE_LOCK_SETTING, FM_MORE_AE_LOCK_KEY, (const struct x70_menu_node *)FM_MORE_AE_LOCK_POPUP},
    {FM_MORE_AF_LOCK_SETTING, FM_MORE_AF_LOCK_KEY, (const struct x70_menu_node *)FM_MORE_AF_LOCK_POPUP},
    {FM_MORE_LMO_SETTING, FM_MORE_LMO_KEY, (const struct x70_menu_node *)FM_MORE_LMO_POPUP},
    {FM_MORE_WITHOUT_LENS_SETTING, FM_MORE_WITHOUT_LENS_KEY, (const struct x70_menu_node *)FM_MORE_WITHOUT_LENS_POPUP},
    {FM_MORE_APERTURE_SETTING, FM_MORE_APERTURE_KEY, (const struct x70_menu_node *)FM_MORE_APERTURE_POPUP},
};

/* lib/resources settings_hooks.S: stock ui_setting_availability past the
 * mod-row gate. These rows' keys now name this file's items in that gate. */
extern int x70_settings_availability_stock(unsigned int id, unsigned int key);

/* Ask the original shooting-row policy past the replacement gate, preserving
 * function locks and lens-dependent status as well as the setting policy. */
static int FM_More_stock_status(unsigned int row)
{
    return x70_settings_availability_stock((unsigned int)READ(ui_shooting_menu_node.id_8), FM_More_rows[row].key);
}

/* The stock popup's rows, in stock order, without the ones stock hides. */
static unsigned int FM_More_stock_rows(unsigned int row, unsigned int *out)
{
    const struct x70_menu_child *child = FM_More_rows[row].popup->children_18;
    unsigned int count = 0, i;
    for (i = 0; i < MAX_VALUES && child[i].key != END_KEY; ++i)
        if (ui_setting_availability(FM_More_rows[row].setting, (unsigned int)child[i].key) != HIDDEN)
            out[count++] = i;
    return count;
}

static unsigned int FM_More_stock_row_index(const struct x70_menu_item *item, unsigned int index)
{
    unsigned int found[MAX_VALUES], count = FM_More_stock_rows(item->context, found);
    return index < count ? found[index] : MAX_VALUES;
}

static unsigned int FM_More_stock_key(const struct x70_menu_item *item, unsigned int row)
{
    return (unsigned int)FM_More_rows[item->context].popup->children_18[row].key;
}

static unsigned int FM_More_choice_count(const struct x70_menu_item *item)
{
    unsigned int found[MAX_VALUES];
    return FM_More_stock_rows(item->context, found);
}

/* Checked native flat popup records: word 0 is the short value, word 1
 * the popup caption. Preserve the target's own resources. */
#define SHORT_FORM 0
#define CAPTION 1
static unsigned int FM_More_stock_resource(const struct x70_menu_item *item, unsigned int row, unsigned int word)
{
    return row < MAX_VALUES ? (unsigned int)FM_More_rows[item->context].popup->records_1c[row].word[word] : 0;
}
static unsigned int FM_More_name_resource(const struct x70_menu_item *item, unsigned int row)
{ return FM_More_stock_resource(item, row, CAPTION); }
static unsigned int FM_More_choice_resource(const struct x70_menu_item *item, unsigned int index)
{ return FM_More_name_resource(item, FM_More_stock_row_index(item, index)); }

static const char *FM_More_choice_label(const struct x70_menu_item *item, unsigned int index)
{
    unsigned int row = FM_More_stock_row_index(item, index), resource = row < MAX_VALUES ? FM_More_name_resource(item, row) : 0;
    const char *text = resource ? x70_action_resource_caption(resource, 1) : 0;
    return text && text[0] ? text : "-";
}

/* Copy each live native short caption into stable per-row storage. The
 * shared menu text resource fits and colors the card value column. */
static const char *FM_More_row_value(const struct x70_menu_item *item)
{
    static char values[FM_MORE_ROWS][48];
    const struct x70_menu_child *child = FM_More_rows[item->context].popup->children_18;
    unsigned int current = ui_setting_current_value(FM_More_rows[item->context].setting), row, n, length = 0;
    const char *text;
    /* Search all native keys, including hidden choices holding a current value. */
    for (row = 0; row < MAX_VALUES && child[row].key != END_KEY && (unsigned int)child[row].key != current; ++row) ;
    if (row == MAX_VALUES || child[row].key == END_KEY) return "";
    text = x70_action_resource_caption(FM_More_stock_resource(item, row, SHORT_FORM), 1);
    if (!text || !text[0]) text = x70_action_resource_caption(FM_More_name_resource(item, row), 1);
    /* The caption buffer is shared; each row keeps its own copy for the draw pass. */
    if (text) {
        while (text[length] && length + 1 < sizeof values[0]) ++length;
        while (length && ((unsigned char)text[length] & 0xc0u) == 0x80u) --length;
        for (n = 0; n < length; ++n) values[item->context][n] = text[n];
    }
    values[item->context][length] = 0;
    return values[item->context];
}

static int FM_More_choice_current(const struct x70_menu_item *item)
{
    unsigned int found[MAX_VALUES], count = FM_More_stock_rows(item->context, found), i;
    unsigned int current = ui_setting_current_value(FM_More_rows[item->context].setting);
    for (i = 0; i < count; ++i)
        if (FM_More_stock_key(item, found[i]) == current) return (int)i;
    return -1;
}

static int FM_More_choice_allowed(const struct x70_menu_item *item, unsigned int index)
{
    unsigned int row = FM_More_stock_row_index(item, index);
    return row < MAX_VALUES && ui_setting_availability(FM_More_rows[item->context].setting, FM_More_stock_key(item, row)) < LOCKED;
}

static void FM_More_choice_apply(const struct x70_menu_item *item, unsigned int index)
{
    unsigned int row = FM_More_stock_row_index(item, index);
    if (row < MAX_VALUES && FM_More_stock_status(item->context) == AVAILABLE &&
        ui_setting_availability(FM_More_rows[item->context].setting, FM_More_stock_key(item, row)) == AVAILABLE)
        ui_apply_setting(FM_More_rows[item->context].setting, FM_More_stock_key(item, row));
}

static const struct x70_menu_choices FM_More_stock_choices = {
    .count = FM_More_choice_count, .label = FM_More_choice_label, .current = FM_More_choice_current,
    .apply = FM_More_choice_apply, .allowed = FM_More_choice_allowed,
};

static int FM_More_row_visible(const struct x70_menu_item *item)
{ return FM_More_stock_status(item->context) != HIDDEN; }
static int FM_More_row_disabled(const struct x70_menu_item *item)
{ return FM_More_stock_status(item->context) == LOCKED; }

static int FM_More_header_status(void)
{
    unsigned int row;
    int status = HIDDEN;
    if (!x70_menu_in_shooting_menu()) return FM_More_stock_status(0);
    for (row = 0; row < FM_MORE_ROWS; ++row) {
        int next = FM_More_stock_status(row);
        if (next == AVAILABLE) return AVAILABLE;
        if (next == LOCKED) status = LOCKED;
    }
    return status;
}

static int FM_More_header_visible(const struct x70_menu_item *item)
{
    (void)item;
    return FM_More_header_status() != HIDDEN;
}

static int FM_More_header_disabled(const struct x70_menu_item *item)
{
    (void)item;
    return FM_More_header_status() == LOCKED;
}

static const struct x70_menu_page FM_More_page = {.title = "MORE SHOOTING OPTIONS"};
X70_MENU_ITEM(FM_More_item, PAGE) = {
    .parent = &ui_shooting_menu_node, .key = FM_MORE_LONG_NR_KEY, .replace_stock = 1,
    .label = "MORE SHOOTING OPTIONS", .page = &FM_More_page,
    .icon_resource = MORE_SHOOTING_ICON,
    .visible = FM_More_header_visible, .disabled = FM_More_header_disabled,
};
#define FM_MORE_CHILD(name, ordinal, macro, caption) \
X70_MENU_ITEM(name, VALUE) = { \
    .parent_item = &FM_More_item, .key = (ordinal) + 1, .context = ordinal, \
    .label = caption, .icon_resource = FM_MORE_##macro##_CAPTION, \
    .dynamic_choices = &FM_More_stock_choices, .choice_capacity = FM_MORE_##macro##_CHOICE_COUNT, \
    .choice_resource_fn = FM_More_choice_resource, .value_text = FM_More_row_value, \
    .visible = FM_More_row_visible, .disabled = FM_More_row_disabled, \
    .native_transaction = {.owner = X70_MOD_SETTING_WRAPPED_STOCK, \
                           .setting = {FM_MORE_##macro##_SETTING}}, \
}; \
X70_MENU_CHOICE_KEYS(name, FM_MORE_##macro##_CHOICE_KEYS)
FM_MORE_CHILD(FM_More_long_nr, 0, LONG_NR, "LONG EXPOSURE NR");
FM_MORE_CHILD(FM_More_ae_lock, 1, AE_LOCK, "AE/AF-LOCK MODE");
FM_MORE_CHILD(FM_More_af_lock, 2, AF_LOCK, "AF-L BUTTON FUNCTION");
FM_MORE_CHILD(FM_More_lmo, 3, LMO, "LENS MODULATION OPTIMIZER");
FM_MORE_CHILD(FM_More_without_lens, 4, WITHOUT_LENS, "SHOOT WITHOUT LENS");
FM_MORE_CHILD(FM_More_aperture, 5, APERTURE, "APERTURE SETTING");

/* Only shooting-list presentation moves. Other native consumers retain their
 * original stock nodes and original availability identities. A slot keeps
 * the stock row's icon: its caption resource carries the row's glyph. */
static int FM_More_slot_visible(const struct x70_menu_item *item)
{ return !x70_menu_in_shooting_menu() && FM_More_stock_status(item->context) != HIDDEN; }
#define FM_MORE_SLOT(name, ordinal, macro, caption) \
X70_MENU_ITEM(name, VALUE) = { \
    .parent = &ui_shooting_menu_node, .key = FM_MORE_##macro##_KEY, \
    .replace_stock = 1, .context = ordinal, .label = caption, \
    .icon_resource = FM_MORE_##macro##_CAPTION, \
    .visible = FM_More_slot_visible, .disabled = FM_More_row_disabled, \
}; \
X70_MENU_HIDDEN_ROW(name)
FM_MORE_SLOT(FM_More_ae_lock_slot, 1, AE_LOCK, "AE/AF-LOCK MODE");
FM_MORE_SLOT(FM_More_af_lock_slot, 2, AF_LOCK, "AF-LOCK MODE");
FM_MORE_SLOT(FM_More_lmo_slot, 3, LMO, "LENS MODULATION OPTIMIZER");
FM_MORE_SLOT(FM_More_without_lens_slot, 4, WITHOUT_LENS, "SHOOT WITHOUT LENS");
FM_MORE_SLOT(FM_More_aperture_slot, 5, APERTURE, "APERTURE SETTING");
#endif
