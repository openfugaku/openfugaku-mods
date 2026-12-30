/* AE/AF & SCENE: one SHOOTING MENU row in AE/AF-LOCK MODE's place, opening a
 * card page with three stock settings:
 *
 *   1 AE/AF-LOCK MODE    (UI_SETP_AELOCK_TYPE: ON WHEN PRESSING / ON/OFF SWITCH)
 *   2 AE/AF-LOCK BUTTON  (UI_SETP_AEAF_LOCK: AE LOCK ONLY / AF LOCK ONLY / AE/AF LOCK;
 *                         AF-LOCK MODE, without AE LOCK ONLY, on bodies with an
 *                         AF-L button: X-E2S, X-T10)
 *   3 SCENE POSITION     (UI_SETP_REC_MODE_SP1: selectable with the AUTO lever,
 *                         greyed in P/S/A/M, where stock's row only shows the
 *                         exposure mode's name, e.g. PROGRAM AE)
 *
 * Each row has the body's own stock name (generate.py's _LABEL).
 *
 * Only the rows move. A stock popup node cannot be a card page's child: stock
 * draws a child node with its own menu index as a page, and the stock nodes
 * also stay the SHOOTING MENU's (Q, Fn). So each page row is a choice whose
 * values are read live from the stock row's own popup table (keys, caption
 * resources, availability) and whose OK is stock's ui_apply_setting(setting,
 * key), the call the stock popup ends in: the camera's own logic, the profile
 * write and its persistence are stock's. Each row's availability is stock's
 * answer for its SHOOTING MENU row. The stock rows keep their nodes; only
 * their SHOOTING MENU slots are taken (replace_stock), and only while
 * SHOOTING MENU's list is drawn.
 *
 * The page is also declared to the menu tree (lib/menu-tree): its three rows
 * are VALUE rows of this file's own actions, declared here as ae_af_scene and
 * attached where the stock AE/AF-LOCK MODE row is. The record and the actions
 * call the same code (row_choice_* and row_value), so the tree's rows have the
 * hand-written rows' labels, values and statuses without being links to the
 * stock rows: stock's availability for those rows is not the page's (a link
 * comes back disabled), and stock's menus cannot draw a link. The hand-written
 * records stay for stock's own menu style, and the tree lists the declared
 * page where the record is (RECORD(ae_af_lock_item)). Each record carries the
 * node it stands for in .tree_node and nothing of the row in .context: a tool
 * finds a declared row by its record and the row's place 0, so the row is in
 * the record's own functions (ROW_CHOICES, ROW_VISIBLE). */
#include "api.h"
#include "x70_menu.h"
#include "x70_menu_walkthrough.h"
#include "x70_action_resources.h"
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "fm_menu_declarations.h"
#include "ae_af_lock_setting.generated.h"
#include "ui/record/ui_input_settings.h"

/* FM_MENU_ORDER_AE_AF_PAGE 0 (the X-E2): no page; the three stock rows keep
 * their SHOOTING MENU slots in the X100VI order of order.c. */
#if FM_MENU_ORDER_AE_AF_PAGE

extern struct x70_menu_node ui_shooting_menu_node;

#define AVAILABLE 0
#define LOCKED 2
#define HIDDEN 3
#define END_KEY X70_MENU_CHILD_END_KEY
#define MAX_VALUES 16   /* generate.py MAX_VALUES */
#define PROGRAM_AE_MODE 33 /* ui_enum_names.c: MODE_RECORD_PROGRAM */

/* Copy as much of `text` as fits, ending on a whole character. */
static void copy_text(char *out, unsigned int size, const char *text)
{
    unsigned int length = 0, index;
    if (!text) {
        out[0] = 0;
        return;
    }
    while (text[length] && length + 1 < size) ++length;
    if (text[length])
        while (length && ((unsigned char)text[length] & 0xc0u) == 0x80u) --length;
    for (index = 0; index < length; ++index) out[index] = text[index];
    out[length] = 0;
}

struct stock_row {
    unsigned int setting, key;
    const struct x70_menu_node *popup;
};
enum { MODE_ROW, BUTTON_ROW,
#if FM_MENU_ORDER_SCENE_POSITION_PRESENT
       SCENE_ROW,
#endif
       ROWS };
static const struct stock_row rows[ROWS] = {
    {AE_AF_LOCK_MODE_SETTING, AE_AF_LOCK_MODE_KEY, (const struct x70_menu_node *)AE_AF_LOCK_MODE_POPUP},
    {AE_AF_LOCK_BUTTON_SETTING, AE_AF_LOCK_BUTTON_KEY, (const struct x70_menu_node *)AE_AF_LOCK_BUTTON_POPUP},
#if FM_MENU_ORDER_SCENE_POSITION_PRESENT
    {SCENE_POSITION_SETTING, SCENE_POSITION_KEY, (const struct x70_menu_node *)SCENE_POSITION_POPUP},
#endif
};

/* lib/resources settings_hooks.S: stock ui_setting_availability past the
 * mod-row gate. These rows' keys now name this file's items in that gate. */
extern int x70_settings_availability_stock(unsigned int id, unsigned int key);

/* Stock's own answer for the stock SHOOTING MENU row (setting 5, row key),
 * with its function-lock tail: SCENE POSITION is greyed (2) outside AUTO,
 * though its setting alone ((setting, 5)) answers available there. */
static int stock_status(unsigned int row)
{
    return x70_settings_availability_stock((unsigned int)READ(ui_shooting_menu_node.id_8), rows[row].key);
}

/* The stock popup's rows, in stock order, without the ones stock hides. */
static unsigned int stock_rows(unsigned int row, unsigned int *out)
{
    const struct x70_menu_child *child = rows[row].popup->children_18;
    unsigned int count = 0, i;
    for (i = 0; i < MAX_VALUES && child[i].key != END_KEY; ++i)
        if (ui_setting_availability(rows[row].setting, (unsigned int)child[i].key) != HIDDEN)
            out[count++] = i;
    return count;
}

static unsigned int stock_row_index(unsigned int row, unsigned int index)
{
    unsigned int found[MAX_VALUES], count = stock_rows(row, found);
    return index < count ? found[index] : MAX_VALUES;
}

static unsigned int stock_key(unsigned int row, unsigned int popup_row)
{
    return (unsigned int)rows[row].popup->children_18[popup_row].key;
}

/* A stock popup record: word 0 is the value's short form, which stock's
 * SHOOTING MENU row shows ("P", "AE-L", a scene's pictogram); word 1 its
 * popup caption ("AE&AF ON WHEN PRESSING", a scene's pictogram again); a
 * scene also has word 2, pictogram and name ("PORTRAIT"), and word 3 its
 * description. */
#define SHORT_FORM 0
#define CAPTION 1
#define NAMED 2
static unsigned int stock_resource(unsigned int row, unsigned int popup_row, unsigned int word)
{
    return popup_row < MAX_VALUES ? (unsigned int)rows[row].popup->records_1c[popup_row].word[word] : 0;
}

/* A value's full name: word 2 where stock has one (a scene), else word 1. */
static unsigned int name_resource(unsigned int row, unsigned int popup_row)
{
    unsigned int named = stock_resource(row, popup_row, NAMED);
    return named && named < 0x10000 ? named : stock_resource(row, popup_row, CAPTION);
}

/* The popup's rows: the stock caption (word 1). A scene's caption is only
 * its pictogram and its word 2 is a centred pictogram-and-name caption cut
 * off by the popup's edge, so scenes list their names as plain text
 * (row_choice_label; zero here selects it). */
static unsigned int row_choice_resource(unsigned int row, unsigned int index)
{
    unsigned int popup_row = stock_row_index(row, index), named = stock_resource(row, popup_row, NAMED);
    return named && named < 0x10000 ? 0 : stock_resource(row, popup_row, CAPTION);
}

static const char *row_choice_label(unsigned int row, unsigned int index)
{
    unsigned int popup_row = stock_row_index(row, index);
    unsigned int resource = popup_row < MAX_VALUES ? name_resource(row, popup_row) : 0;
    const char *text = resource ? x70_action_resource_caption(resource, 1) : 0;
    return text && text[0] ? text : "-";
}

static unsigned int row_choice_count(unsigned int row)
{
    unsigned int found[MAX_VALUES];
    return stock_rows(row, found);
}

static int row_choice_current(unsigned int row)
{
    unsigned int found[MAX_VALUES], count = stock_rows(row, found), i;
    unsigned int current = ui_setting_current_value(rows[row].setting);
    for (i = 0; i < count; ++i)
        if (stock_key(row, found[i]) == current) return (int)i;
    return -1;
}

static int row_choice_allowed(unsigned int row, unsigned int index)
{
    unsigned int popup_row = stock_row_index(row, index);
    return popup_row < MAX_VALUES &&
        ui_setting_availability(rows[row].setting, stock_key(row, popup_row)) < LOCKED;
}

/* The stock write both interfaces end in: the camera's own apply for the
 * setting, only while the page row is available. */
static void row_apply_key(unsigned int row, unsigned int key)
{
    if (stock_status(row) == AVAILABLE) ui_apply_setting(rows[row].setting, key);
}

static void row_choice_apply(unsigned int row, unsigned int index)
{
    unsigned int popup_row = stock_row_index(row, index);
    if (popup_row < MAX_VALUES) row_apply_key(row, stock_key(row, popup_row));
}

/* A tree row's action writes the same way: its option's key is the stock
 * popup's key, and a key the row does not list now is refused. */
static enum FM_Result row_choice_write(unsigned int row, int value)
{
    unsigned int found[MAX_VALUES], count = stock_rows(row, found), i;
    if (stock_status(row) != AVAILABLE) return FM_Result_REJECTED;
    for (i = 0; i < count; ++i)
        if ((int)stock_key(row, found[i]) == value) {
            row_apply_key(row, (unsigned int)value);
            return FM_Result_DONE;
        }
    return FM_Result_REJECTED;
}

/* An option as the hand-written row's choice shows it: the stock caption
 * resource (or, where the caption is only a pictogram, the name text) and
 * its artwork. Both interfaces read this, the popup through
 * row_choice_resource/row_choice_label and the tree through the action. */
static void row_choice_option(unsigned int row, unsigned int index, struct FM_ActionOption *out)
{
    unsigned int popup_row = stock_row_index(row, index), resource, artwork;
    const char *text;
    if (popup_row >= MAX_VALUES) return;
    out->key = stock_key(row, popup_row);
    out->allowed = row_choice_allowed(row, index);
    resource = row_choice_resource(row, index);
    out->caption.resource = resource;
    text = resource ? x70_action_resource_caption(resource, 1) : row_choice_label(row, index);
    copy_text(out->caption.utf8, sizeof out->caption.utf8, text);
    if (resource && (artwork = x70_action_resource_artwork(resource))) {
        out->artwork.kind = FM_IconKind_ARTWORK;
        out->artwork.value = artwork;
    }
}

/* The page row's value: the stock short form as mod text, so lib/menu
 * right-aligns it in the card's value column, left of the submenu arrow,
 * in the theme's value color. (A stock resource as a card value is drawn
 * by stock at its SHOOTING MENU list position, past the card's value
 * plate: lib/menu cards.c places only mod text and bitmaps.) Where the
 * short form is only a pictogram (SCENE POSITION), the value is the
 * scene's name without it: stock pictograms keep their own colors (SR+ is
 * yellow, illegible on a light value plate), text takes the theme's. A
 * name wider than the column is narrowed into it by lib/menu. */
static const char *row_value(unsigned int row)
{
    static char values[ROWS][48];
    const struct x70_menu_child *child = rows[row].popup->children_18;
    unsigned int current = ui_setting_current_value(rows[row].setting), popup_row, n;
    const char *text;
    /* Every popup row, also ones stock hides while the row is greyed (AE/AF-LOCK
     * BUTTON in AUTO): a greyed row still shows its current value, dimmed. */
    for (popup_row = 0; popup_row < MAX_VALUES && child[popup_row].key != END_KEY &&
         (unsigned int)child[popup_row].key != current; ++popup_row) ;
    if (popup_row == MAX_VALUES || child[popup_row].key == END_KEY) return "";
    text = x70_action_resource_caption(stock_resource(row, popup_row, SHORT_FORM), 1);
    if (!text || !text[0]) text = x70_action_resource_caption(name_resource(row, popup_row), 1);
    /* The caption buffer is shared; each row keeps its own copy for the draw pass. */
    for (n = 0; text && text[n] && n + 1 < sizeof values[0]; ++n) values[row][n] = text[n];
    values[row][n] = 0;
    return values[row];
}

/* The hand-written records' choices, one set per page row. A record that
 * names the node it stands for (tree_node) is found by a tool through that
 * record and its place 0, so the row is in these functions and the record's
 * context stays free. */
#define ROW_CHOICES(row) \
    static unsigned int choice_count_##row(const struct x70_menu_item *item) \
    { (void)item; return row_choice_count(row); } \
    static const char *choice_label_##row(const struct x70_menu_item *item, unsigned int index) \
    { (void)item; return row_choice_label(row, index); } \
    static unsigned int choice_resource_##row(const struct x70_menu_item *item, unsigned int index) \
    { (void)item; return row_choice_resource(row, index); } \
    static int choice_current_##row(const struct x70_menu_item *item) \
    { (void)item; return row_choice_current(row); } \
    static int choice_allowed_##row(const struct x70_menu_item *item, unsigned int index) \
    { (void)item; return row_choice_allowed(row, index); } \
    static void choice_apply_##row(const struct x70_menu_item *item, unsigned int index) \
    { (void)item; row_choice_apply(row, index); } \
    static const struct x70_menu_choices stock_choices_##row = { \
        .count = choice_count_##row, .label = choice_label_##row, \
        .current = choice_current_##row, .apply = choice_apply_##row, \
        .allowed = choice_allowed_##row }
ROW_CHOICES(0);
ROW_CHOICES(1);
#if FM_MENU_ORDER_SCENE_POSITION_PRESENT
ROW_CHOICES(2);
#endif

/* Each row's value as a mod text resource (lib/menu cards.c draws it in the
 * value column), in stock's disabled palette while the row is greyed, and as
 * the tree's own short text for the same value. */
static const char *tree_row_value(unsigned int row)
{
#if FM_MENU_ORDER_SCENE_POSITION_PRESENT
    if (row == SCENE_ROW && ui_input_settings.record_mode == PROGRAM_AE_MODE)
        return "PROGRAM AE";
#endif
    return row_value(row);
}

#define ROW_VALUE(row) \
    static const char *row_text_##row(const struct x70_text_resource *resource) \
    { (void)resource; return row_value(row); } \
    void MenuOrder_aeAfRowText_##row(struct FM_Text *out) \
    { copy_text(out->utf8, sizeof out->utf8, tree_row_value(row)); } \
    static int row_dimmed_##row(const struct x70_text_resource *resource) \
    { (void)resource; return stock_status(row) != AVAILABLE; } \
    X70_TEXT_RESOURCE(ae_af_lock_value_##row) = { \
        .magic = X70_TEXT_RESOURCE_MAGIC, .text_fn = row_text_##row, .dimmed = row_dimmed_##row }
ROW_VALUE(0);
ROW_VALUE(1);
#if FM_MENU_ORDER_SCENE_POSITION_PRESENT
ROW_VALUE(2);
#endif

static int row_shown(unsigned int row) { return stock_status(row) != HIDDEN; }
static int row_greyed(unsigned int row) { return stock_status(row) == LOCKED; }

/* A node's status in the tree from the two answers stock's cursor reads. */
static enum FM_MenuStatus tree_status(int shown, int greyed)
{
    return !shown ? FM_MenuStatus_HIDDEN :
        greyed ? FM_MenuStatus_DISABLED : FM_MenuStatus_ENABLED;
}

/* Outside AUTO, stock names the current exposure mode on this disabled
 * row. Give the Focalized menu that label without changing the stock item. */
#if FM_MENU_ORDER_SCENE_POSITION_PRESENT
void MenuOrder_sceneArrangementLabel(struct FM_Text *out)
{
    if (row_greyed(SCENE_ROW)) {
        copy_text(out->utf8, sizeof out->utf8, tree_row_value(SCENE_ROW));
    }
}
#endif

/* Focalized UI's name for the lock button row; empty keeps the stock name. */
void MenuOrder_lockButtonArrangementLabel(struct FM_Text *out)
{
    copy_text(out->utf8, sizeof out->utf8, AE_AF_LOCK_BUTTON_FOCALIZED_LABEL);
}

#define ROW_STATUS(row) \
    enum FM_MenuStatus MenuOrder_aeAfRowStatus_##row(void) { return tree_status(row_shown(row), row_greyed(row)); }
ROW_STATUS(0);
ROW_STATUS(1);
#if FM_MENU_ORDER_SCENE_POSITION_PRESENT
ROW_STATUS(2);
#endif

/* Each record's own row status, for stock's menu style: the row is in these
 * functions too, so the records name their node and nothing else. */
#define ROW_VISIBLE(row) \
    static int row_visible_##row(const struct x70_menu_item *item) \
    { (void)item; return row_shown(row); } \
    static int row_disabled_##row(const struct x70_menu_item *item) \
    { (void)item; return row_greyed(row); }
ROW_VISIBLE(0);
ROW_VISIBLE(1);
#if FM_MENU_ORDER_SCENE_POSITION_PRESENT
ROW_VISIBLE(2);
#endif

/* The SHOOTING MENU row is shown where stock would show any of the three,
 * disabled where none is available. Outside SHOOTING MENU's list (a Q tile
 * on this key) it answers as stock AE/AF-LOCK MODE. */
static int header_status(void)
{
    unsigned int row;
    int status = HIDDEN;
    for (row = 0; row < ROWS; ++row) {
        int next = stock_status(row);
        if (next == AVAILABLE) return AVAILABLE;
        if (next == LOCKED) status = LOCKED;
    }
    return status;
}

static int header_visible(const struct x70_menu_item *item)
{
    (void)item;
    return (x70_menu_in_shooting_menu() ? header_status() : stock_status(MODE_ROW)) != HIDDEN;
}

static int header_disabled(const struct x70_menu_item *item)
{
    (void)item;
    return (x70_menu_in_shooting_menu() ? header_status() : stock_status(MODE_ROW)) == LOCKED;
}

enum FM_MenuStatus MenuOrder_aeAfPageStatus(void)
{
    int status = header_status();
    return tree_status(status != HIDDEN, status == LOCKED);
}

/* The tree's rows: each is a value of this file's action over its stock
 * setting, with the hand-written record's row (RECORD) standing for it in
 * stock's own menus. */
#define ROW_FUNCTIONS(row, name) \
    static int name##_read(uint32_t item) \
    { (void)item; return (int)ui_setting_current_value(rows[row].setting); } \
    static enum FM_Result name##_write(uint32_t item, int value) \
    { (void)item; return row_choice_write(row, value); } \
    static int name##_count(uint32_t item) { (void)item; return (int)row_choice_count(row); } \
    static void name##_option(uint32_t item, int index, struct FM_ActionOption *out) \
    { (void)item; row_choice_option(row, (unsigned int)index, out); } \
    static int name##_enabled(uint32_t item) \
    { (void)item; return row_shown(row) && !row_greyed(row); }
ROW_FUNCTIONS(0, ae_af_lock_mode)
ROW_FUNCTIONS(1, ae_af_lock_button)
#if FM_MENU_ORDER_SCENE_POSITION_PRESENT
ROW_FUNCTIONS(2, scene_position)
#endif

FM_ACTION(ae_af_lock_mode, .label = AE_AF_LOCK_MODE_LABEL, .read = ae_af_lock_mode_read,
          .write = ae_af_lock_mode_write, .count = ae_af_lock_mode_count,
          .option = ae_af_lock_mode_option, .option_limit = MAX_VALUES,
          .enabled = ae_af_lock_mode_enabled);
FM_ACTION(ae_af_lock_button, .label = AE_AF_LOCK_BUTTON_LABEL, .read = ae_af_lock_button_read,
          .write = ae_af_lock_button_write, .count = ae_af_lock_button_count,
          .option = ae_af_lock_button_option, .option_limit = MAX_VALUES,
          .enabled = ae_af_lock_button_enabled);
#if FM_MENU_ORDER_SCENE_POSITION_PRESENT
FM_ACTION(scene_position, .label = SCENE_POSITION_LABEL, .read = scene_position_read,
          .write = scene_position_write, .count = scene_position_count,
          .option = scene_position_option, .option_limit = MAX_VALUES,
          .enabled = scene_position_enabled);
#endif

/* Each row keeps its stock caption's glyph, as its record does in stock's
 * menus: the SHOOTING MENU places the SCENE POSITION row (named for the
 * exposure mode outside AUTO) among rows that all draw one. */
#define ROW_ICON(row, caption) \
    void MenuOrder_aeAfRowIcon_##row(struct FM_Icon *out) \
    { *out = (struct FM_Icon){FM_IconKind_ARTWORK, caption}; }
ROW_ICON(0, AE_AF_LOCK_MODE_CAPTION)
ROW_ICON(1, AE_AF_LOCK_BUTTON_CAPTION)
#if FM_MENU_ORDER_SCENE_POSITION_PRESENT
ROW_ICON(2, SCENE_POSITION_CAPTION)
#endif

FM_MENU(ae_af_scene,
    PAGE("AE/AF & SCENE", STATUS(MenuOrder_aeAfPageStatus),
        VALUE(ae_af_lock_mode, STATUS(MenuOrder_aeAfRowStatus_0), TEXT(MenuOrder_aeAfRowText_0),
              ICON(MenuOrder_aeAfRowIcon_0), RECORD(ae_af_lock_mode_item)),
        VALUE(ae_af_lock_button, STATUS(MenuOrder_aeAfRowStatus_1), TEXT(MenuOrder_aeAfRowText_1),
              ICON(MenuOrder_aeAfRowIcon_1), RECORD(ae_af_lock_button_item))
#if FM_MENU_ORDER_SCENE_POSITION_PRESENT
        ,
        VALUE(scene_position, STATUS(MenuOrder_aeAfRowStatus_2), TEXT(MenuOrder_aeAfRowText_2),
              ICON(MenuOrder_aeAfRowIcon_2), RECORD(scene_position_item))
#endif
        ));
/* The tree takes the stock AE/AF-LOCK MODE row's place, and the hand-written
 * record is what stock's own menus show there. */
FM_MENU_ATTACH(ae_af_scene, REPLACE(ae_af_lock_mode), RECORD(ae_af_lock_item));

/* "AE/AF & SCENE": both lock settings and the AUTO scene choice in one
 * name that fits the SHOOTING MENU row and the page title in every theme. */
static const struct x70_menu_page ae_af_lock_page = {.title = "AE/AF & SCENE"};
X70_MENU_ITEM(ae_af_lock_item, PAGE) = {
    .parent = &ui_shooting_menu_node, .key = AE_AF_LOCK_MODE_KEY, .replace_stock = 1,
    .label = "AE/AF & SCENE", .page = &ae_af_lock_page,
    .visible = header_visible, .disabled = header_disabled,
    .tree_node = FM_MENU_ae_af_scene,
};
/* A page row. Its record names the node it stands for in the tree, and a tool
 * finds such a row by that record and the row's place 0, so the row is kept
 * in the record's own functions and its context is 0. */
#define PAGE_ROW(name, row_key, row, text, caption, node) \
X70_MENU_ITEM(name, VALUE) = { \
    .parent_item = &ae_af_lock_item, .key = row_key, \
    .label = text, .icon_resource = caption, \
    .dynamic_choices = &stock_choices_##row, .choice_capacity = MAX_VALUES, \
    .choice_resource_fn = choice_resource_##row, .value_resource = X70_RESOURCE_ID(ae_af_lock_value_##row), \
    .visible = row_visible_##row, .disabled = row_disabled_##row, \
    .tree_node = node, \
}
PAGE_ROW(ae_af_lock_mode_item, 1, 0, AE_AF_LOCK_MODE_LABEL, AE_AF_LOCK_MODE_CAPTION,
         FM_MENU_ae_af_scene__ae_af_lock_mode);
PAGE_ROW(ae_af_lock_button_item, 2, 1, AE_AF_LOCK_BUTTON_LABEL, AE_AF_LOCK_BUTTON_CAPTION,
         FM_MENU_ae_af_scene__ae_af_lock_button);
#if FM_MENU_ORDER_SCENE_POSITION_PRESENT
PAGE_ROW(scene_position_item, 3, 2, SCENE_POSITION_LABEL, SCENE_POSITION_CAPTION,
         FM_MENU_ae_af_scene__scene_position);
#endif
X70_MENU_CHOICE_KEYS(ae_af_lock_mode_item, AE_AF_LOCK_MODE_CHOICE_KEYS);
X70_MENU_CHOICE_KEYS(ae_af_lock_button_item, AE_AF_LOCK_BUTTON_CHOICE_KEYS);
#if FM_MENU_ORDER_SCENE_POSITION_PRESENT
X70_MENU_CHOICE_KEYS(scene_position_item, SCENE_POSITION_CHOICE_KEYS);
#endif

/* The tree lists these slots only under SHOOTING MENU. Native availability
 * also answers outside that list, where the original stock policy applies. */
enum FM_MenuStatus MenuOrder_aeAfSlotStatus(void)
{
    return FM_MenuStatus_HIDDEN;
}

FM_MENU(ae_af_lock_button_slot, VALUE(ae_af_lock_button, STATUS(MenuOrder_aeAfSlotStatus)));
#if FM_MENU_ORDER_SCENE_POSITION_PRESENT
FM_MENU(scene_position_slot, VALUE(scene_position, STATUS(MenuOrder_aeAfSlotStatus)));
#endif
FM_MENU_ATTACH(ae_af_lock_button_slot, IN(shooting), RECORD(ae_af_lock_button_slot));
#if FM_MENU_ORDER_SCENE_POSITION_PRESENT
FM_MENU_ATTACH(scene_position_slot, IN(shooting), RECORD(scene_position_slot));
#endif

#define SLOT_STATUS(name, row) \
static int name##_visible(const struct x70_menu_item *item) \
{ (void)item; return !x70_menu_in_shooting_menu() && stock_status(row) != HIDDEN; } \
static int name##_disabled(const struct x70_menu_item *item) \
{ (void)item; return stock_status(row) == LOCKED; }
SLOT_STATUS(button_slot, BUTTON_ROW)
#if FM_MENU_ORDER_SCENE_POSITION_PRESENT
SLOT_STATUS(scene_slot, SCENE_ROW)
#endif

X70_MENU_ITEM(ae_af_lock_button_slot, VALUE) = {
    .parent = &ui_shooting_menu_node, .key = AE_AF_LOCK_BUTTON_KEY, .replace_stock = 1,
    .label = AE_AF_LOCK_BUTTON_LABEL, .visible = button_slot_visible, .disabled = button_slot_disabled,
    .tree_node = FM_MENU_ae_af_lock_button_slot,
};
#if FM_MENU_ORDER_SCENE_POSITION_PRESENT
X70_MENU_ITEM(scene_position_slot, VALUE) = {
    .parent = &ui_shooting_menu_node, .key = SCENE_POSITION_KEY, .replace_stock = 1,
    .label = SCENE_POSITION_LABEL, .visible = scene_slot_visible, .disabled = scene_slot_disabled,
    .tree_node = FM_MENU_scene_position_slot,
};
#endif
#endif
