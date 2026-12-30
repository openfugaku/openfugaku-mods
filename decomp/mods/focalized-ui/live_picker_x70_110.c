#include "resources.h"
/* FSIMMENU 0x01b04024 and WBMENU 0x01b0aa48 read the choice table's
 * columns 5 (strip vector), 6 (name), 7 (film description). Their title
 * sprites use 0xc27/0xc2f. WBMENU's type-11 label calls axes_label, and
 * its bottom hint sprites use the resources below. All are resident data. */
#include "menu_live_picker.h"
#include "shooting_shortcuts.h"
#include "direct_actions.h"
#include "ShiftGrid.h"
#include "fm_stock_menu_native.h"
#include "menu_rows.h"
#include "api.h"
#include "rows_x70_110.h"
#include "session_platform.h"
#include "stock_screen_facts.h"
#include "target_facts.generated.h"
#include "x70_menu.h"
#include "x70_menu_rows.h"
#include "x70_action_resources.h"
#include "x70_resources.h"
#include "x70_glyphs.h"
#include "x70_icons.h"
#include "x70_vectors.h"
#include "picker_paints_x70_110.h"
#include "stock_artwork_paints_x70_110.h"
#include "../lib/resources/qfn-stock/stock_actions.h"
#include <string.h>

extern void overlay_white_balance_axes_label(char *destination);

/* A resource's variants are its separate stock description lines. */
static void description_lines(struct Focal_Text *out, unsigned int resource)
{
    unsigned int used = 0;
    int count = ov48b_resource_variants(resource);
    out->utf8[0] = 0;
    for (int line = 0; line < count; ++line) {
        const unsigned short *text = ov48b_resource_text(resource, line);
        if (!text) continue;
        if (line && used + 1 < sizeof out->utf8) out->utf8[used++] = '\n';
        for (unsigned int i = 0; text[i] && i < 128; ++i) {
            unsigned int code = text[i];
            if (code >= FOCALIZED_ENCODING_BYTE_GLYPH_FIRST && code <= FOCALIZED_ENCODING_BYTE_GLYPH_LAST) code -= FOCALIZED_ENCODING_BYTE_GLYPH_FIRST;
            if (used + 4 >= sizeof out->utf8) break;
            used += x70_utf8_encode(&out->utf8[used], code);
        }
    }
    out->utf8[used] = 0;
}

/* The entry of stock's table a row names, under "parent"; 0 for a row that
 * is not stock's. */
static const struct x70_menu_child *row_child(FM_MenuId row,
                                              const struct x70_menu_node **parent)
{
    unsigned int raw;
    *parent = 0;
    if (!FM_StockMenu_nativeRow(row, parent, &raw) || !*parent || !(*parent)->children_18)
        return 0;
    return &(*parent)->children_18[raw];
}

/* The row's declaration, whose picker names this body. */
static const struct Focalized_RowDeclaration *row_declaration(FM_MenuId row)
{
    const struct x70_menu_node *parent;
    const struct x70_menu_child *child = row_child(row, &parent);
    return child ? Focalized_RowDeclaration_x70_110(parent, child->node, child->key) : 0;
}

static void strip_artwork(struct Focal_PickerOption *out, unsigned int artwork,
                          const struct x70_menu_node *table)
{
    if (!artwork) return;
    out->artwork = artwork;
    out->artwork_height = ov48b_bitmap_height(artwork);
    if (x70_vectors_measure(artwork, out->artwork_height, &out->artwork_width))
        out->artwork_width = ov48b_bitmap_width(artwork);
    if (artwork >> 24 != 0xffu) return;
    /* Only film badges use the outline as contrasting detail. On ordinary
     * symbols it would add an extra stroke to the tinted alpha mask. */
    if (table && x70_menu_node_setting(table) == FOCALIZED_SETP_FILM_SIM)
        out->paint_set = Focalized_filmBadgePaintSet();
    else {
        out->symbol = 1;
        out->paint_set = Focalized_stockPlacePaintSet(FOCALIZED_STOCK_PLACE_MENU);
    }
}

/* The option's record and artwork from the strip column of the stock table. */
static const struct x70_menu_record *stock_strip(const struct x70_menu_node *node, uint32_t key,
                                                 struct Focal_PickerOption *out)
{
    const struct x70_menu_child *child;
    const struct x70_menu_record *record;
    unsigned int raw = 0;
    memset(out, 0, sizeof *out);
    if (!node) return 0;
    while (x70_menu_child_next(node, &raw, &child, &record)) {
        if ((uint32_t)child->key != key || !record) continue;
        strip_artwork(out, (unsigned int)record->word[5], node);
        return record;
    }
    return 0;
}

static const struct x70_menu_record *row_strip(FM_MenuId row, uint32_t key,
                                               struct Focal_PickerOption *out)
{
    const struct x70_menu_node *parent;
    const struct x70_menu_child *entry = row_child(row, &parent);
    return stock_strip(entry ? entry->node : 0, key, out);
}

static void stock_visual(FM_MenuId row, uint32_t key, struct Focal_PickerOption *out)
{
    (void)row_strip(row, key, out);
}

static void stock_card(const struct x70_menu_record *record, int white_balance,
                       struct Focal_PickerOption *out)
{
    Focal_textSet(&out->name,
        x70_action_resource_caption((unsigned int)record->word[6], 0));
    if (white_balance)
        overlay_white_balance_axes_label(out->description.utf8);
    else if (record->word[7])
        description_lines(&out->description, (unsigned int)record->word[7]);
}

static void stock_option(FM_MenuId row, uint32_t key, struct Focal_PickerOption *out)
{
    const struct x70_menu_record *record = row_strip(row, key, out);
    const struct Focalized_RowDeclaration *declaration = row_declaration(row);
    if (!record) return;
    out->opens = declaration && declaration->picker && declaration->picker->shift;
    stock_card(record, out->opens, out);
}

/* A native shortcut has separate wheel artwork and captions. Control
 * Ring and added choices can have only the regular action resources. */
void Focalized_stockShortcutOption(const struct x70_menu_node *table,
                                    const struct FM_ActionOption *option,
                                    struct Focal_PickerOption *out)
{
    const struct x70_menu_record *record = stock_strip(table, option->key, out);
    if (record && record->word[6]) stock_card(record, 0, out);
    if (!out->name.utf8[0]) Focal_textSet(&out->name, option->caption.utf8);
    if (!out->artwork && option->artwork.kind == FM_IconKind_ARTWORK)
        strip_artwork(out, option->artwork.value, table);
    if (!out->artwork) out->text_chip = out->fit_text_chip = 1;
    out->opens = option->opens != 0;
}

int Focalized_stockPickerOption(unsigned int setting, uint32_t key,
                                struct Focal_PickerOption *out)
{
    FM_StockMenuPlace place = FM_STOCK_MENU_PLACE_NONE;
    const struct x70_menu_node *table;
    switch (setting) {
    case FOCALIZED_SETP_CONTINUOUS: return Focalized_driveModeOption(key, out);
    case FOCALIZED_SETP_FILM_SIM: place = FM_STOCK_MENU_PLACE_SHOOTING_FILM_SIMULATION; break;
    case FOCALIZED_SETP_WB: place = FM_STOCK_MENU_PLACE_WHITE_BALANCE; break;
    case FOCALIZED_SETP_QUALITY: place = FM_STOCK_MENU_PLACE_IMAGE_QUALITY; break;
    case FOCALIZED_SETP_SHUTTER_TYPE: place = FM_STOCK_MENU_PLACE_SHUTTER_TYPE; break;
    case FOCALIZED_SETP_ISO:
        /* Shooting menu ISO is a list. The native ISO shortcut has the
         * wheel's vectors and names, including AUTO and AUTO1–3. */
        break;
    default: return 0;
    }
    enum { STOCK_ISO_SHORTCUT_ROOT = 0x85 }; /* UI_MENU_KIND_FUNC_ISO */
    table = place == FM_STOCK_MENU_PLACE_NONE ? menu_tree_roots[STOCK_ISO_SHORTCUT_ROOT] :
        FM_StockMenu_anchor(place);
    if (x70_menu_node_setting(table) != setting) return 0;
    const struct x70_menu_record *record = stock_strip(table, key, out);
    if (!record) return 0;
    stock_card(record, setting == FOCALIZED_SETP_WB, out);
    return 1;
}

const struct Focalized_MenuLivePickerBody *Focalized_menuLivePicker(FM_MenuId row)
{
    extern const struct Focalized_MenuLivePickerBody *Focalized_assignedFnPicker(FM_MenuId)
        __attribute__((weak));
    const struct Focalized_MenuLivePickerBody *assigned =
        Focalized_assignedFnPicker ? Focalized_assignedFnPicker(row) : 0;
    if (assigned) return assigned;
#if FOCALIZED_FOCAL_OWNED_CONTROLLERS
    const struct Focalized_MenuLivePickerBody *shortcut = Focalized_shootingPicker(row);
    if (shortcut) return shortcut;
#endif
    const struct Focalized_RowDeclaration *declaration = row_declaration(row);
    return declaration ? declaration->picker : 0;
}

/* The row's option `key` and the table it is listed in; 0 when the table
 * has no such option. */
static const struct x70_menu_child *row_option(FM_MenuId row, uint32_t key,
                                               const struct x70_menu_node **table)
{
    const struct x70_menu_node *parent;
    const struct x70_menu_child *entry = row_child(row, &parent);
    const struct x70_menu_child *child;
    const struct x70_menu_record *record;
    unsigned int raw = 0;
    if (!entry || !entry->node) return 0;
    while (x70_menu_child_next(entry->node, &raw, &child, &record))
        if ((uint32_t)child->key == key) {
            *table = entry->node;
            return child;
        }
    return 0;
}

/* CUSTOM WHITE BALANCE is measured with the shutter on stock's own screen:
 * its declaration hands the option to stock instead of previewing it. */
static int stock_hands_off(FM_MenuId row, uint32_t key)
{
    const struct x70_menu_node *table = 0;
    const struct x70_menu_child *child = row_option(row, key, &table);
    const struct Focalized_RowDeclaration *declaration;
    if (!child) return 0;
    declaration = Focalized_RowDeclaration_x70_110(table, child->node, (int)key);
    return declaration && declaration->behavior == FOCALIZED_ROW_STOCK_FLOW;
}

static int stock_hand_off(FM_MenuId row, uint32_t key)
{
    return Focalized_sessionShowStockOption(row, key);
}

static void temperature_option(const struct Focalized_WhiteBalanceTemperature *temperature,
                               uint32_t key, struct Focal_PickerOption *out)
{
    (void)stock_strip(temperature->node, key, out);
    action_caption(temperature->choices, key, out->name.utf8, sizeof out->name.utf8);
    out->opens = 1;
}

static int temperature_apply(uint32_t key)
{
    return Focalized_directLiveApply(FOCALIZED_SETP_WB_KELVIN, key);
}

static int temperature_commit(void)
{
    if (ui_record_parameter_has_pending_change(0)) return 0;
    /* WBKEL backs out with a commit. Entering WBFINE also commits the
     * temperature so Back from the grid only gives back the shift. */
    ui_input_swap_state(FOCALIZED_INPUT_COMMIT_SNAPSHOT);
    return 1;
}

static int white_balance_temperature(FM_MenuId row, uint32_t key,
                                     struct Focalized_WhiteBalanceTemperature *out)
{
    const struct x70_menu_node *table = 0;
    const struct x70_menu_child *child = row_option(row, key, &table);
    if (!child || !child->node || x70_menu_node_setting(child->node) != FOCALIZED_SETP_WB_KELVIN)
        return 0;
    const struct fujimod_action *choices = qfn_stock_action_for_setting(FOCALIZED_SETP_WB_KELVIN);
    if (!choices || !action_count(choices)) return 0;
    *out = (struct Focalized_WhiteBalanceTemperature){
        .choices = choices, .node = child->node, .option = temperature_option,
        .apply = temperature_apply, .commit = temperature_commit,
    };
    return 1;
}

/* WBMENU's SET uses the left key, independently of its combined help
 * resource's BACK glyph. Keep the word in stock's selected language. */
static const char *white_balance_hint_caption(char *text, unsigned int glyph,
                                              unsigned int word_resource)
{
    unsigned int used = x70_utf8_encode(text, glyph);
    const char *word = x70_action_resource_caption(word_resource, 1);
    while (*word && used + 1u < FOCAL_TEXT_BYTES) text[used++] = *word++;
    text[used] = 0;
    return text;
}
static const char *white_balance_set_caption(const struct x70_text_resource *resource)
{
    static char text[FOCAL_TEXT_BYTES];
    (void)resource;
    return white_balance_hint_caption(text, FOCALIZED_KEY_GLYPH_LEFT, FOCALIZED_RESOURCE_SET_WORD);
}
static const char *white_balance_shift_caption(const struct x70_text_resource *resource)
{
    static char text[FOCAL_TEXT_BYTES];
    (void)resource;
    return white_balance_hint_caption(text, FOCALIZED_KEY_GLYPH_CONFIRM, FOCALIZED_RESOURCE_SHIFT_WORD);
}
static X70_TEXT_RESOURCE(white_balance_set_hint) = {
    .magic = X70_TEXT_RESOURCE_MAGIC, .text_fn = white_balance_set_caption,
};
static X70_TEXT_RESOURCE(white_balance_shift_hint) = {
    .magic = X70_TEXT_RESOURCE_MAGIC, .text_fn = white_balance_shift_caption,
};

static const char *white_balance_shift_set_caption(const struct x70_text_resource *resource)
{
    static char text[FOCAL_TEXT_BYTES];
    (void)resource;
    return white_balance_hint_caption(text, FOCALIZED_KEY_GLYPH_CONFIRM, FOCALIZED_RESOURCE_SET_WORD);
}
static X70_TEXT_RESOURCE(white_balance_shift_set_hint) = {
    .magic = X70_TEXT_RESOURCE_MAGIC, .text_fn = white_balance_shift_set_caption,
};
/* WBMENU's formatter supplies the resident axis labels. Its coordinates
 * belong to the native editor; GL reads its own current values via settings. */
static char shift_axis_labels[2][16];
static void shift_read_labels(void)
{
    struct Focal_Text native = {0};
    overlay_white_balance_axes_label(native.utf8);
    const char *cursor = native.utf8;
    for (unsigned int axis = 0; axis < 2; ++axis) {
        unsigned int used = 0;
        while (*cursor && used + 1u < sizeof shift_axis_labels[axis]) {
            char code = *cursor++;
            shift_axis_labels[axis][used++] = code;
            if (code == ':') break;
        }
        shift_axis_labels[axis][used] = 0;
        while (*cursor == ' ' || *cursor == '-' || (*cursor >= '0' && *cursor <= '9')) ++cursor;
    }
}
static void shift_read(int values[2])
{
    shift_read_labels();
    values[0] = uicom_map_setting_code(Focalized_whiteBalanceSettings_x70_110[FOCALIZED_WB_RED],
        (int)ui_setting_current_value(Focalized_whiteBalanceSettings_x70_110[FOCALIZED_WB_RED]), 0, 3);
    values[1] = uicom_map_setting_code(Focalized_whiteBalanceSettings_x70_110[FOCALIZED_WB_BLUE],
        (int)ui_setting_current_value(Focalized_whiteBalanceSettings_x70_110[FOCALIZED_WB_BLUE]), 0, 3);
}
/* WBFINE applies each axis through the same machine 28 apply as focus. */
static int shift_apply(const int values[2])
{
    const unsigned int *settings = Focalized_whiteBalanceSettings_x70_110;
    for (unsigned int axis = 0; axis < 2; ++axis) {
        unsigned int key = uicom_map_setting_code(settings[axis], values[axis], 3, 0);
        if (key != (unsigned int)ui_setting_current_value(settings[axis]))
            return Focalized_directLiveApply(settings[axis], key);
    }
    return FOCALIZED_DIRECT_DONE;
}
static void shift_format(const int values[2], struct Focal_Text *caption)
{
    struct Focal_Text number;
    caption->utf8[0] = 0;
    for (unsigned int axis = 0; axis < 2; ++axis) {
        if (axis) Focalized_menuTextAppend(caption, " ");
        Focalized_menuTextAppend(caption, shift_axis_labels[axis]);
        Focalized_menuTextAppend(caption, values[axis] < 0 ? "" : " ");
        Focalized_menuTextInteger(&number, values[axis]);
        Focalized_menuTextAppend(caption, number.utf8);
    }
}
static const struct Focal_ShiftGrid white_balance_shift = {
    .title_resource = FOCALIZED_RESOURCE_WHITE_BALANCE_SHIFT_TITLE, .artwork = FOCALIZED_VECTOR_WHITE_BALANCE_SHIFT,
    .set_hint = X70_RESOURCE_ID(white_balance_shift_set_hint),
    .minimum = -9, .maximum = 9, .axis_labels = {shift_axis_labels[0], shift_axis_labels[1]},
    .read = shift_read, .apply = shift_apply, .format = shift_format,
};

/* BACK restores the opening film simulation. */
const struct Focalized_MenuLivePickerBody Focalized_filmPicker_x70_110 = {
    .title = FOCALIZED_RESOURCE_FILM_SIMULATION_TITLE,
    .option = stock_option, .visual = stock_visual,
};
/* WBMENU's BACK keeps the choice, and RIGHT opens its shift grid. */
const struct Focalized_MenuLivePickerBody Focalized_whiteBalancePicker_x70_110 = {
    .variants = &Focalized_autoWb,
    .title = FOCALIZED_RESOURCE_WHITE_BALANCE_TITLE,
    .option = stock_option, .visual = stock_visual,
    .hints = {X70_RESOURCE_ID(white_balance_set_hint), X70_RESOURCE_ID(white_balance_shift_hint)},
    .shift = &white_balance_shift, .temperature = white_balance_temperature, .accept_on_back = 1,
    .hands_off = stock_hands_off, .hand_off = stock_hand_off,
};

