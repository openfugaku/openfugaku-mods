/* XPP stock menu tables as read by Focal's own rows and choice lists. */
#include "xpp_focal_menu.h"
#include "focal_components.h"
#include "x70_glyphs.h"
#include "xpp_menu_entries.h"
#include "xpp_menu_lists.h"
#include <string.h>

/* A body may show a value's artwork and its caption together (the LUT film
 * value's badge and "LUT - name"); every other row keeps stock's rule that
 * artwork replaces the caption. */
extern int Focalized_rowValueKeepsText(const struct Focal_Row *row)
    __attribute__((weak));

extern __attribute__((long_call)) struct menu_table *menu_table_by_key(unsigned int key);
extern unsigned int menu_row_resource(unsigned int key, unsigned int row, unsigned int field);
extern unsigned int menu_value_resource(unsigned int key, unsigned int property,
                                        unsigned int value, unsigned int field);
extern unsigned int menu_shown_value(unsigned int mode, unsigned int query,
                                     unsigned int table, unsigned int property);
extern struct menu_row xpp_menu_entries_func_rows[];
extern unsigned int menucom_request(unsigned int property, unsigned int value);

#define facts fm_xpp_stock_menu
#define host fm_xpp_stock_menu_host

#if !defined(XPP_FOCAL_DIRECT_TEXT_MIN) || XPP_FOCAL_DIRECT_TEXT_MIN < XPP_FOCAL_MESSAGE_LIMIT || \
    XPP_FOCAL_DIRECT_TEXT_MIN >= XPP_FOCAL_DIRECT_TEXT_LIMIT
#error "The direct-text pointer interval must follow the stock message ID range"
#endif
/* The linked field serves both comparisons when the declared thresholds coincide. */
#if XPP_FOCAL_DIRECT_TEXT_MIN == XPP_FOCAL_MESSAGE_LIMIT
#define DIRECT_TEXT_MIN facts.message_limit
#else
#define DIRECT_TEXT_MIN XPP_FOCAL_DIRECT_TEXT_MIN
#endif

/* The open choice list is the body's own live picker (the body's list), not
 * a stock child table. */
static unsigned char live_list;

unsigned int FM_XppStock_captionGlyph(const char *text)
{
    const unsigned char *s = (const unsigned char *)text;
    if (!s || s[0] != 0xefu || !s[1] || !s[2]) return 0;
    return (unsigned int)(s[0] & 0x0fu) << 12 | (unsigned int)(s[1] & 0x3fu) << 6 |
        (s[2] & 0x3fu);
}

/* Some stock captions break the line before or after their pictogram: "\n", the
 * pictogram, "FACE ON/EYE OFF" in FACE/EYE DETECTION SETTING, and "FACE ON/EYE
 * AUTO" with the break after it. Stock's popup draws the two apart; a Focal row
 * is one line, so the breaks go and the pictogram leads the text. */
static void join_caption(char *text)
{
    for (unsigned int part = 0; part < 2u; ++part) {
        unsigned int breaks = 0;
        while (text[breaks] == '\n' || text[breaks] == '\r') ++breaks;
        if (breaks) memmove(text, text + breaks, strlen(text + breaks) + 1u);
        if (!FM_XppStock_captionGlyph(text)) return;
        text += 3;
    }
}

struct menu_table *FM_XppStock_tabTable(unsigned int tab)
{
    struct menu_table *table;
    if (tab >= facts.tab_count) return 0;
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
    if (tab == facts.my_tab) return 0;
#endif
    table = tab == facts.my_tab && host.my_table ? host.my_table() :
        menu_table_by_key(facts.tabs[tab].key);
    return table && table->rows && table->resources ? table : 0;
}

unsigned int FM_XppStock_rawRows(const struct menu_table *table)
{
    unsigned int row;
    if (!table || !table->rows) return 0;
    for (row = 0; row < facts.max_rows; ++row)
        if ((unsigned int)table->rows[row].key == XPP_MENU_ROW_END) break;
    return row;
}

int FM_XppStock_slotUsed(int my, const struct menu_table *table, unsigned int row)
{
    return !my || (unsigned int)table->rows[row].key != facts.my_empty_key;
}

unsigned int FM_XppStock_tabPageSize(unsigned int tab)
{
    const struct menu_table *table = FM_XppStock_tabTable(tab);
    return table && table->rows_per_page ? table->rows_per_page : facts.rows_per_page;
}

static int pointer_text(unsigned int word, char *text)
{
    unsigned int i = 0;
    const char *source = (const char *)word;
    if (word < DIRECT_TEXT_MIN || word >= facts.direct_text_limit || (word >> 24) == 0xffu) return 0;
    while (i + 1u < FOCAL_TEXT_BYTES && source[i]) {
        unsigned char c = (unsigned char)source[i];
        if (c < 0x20u || c > 0x7eu) return 0;
        text[i++] = (char)c;
    }
    text[i] = 0;
    return i != 0u && i + 1u < FOCAL_TEXT_BYTES;
}

static int value_text_word(unsigned int word)
{
    char text[FOCAL_TEXT_BYTES];
    if (!word || (word >> 24) == 0xffu) return 0;
    if ((word & XPP_TEXT_TAG_MASK) == XPP_TEXT_TAG || word < facts.message_limit) return 1;
    return xpp_menu_word_text(word) != 0 || pointer_text(word, text);
}

static const struct menu_resource *child_value_record(const struct menu_table *child,
                                                       unsigned int value,
                                                       unsigned int resource,
                                                       unsigned int *index)
{
    unsigned int row, found = ~0u;
    if (!child || !child->rows || !child->resources) return 0;
    for (row = 0; row < facts.max_rows; ++row) {
        unsigned int key = (unsigned int)child->rows[row].key;
        if (key == XPP_MENU_ROW_END) break;
        if (key == value) {
            if (index) *index = row;
            return &child->resources[row];
        }
        if (found == ~0u && resource &&
            child->resources[row].words[facts.value_word] == resource)
            found = row;
    }
    if (found == ~0u) return 0;
    if (index) *index = found;
    return &child->resources[found];
}

static void mod_value_text(struct Focal_Row *out, const char *text)
{
    if (!strcmp(text, "[x]")) {
        out->value_vector = host.checkmark ? host.checkmark() : 0;
        out->opens = 0;
    } else if (!strcmp(text, "[ ]")) {
        out->opens = 0;
    } else {
        Focal_textSet(&out->value, text);
    }
}

void FM_XppStock_setValueText(struct Focal_Row *out, const char *text)
{
    unsigned int code;
    Focal_textSet(&out->value, text);
    join_caption(out->value.utf8);
    if ((code = FM_XppStock_captionGlyph(out->value.utf8)) != 0) {
        const unsigned char next = (unsigned char)out->value.utf8[3];
        if (!next || next == '/' || next == '+' || next >= 0x80u) return;
        char *value = out->value.utf8;
        memmove(value, value + 3, strlen(value + 3) + 1u);
        out->value_glyph = code;
    }
}

volatile unsigned char *FM_XppStock_sharedSlot(unsigned int property, unsigned int *request,
                                               unsigned char *slot)
{
    *request = property;
    *slot = 0;
#ifdef XPP_LARGE_INDICATOR_PROPERTY
    const unsigned int indicator = property - XPP_LARGE_INDICATOR_PROPERTY;
    if (indicator < XPP_LARGE_INDICATOR_SLOTS) {
        *request = XPP_LARGE_INDICATOR_PROPERTY;
        *slot = (unsigned char)(XPP_LARGE_INDICATOR_FIRST_KEY + indicator);
        return XPP_UI_INFO_LARGE_INDICATOR;
    }
#endif
    return 0;
}

unsigned int FM_XppStock_settingKey(unsigned int property)
{
    unsigned int request;
    unsigned char slot;
    volatile unsigned char *const shared = FM_XppStock_sharedSlot(property, &request, &slot);
    if (shared) {
        const unsigned char previous = *shared;
        *shared = slot;
        const unsigned int key = xpp_menu_effective_key(request);
        *shared = previous;
        return key;
    }
#ifdef XPP_FOCAL_Q_PROP_ISO
    /* Stock's menu reader distinguishes a fixed ISO from the exposure
     * limit of an active AUTO profile before reading the profile index. */
    if (property == XPP_FOCAL_Q_PROP_ISO)
        return menu_shown_value(1u, 1u, XPP_FOCAL_EDITOR_ISO_TABLE, property);
#endif
    if (property == XPP_FN_PROPERTY) {
        /* Fn1's property is also the one stock's Fn list shares: its getter
         * answers for the button the Fn index names, which a press while
         * shooting leaves on the pressed button. Fn1 is index 0. */
        const unsigned char previous = *XPP_UI_INFO_FN_INDEX;
        *XPP_UI_INFO_FN_INDEX = 0;
        const unsigned int key = xpp_menu_effective_key(property);
        *XPP_UI_INFO_FN_INDEX = previous;
        return key;
    }
    return xpp_menu_effective_key(property);
}

void FM_XppStock_rowValue(unsigned int parent_key, const struct menu_table *child,
                         unsigned int property, struct Focal_Row *out)
{
    char text[FOCAL_TEXT_BYTES];
    unsigned int value = FM_XppStock_settingKey(property);
    enum xpp_menu_focal_table kind = xpp_menu_focal_table_kind(child);
    if (host.value_override && host.value_override(child, value, out)) return;
    if (kind == XPP_MENU_FOCAL_CHOICES || kind == XPP_MENU_FOCAL_CAPTION) {
        const struct menu_resource *mod = child_value_record(child, value, 0, 0);
        unsigned int word = mod ? mod->words[facts.option_word] : 0;
        if (word && (word >> 24) != 0xffu &&
            host.value_text(word, text, sizeof text)) {
            if (word < facts.message_limit) FM_XppStock_setValueText(out, text);
            else mod_value_text(out, text);
        } else {
            const char *caption = xpp_menu_focal_choice_text(child, value);
            if (caption) mod_value_text(out, caption);
        }
        return;
    }
    unsigned int resource = menu_value_resource(parent_key, property, value,
                                                facts.value_word);
    unsigned int index = 0;
    const struct menu_resource *record =
        child_value_record(child, value, resource, &index);
    /* A declared choice may provide artwork or text that stock's lookup skips. */
    if (!resource && record) {
        unsigned int word = record->words[facts.value_word];
        if ((word >> 24) == 0xffu || value_text_word(word)) resource = word;
    }
    if (resource && (resource >> 24) == 0xffu) {
        /* Prefer the popup caption when the current-value record is artwork. */
        if (record && value_text_word(record->words[facts.option_word]))
            resource = record->words[facts.option_word];
        else {
            if (host.value_artwork_fallback) {
                out->value_vector = host.value_artwork_fallback(child, index);
                if (out->value_vector) return;
            }
            resource = 0;
        }
    }
    if (resource && value_text_word(resource) &&
        (host.value_text(resource, text, sizeof text) ||
         pointer_text(resource, text)))
        FM_XppStock_setValueText(out, text);
}

int FM_XppStock_tabRow(const struct menu_table *table, unsigned int tab,
                      unsigned int row, struct Focal_Row *out)
{
    const struct menu_table *child;
    char text[FOCAL_TEXT_BYTES];
    if (!table || !out || tab >= facts.tab_count || row >= FM_XppStock_rawRows(table) ||
        !FM_XppStock_slotUsed(tab == facts.my_tab, table, row))
        return 0;
    const unsigned int key = facts.tabs[tab].key;
    memset(out, 0, sizeof *out);
    /* Rows added by mods caption with the menu engine's declared text. */
    unsigned int caption = tab == facts.my_tab && table == host.my_merged_table ?
        table->resources[row].words[facts.caption_word] :
        menu_row_resource(key, row, facts.caption_word);
    if (!host.value_text(caption, text, sizeof text))
        return 0;
    Focal_textSet(&out->label, text);
    child = (const struct menu_table *)table->rows[row].child;
    out->opens = child != 0 || (facts.reset_table && table->id == facts.reset_table);
    /* A section's rows are its own page's; only value rows and stock's own
     * screens show a setting here. */
    if (child && child->property && child->property != facts.section_property)
        FM_XppStock_rowValue(key, child, child->property, out);
    return 1;
}

int FM_XppStock_stockScreen(unsigned int id)
{
    for (unsigned int i = 0; i < facts.stock_screen_count; ++i)
        if (facts.stock_screens[i] == id) return 1;
    return 0;
}

unsigned int FM_XppStock_tableRows(const struct menu_table *table)
{
    unsigned int limit, row;
    if (!table || !table->rows || !table->resources) return 0;
    limit = table->rows == xpp_menu_entries_func_rows ?
        facts.fn_rows :
        xpp_menu_focal_table_kind(table) == XPP_MENU_FOCAL_CHOICES ?
        facts.option_rows : facts.max_rows;
    for (row = 0; row < limit; ++row)
        if ((unsigned int)table->rows[row].key == XPP_MENU_ROW_END) return row;
    return 0;
}

unsigned int FM_XppStock_rowLabelWord(const struct menu_table *table)
{
    for (unsigned int tab = 0; tab < facts.tab_count; ++tab)
        if (table->id == facts.tabs[tab].key) return facts.caption_word;
    return facts.option_word;
}

int FM_XppStock_rowText(unsigned int resource, char *text)
{
    if (!resource || (resource >> 24) == 0xffu ||
        (!host.value_text(resource, text, FOCAL_TEXT_BYTES) && !pointer_text(resource, text)))
        return 0;
    join_caption(text);
    return text[0] != 0;
}

unsigned int FM_XppStock_choiceArtwork(const struct menu_resource *record)
{
    unsigned int art = record->words[facts.strip_art_word];
    if ((art >> 24) == 0xffu) return art;
    art = record->words[facts.caption_word];
    return (art >> 24) == 0xffu ? art : 0;
}

int FM_XppStock_choiceCaption(const struct menu_resource *record, char *text)
{
    return FM_XppStock_rowText(record->words[facts.option_word], text) ||
        FM_XppStock_rowText(record->words[facts.caption_word], text);
}

enum FM_XppStockChild FM_XppStock_childKind(const struct menu_table *table, unsigned int id)
{
    char text[FOCAL_TEXT_BYTES];
    unsigned int rows, row;
    enum FM_XppStockChild kind = FM_XPP_CHILD_VALUES;
    int alternate = 0, artwork = 0;
    if (!table || !table->rows || !table->resources || FM_XppStock_stockScreen(id))
        return FM_XPP_CHILD_NONE;
    rows = FM_XppStock_tableRows(table);
    if (!rows) return FM_XPP_CHILD_NONE;
    if (facts.custom_picker_table && id == facts.custom_picker_table) return FM_XPP_CHILD_NONE;
    if (host.plain_choice_table && host.plain_choice_table(table)) return FM_XPP_CHILD_VALUES;
    if ((facts.reset_table && id == facts.reset_table) ||
        (facts.checklist_table && id == facts.checklist_table))
        kind = FM_XPP_CHILD_SECTION;
    for (row = 0; row < rows; ++row) {
        const struct menu_resource *record = &table->resources[row];
        unsigned int art = FM_XppStock_choiceArtwork(record);
        if (table->rows[row].child) kind = FM_XPP_CHILD_SECTION;
        /* Word 1 can be the parent row's current-value pictogram. Only
         * strip artwork is evidence of a stock preview transaction when
         * the popup supplies a separate caption for every choice. */
        artwork |= (record->words[facts.strip_art_word] >> 24) == 0xffu;
        if (FM_XppStock_rowText(record->words[facts.option_word], text)) continue;
        if (!FM_XppStock_choiceCaption(record, text) && !art)
            return FM_XPP_CHILD_NONE;
        alternate = 1;
    }
    unsigned int header_flags = 0;
    if (facts.blocked_header_mask)
        memcpy(&header_flags, (const unsigned char *)table + facts.blocked_header_offset,
               sizeof header_flags);
    const int blocked = (header_flags & facts.blocked_header_mask) != 0;
    /* A scale (one value per row, plain captions, no artwork) is a scale
     * whatever the header word says: stock marks most of them there (volume,
     * microphone level, WB tuning, vignetting) and leaves the display
     * adjustments unmarked. A body that runs them answers choice_range; one
     * that does not leaves the row to stock's own screen. */
    const int scale = kind == FM_XPP_CHILD_VALUES && !alternate && !artwork &&
        facts.axis_min_rows && rows >= facts.axis_min_rows && table->rows_per_page == 1u;
    if ((blocked && !scale) || (alternate && kind != FM_XPP_CHILD_VALUES))
        return FM_XPP_CHILD_NONE;
    /* A configured preview group can use plain captions for its choices. */
    const struct menu_table *parent = (const struct menu_table *)table->parent;
    if (kind == FM_XPP_CHILD_VALUES &&
        (alternate || artwork ||
         (parent && facts.preview_parent && parent->id == facts.preview_parent)))
        return FM_XPP_CHILD_STOCK_VALUES;
    if (scale)
        return FM_XPP_CHILD_AXIS;
    return kind;
}

unsigned int FM_XppStock_valueResource(const struct menu_table *table,
                                      unsigned int value, unsigned int field)
{
    unsigned int row, count = FM_XppStock_tableRows(table);
    for (row = 0; row < count; ++row)
        if (table->rows[row].key == value)
            return table->resources[row].words[field];
    return 0;
}

/* The caption resource a row of `table` shows: a tab's rows through stock's
 * own row lookup, every other table's record (the word its page reads). */
unsigned int FM_XppStock_rowCaptionResource(const struct menu_table *table,
                                            unsigned int raw)
{
    unsigned int tab, word;
    if (!table || !table->rows || !table->resources) return 0;
    for (tab = 0; tab < facts.tab_count; ++tab)
        if (table->id == facts.tabs[tab].key)
            return menu_row_resource(facts.tabs[tab].key, raw, facts.caption_word);
    if (raw >= FM_XppStock_tableRows(table)) return 0;
    word = FM_XppStock_rowLabelWord(table);
    return table->resources[raw].words[word] ?
        table->resources[raw].words[word] :
        table->resources[raw].words[facts.option_word];
}

unsigned int FM_XppStock_childTitle(const struct menu_table *table)
{
    const struct menu_table *parent = (const struct menu_table *)table->parent;
    unsigned int row, parent_rows, word;
    if (!parent || !parent->rows || !parent->resources) return 0;
    parent_rows = FM_XppStock_tableRows(parent);
    if (!parent_rows) return 0;
    word = FM_XppStock_rowLabelWord(parent);
    for (row = 0; row < parent_rows; ++row) {
        if (parent->rows[row].child == (unsigned int)table)
            return parent->resources[row].words[word] ?
                parent->resources[row].words[word] :
                parent->resources[row].words[facts.option_word];
    }
    return 0;
}

unsigned int FM_XppStock_listTitle(const struct menu_table *table,
                                   const struct menu_table **owner,
                                   unsigned int *raw)
{
    const struct menu_table *parent;
    unsigned int tab, row, rows, word, caption;
    if (!table) return 0;
    parent = (const struct menu_table *)table->parent;
    if (!parent || !parent->rows || !parent->resources) return 0;
    /* A tab's own page is named by the tab, not by one of its rows. */
    for (tab = 0; tab < facts.tab_count; ++tab)
        if (parent->id == facts.tabs[tab].key) return 0;
    /* A page groups its rows under the section property (SCREEN SET-UP's LCD
     * BRIGHTNESS keeps its row's caption); a value list is the setting's own
     * table and takes the setting's name. */
    if (!table->property || table->property == facts.section_property) return 0;
    rows = FM_XppStock_tableRows(parent);
    word = FM_XppStock_rowLabelWord(parent);
    for (row = 0; row < rows; ++row) {
        if ((const struct menu_table *)parent->rows[row].child != table) continue;
        caption = parent->resources[row].words[word] ?
            parent->resources[row].words[word] :
            parent->resources[row].words[facts.option_word];
        if (!caption) return 0;
        if (owner) *owner = parent;
        if (raw) *raw = row;
        return caption;
    }
    return 0;
}

const char *FM_XppStock_choiceLabel(const struct menu_table *table, unsigned int raw, char *text)
{
    const unsigned int resource = table->resources[raw].words[facts.option_word];
    const unsigned int key = table->rows[raw].key;
    /* Explicit resources carry the presented caption. The dynamic label can
     * be a stored key, as it is for Controls' stock-backed dial positions.
     * Keep the full label callback for the engine's compact label slots. */
    const char *caption = 0;
    if ((resource & XPP_TEXT_TAG_MASK) != XPP_TEXT_TAG && FM_XppStock_rowText(resource, text))
        caption = text;
    if (!caption) caption = xpp_menu_focal_choice_text(table, key);
    if (!caption && FM_XppStock_rowText(resource, text)) caption = text;
    return caption;
}

/* Refresh off-cursor status through the same query the stock menu uses. */
static struct FM_XppStockTabState *tab_state(unsigned int tab)
{
    struct FM_XppStockTabState *state = &fm_xpp_stock_tab_state;
    if (tab >= facts.tab_count) return 0;
    if (tab == state->tab) return state;
    const struct menu_table *table = FM_XppStock_tabTable(tab);
    if (!table) return 0;
    state->rows = FM_XppStock_rawRows(table);
    const unsigned int empty = tab == facts.my_tab ? facts.my_empty_key : ~0u;
    state->visible = FM_XppMenu_visibleRows(table, state->rows, empty, state->status,
                                           state->visible_to_raw);
    state->tab = tab;
    return state;
}

void FM_XppStock_invalidateTabs(void)
{
    fm_xpp_stock_tab_state.tab = ~0u;
}

unsigned int FM_XppMenu_rowCount(unsigned int tab)
{
    const struct FM_XppStockTabState *state = tab_state(tab);
    if (state && state->visible) return state->visible;
    return FM_XppMenu_myEmpty(tab);
}

unsigned int FM_XppStock_tabRawCount(unsigned int tab)
{
    const struct FM_XppStockTabState *state = tab_state(tab);
    return state ? state->rows : 0;
}

unsigned int FM_XppStock_tabRawIndex(unsigned int tab, unsigned int visible)
{
    const struct FM_XppStockTabState *state = tab_state(tab);
    return state && visible < state->visible ? state->visible_to_raw[visible] : ~0u;
}

unsigned int FM_XppStock_tabVisibleIndex(unsigned int tab, unsigned int raw)
{
    const struct FM_XppStockTabState *state = tab_state(tab);
    if (state)
        for (unsigned int row = 0; row < state->visible; ++row)
            if (state->visible_to_raw[row] == raw) return row;
    return ~0u;
}

int FM_XppMenu_rowEnabled(unsigned int tab, unsigned int visible)
{
    const unsigned int raw = FM_XppStock_tabRawIndex(tab, visible);
    return raw == ~0u ? !visible && FM_XppMenu_myEmpty(tab) :
        fm_xpp_stock_tab_state.status[raw] != FM_XppMenu_DISABLED;
}

int FM_XppStock_visibleRow(unsigned int tab, unsigned int visible, struct Focal_Row *out)
{
    const unsigned int raw = FM_XppStock_tabRawIndex(tab, visible);
    if (raw == ~0u) {
        if (visible || !FM_XppMenu_myEmpty(tab)) return 0;
        const unsigned int caption = FM_XppMenu_mySetting(0, 0);
        if (!caption) return 0;
        memset(out, 0, sizeof *out);
        out->opens = 1;
        return FM_XppStock_rowText(caption, out->label.utf8);
    }
    const struct menu_table *table = FM_XppStock_tabTable(tab);
    if (!FM_XppStock_tabRow(table, tab, raw, out)) return 0;
    out->disabled = fm_xpp_stock_tab_state.status[raw] == FM_XppMenu_DISABLED;
    if (tab != facts.my_tab && host.row_custom) out->custom = host.row_custom(table, raw);
    return 1;
}

const struct menu_table *FM_XppMenu_rowSection(const struct menu_table *table,
                                             unsigned int raw)
{
    if (!table || table->id == facts.checklist_table || raw >= FM_XppStock_tableRows(table))
        return 0;
    const unsigned int key = table->rows[raw].key;
    if (xpp_menu_stock_row_has_opener(table, key) || xpp_menu_item_row_has_activate(key))
        return 0;
    const struct xpp_menu_item *item = xpp_menu_item_of_row_key(key);
    const struct menu_table *child = (const struct menu_table *)table->rows[raw].child;
    if (item && (item->page || item->open_page)) child = xpp_menu_item_page_table(item);
    if (!child || !child->rows || !child->resources) return 0;
    const enum xpp_menu_focal_table kind = xpp_menu_focal_table_kind(child);
    if (kind == XPP_MENU_FOCAL_PAGE) return child;
    if (kind != XPP_MENU_FOCAL_OTHER || FM_XppStock_stockScreen(child->id)) return 0;
    if (child->property == facts.section_property ||
        child->id == facts.reset_table || child->id == facts.checklist_table ||
        FM_XppStock_childKind(child, child->id) == FM_XPP_CHILD_SECTION)
        return child;
    return 0;
}

unsigned int FM_XppMenu_sectionRowState(const struct menu_table *table, unsigned int raw)
{
    return menucom_request(table->property, table->rows[raw].key) & 0xffu;
}

static const struct menu_table *row_choices(const struct menu_table *table, unsigned int raw)
{
    if (!table || table->id == facts.checklist_table || raw == ~0u) return 0;
    const unsigned int key = table->rows[raw].key;
    const struct menu_table *child = (const struct menu_table *)table->rows[raw].child;
    if (!child || xpp_menu_item_of_row_key(key) ||
        xpp_menu_stock_row_has_opener(table, key) ||
        FM_XppMenu_rowSection(table, raw))
        return 0;
    const enum FM_XppStockChild kind = FM_XppStock_childKind(child, child->id);
    /* A list stock previews is the body's own choice list when it runs the
     * preview transaction itself; a body without one leaves the row to
     * stock's own screen. */
    if (kind == FM_XPP_CHILD_STOCK_VALUES) return host.choice_preview ? child : 0;
    /* A scale the body runs on the shared slider is the same kind of choice
     * list: its options are the steps, its action a range. A body that
     * leaves a scale to its own screen (the live display adjustment) answers
     * no here, and the row stays a command. */
    if (kind == FM_XPP_CHILD_AXIS)
        return host.choice_range && host.choice_range(table, raw) ? child : 0;
    return kind == FM_XPP_CHILD_VALUES ? child : 0;
}

int FM_XppMenu_sectionChoices(const struct menu_table *table, unsigned int raw,
                             unsigned int *current)
{
    const struct menu_table *child = row_choices(table, raw);
    if (!child || !current) return child != 0;
    const unsigned int property = host.choice_property ?
        host.choice_property(table, child, raw) : child->property;
    return host.choice_open(child, property, current);
}

static const struct menu_table *tree_choices(unsigned int tab, unsigned int visible)
{
    const struct menu_table *table = FM_XppStock_tabTable(tab);
    return row_choices(table, FM_XppStock_tabRawIndex(tab, visible));
}

/* The row opens the body's own live picker (a wheel over the live image)
 * rather than a stock child table. */
static int live_choices(unsigned int tab, unsigned int visible, FM_MenuId *row)
{
    const FM_MenuId id = FM_XppMenu_rowId(tab, visible);
    if (!host.live_row || id == FM_MENU_NONE || !host.live_row(id)) return 0;
    if (row) *row = id;
    return 1;
}

int FM_XppMenu_hasChoices(unsigned int tab, unsigned int visible)
{
    return tree_choices(tab, visible) != 0 || live_choices(tab, visible, 0);
}

int FM_XppMenu_openChoices(unsigned int tab, unsigned int visible,
                          unsigned int *current)
{
    FM_MenuId row;
    live_list = 0;
    if (host.live_open && live_choices(tab, visible, &row)) {
        live_list = (unsigned char)host.live_open(row, current);
        return live_list;
    }
    const struct menu_table *child = tree_choices(tab, visible);
    return child && host.choice_open(child, child->property, current);
}

/* The native list may still need to materialize saved stock slots. */
int FM_XppMenu_myEmpty(unsigned int tab)
{
    return tab == facts.my_tab && facts.my_settings_table &&
        !(host.my_count && host.my_count()) && !FM_XppStock_tabUsedRows(tab);
}

unsigned int FM_XppMenu_mySetting(const struct menu_table **section, unsigned int *raw)
{
    return FM_XppStock_listTitle(facts.my_settings_table, section, raw);
}

unsigned int FM_XppMenu_tabCount(void) { return facts.tab_count; }
unsigned int FM_XppMenu_tabKey(unsigned int tab) { return tab < facts.tab_count ? facts.tabs[tab].key : XPP_MENU_ROW_END; }
int FM_XppMenu_tabOfKey(unsigned int key)
{
    for (unsigned int tab = 0; tab < facts.tab_count; ++tab)
        if (facts.tabs[tab].key == key) return (int)tab;
    return -1;
}
int FM_XppMenu_tabTitle(unsigned int tab, char *out, unsigned int capacity)
{
    const struct menu_table *table = FM_XppStock_tabTable(tab);
    if (!table || (tab != facts.my_tab && !FM_XppStock_rawRows(table))) return 0;
    const unsigned int resource = tab == facts.my_tab && facts.my_title ? facts.my_title :
        menu_row_resource(facts.tabs[tab].key, 0, facts.title_word);
    return host.stock_text(resource, out, capacity);
}
/* Menu pages show the current pictograms alone in the value column. A value
 * can have two, such as the stock image size and aspect ratio. A plus that
 * joins them stays: SHUTTER TYPE's "[MS]MECHANICAL+ [ES]ELECTRONIC" reads
 * "[MS]+[ES]", on one text line so that both sides are spaced alike. */
static void menu_value_artwork(struct Focal_Row *row)
{
    char *text = row->value.utf8;
    if (row->value_vector ||
        (row->value_icon_role && row->value_icon_role != FOCAL_ASSET_CHEVRON) ||
        (row->value_vector_role && row->value_vector_role != FOCAL_ASSET_CHEVRON)) {
        if (&Focalized_rowValueKeepsText && Focalized_rowValueKeepsText(row)) return;
        *text = '\0';
        return;
    }
    char *out = text;
    int plus = 0, joined = 0;
    for (const char *p = text; *p; ++p) {
        const unsigned int glyph = FM_XppStock_captionGlyph(p);
        if (glyph < 0xf000u || glyph > 0xf8ffu) {
            if (*p != ' ') plus = *p == '+';
            continue;
        }
        if (plus && (row->value_glyph || out != text)) {
            *out++ = '+';
            joined = 1;
        }
        memmove(out, p, 3);
        out += 3;
        p += 2;
        plus = 0;
    }
    if (row->value_glyph || out != text) *out = '\0';
    if (joined && row->value_glyph) {
        char first[5];
        const unsigned int length = x70_utf8_encode(first, row->value_glyph);
        const unsigned int rest = strlen(text) + 1u;
        if (length + rest > sizeof row->value.utf8) return;
        memmove(text + length, text, rest);
        memcpy(text, first, length);
        row->value_glyph = 0;
    }
}

/* "1080/59.94P" beside its picture reads "59.94P". */
static int keep_rate(struct Focal_Row *row)
{
    char *text = row->value.utf8;
    const char *slash = strchr(text, '/');
    if (!row->value_glyph || !slash) return 0;
    memmove(text, slash + 1, strlen(slash + 1) + 1u);
    return 1;
}

/* MOVIE MODE's choices differ only by frame rate within one picture size, so
 * the picture alone cannot name the value. */
static int picture_rate_value(unsigned int tab, unsigned int visible, struct Focal_Row *row)
{
    const unsigned int raw = FM_XppStock_tabRawIndex(tab, visible);
    const struct menu_table *table = FM_XppStock_tabTable(tab);
    if (!facts.picture_rate_property || !table || raw == ~0u) return 0;
    const struct menu_table *child = (const struct menu_table *)table->rows[raw].child;
    return child && child->property == facts.picture_rate_property && keep_rate(row);
}

int FM_XppMenu_rowRead(unsigned int tab, unsigned int row, struct Focal_Row *out)
{
    if (!FM_XppStock_visibleRow(tab, row, out)) return 0;
    if (!picture_rate_value(tab, row, out)) menu_value_artwork(out);
    out->value_max_width = facts.value_max_width;
    return 1;
}
unsigned int FM_XppMenu_choiceCount(void)
{
    return live_list ? host.live_count() : host.choice_count();
}
int FM_XppMenu_choiceRow(unsigned int option, struct Focal_Row *out)
{
    return live_list ? host.live_option(option, out) : host.choice_row(option, out);
}
int FM_XppMenu_choiceApply(unsigned int option)
{
    return live_list ? host.live_apply(host.live_key(option)) : host.choice_apply(option);
}
int FM_XppMenu_choicePreview(unsigned int key)
{
    if (live_list) return host.live_preview(key);
    return host.choice_preview ? host.choice_preview(key) : 0;
}
/* The open list is a scale: its steps are a range, shown on the shared
 * slider rather than a menu list. */
int FM_XppMenu_choiceIsRange(void)
{
    return !live_list && host.choice_is_range ? host.choice_is_range() : 0;
}

/* The open list is the body's live picker: close it with its row. */
void FM_XppMenu_leaveChoices(void)
{
    if (!live_list) return;
    live_list = 0;
    if (host.live_close) host.live_close();
}

unsigned int FM_XppMenu_choiceKey(unsigned int option)
{
    return live_list ? host.live_key(option) : host.choice_key(option);
}
unsigned int FM_XppMenu_rowKey(unsigned int tab, unsigned int row)
{
    const struct menu_table *table = FM_XppStock_tabTable(tab);
    unsigned int raw = FM_XppStock_tabRawIndex(tab, row);
    if (table && raw != ~0u) return table->rows[raw].key;
    return !row && FM_XppMenu_myEmpty(tab) ? facts.my_empty_key : XPP_MENU_ROW_END;
}

unsigned int FM_XppStock_tabStaticRaw(unsigned int tab, unsigned int row)
{
    const struct menu_table *table = FM_XppStock_tabTable(tab);
    unsigned int raw, count;
    int my = tab == facts.my_tab;
    if (!table) return ~0u;
    count = FM_XppStock_rawRows(table);
    for (raw = 0; raw < count; ++raw)
        if (FM_XppStock_slotUsed(my, table, raw) && !row--) return raw;
    return ~0u;
}

unsigned int FM_XppStock_tabUsedRows(unsigned int tab)
{
    const struct menu_table *table = FM_XppStock_tabTable(tab);
    unsigned int raw, count, used = 0;
    if (!table) return 0;
    count = FM_XppStock_rawRows(table);
    for (raw = 0; raw < count; ++raw)
        used += (unsigned int)FM_XppStock_slotUsed(tab == facts.my_tab, table, raw);
    return used;
}

int FM_XppStock_tabOfListRow(const void *list, unsigned int row)
{
    const struct menu_table *table = list;
    unsigned int index, tab;
    const void *child;
    if (!table || !table->rows) return -1;
    for (index = 0; index < row; ++index)
        if ((unsigned int)table->rows[index].key == XPP_MENU_ROW_END) return -1;
    if ((unsigned int)table->rows[row].key == XPP_MENU_ROW_END) return -1;
    child = (const void *)table->rows[row].child;
    for (tab = 0; tab < facts.tab_count; ++tab)
        if (child && (child == (const void *)FM_XppStock_tabTable(tab) ||
            (tab == facts.my_tab && child == menu_table_by_key(facts.tabs[tab].key))))
            return (int)tab;
    return -1;
}

unsigned int FM_XppStock_setting(const struct menu_table *table, unsigned int raw)
{
    if (!table) return 0;
    const struct menu_table *child = (const struct menu_table *)table->rows[raw].child;
    return child ? child->property : 0;
}
