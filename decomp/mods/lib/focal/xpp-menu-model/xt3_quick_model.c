/* The X-T3 5.11 stock Q menu as data: for slot 0..15 stock builds a tile (quick_tiles_build)
 * from value = setp_get(0x241 + slot); item = conv_lookup(9, value, 1, 0); the popup table
 * menu_row_child_by_key(3, item, &row) of QUICK_SELECTABLE_TBL. The popup's header property is
 * the setting and every record of it carries the setting's label (word 0, led by the setting's
 * font icon; the values are icons). The value captions are the stock menu's: the setting's stock
 * menu row gives the choices, so a setting only the Q menu offers is not enumerated. LCD
 * brightness is the exception: its choices are the popup's own keys, captioned by the stock SET UP
 * LCD BRIGHTNESS row and applied without the stock availability table (see brightness_tile). */
#include "focal_xt3_menu_model.h"
#include "focal_xt3_quick_model.h"
#include "xpp_menu_lists.h"
#include "quick_slot_set.h"
#include <string.h>

/* The UI_MENUCOM item of a first tile that stock's Q screen does not read from a slot; 0 on a body
 * whose every tile is its slot's (the X-T3). The X-S10 3.11's tile builder (0x020ea28c) gives tile 0
 * item 0x59, the popup QUICKMENU_SP_TBL of UI_SETP_REC_M_MODE_QMENU (0x3c4: the shooting mode, the
 * scene position or the filter the mode dial selects), and reads the slot properties from the second
 * tile on. The first slot of each of its slot sets stores function 89 (NONE), and its EDIT/SAVE
 * QUICK MENU screen draws no first tile and does not move its cursor there (stock boot on the
 * emulator, 2026-12-22). */
#ifndef FOCAL_XT3_QUICK_FIRST_TILE_ITEM
#define FOCAL_XT3_QUICK_FIRST_TILE_ITEM 0
#endif

enum {
    QUICK_SLOT_PROPERTY = FOCAL_XP4_PROPERTY_QUICK_SLOT,
    QUICK_SELECTABLE_KEY = FOCAL_XP4_QUICK_SELECTABLE_KEY,
    QUICK_FIRST_TILE_ITEM = FOCAL_XT3_QUICK_FIRST_TILE_ITEM,
    QUICK_CONV_PROPERTY = 9,
    POPUP_LABEL_WORD = 0,
    LIST_LABEL_WORD = 0, /* the caption of a row of stock's EDIT/SAVE QUICK MENU function list */
    LIST_ICON_WORD = 4,  /* its artwork, a stock icon id (0xff0009b3 ..) */
    POPUP_BADGE_WORD = 3,
    POPUP_VALUE_WORD = 4,
    XT3_XPP_ICON_FIRST = 0xcdc, /* icon ids from here are xpp_icon_table's (lib/films/icon-choice/xt3-511 STOCK_LAST) */
    /* The property whose popup is not a value list: touch mode. */
    PROPERTY_TOUCH = FOCAL_XP4_PROPERTY_TOUCH,
    /* Settings only the Q menu offers (no stock menu row): FACE/EYE DETECTION SETTING (5 popup
     * keys) and FLASH FUNCTION SETTING (the 7 static modes). */
    PROPERTY_FACE_DETECTION = FOCAL_XP4_PROPERTY_FACE_DETECTION,
    PROPERTY_FLASH_FUNCTION = FOCAL_XP4_PROPERTY_FLASH_FUNCTION,
    /* LCD/EVF brightness: the popup's property, and the property of the stock SET UP LCD
     * BRIGHTNESS row, which the popup keys write in LCD display mode. */
    PROPERTY_BRIGHTNESS = FOCAL_XP4_PROPERTY_BRIGHTNESS,
    /* IMAGE SIZE: the stock menu's picker gates each size on the current one, but stock's Q
     * popup commits any of its nine sizes through setparam with no availability table. */
    PROPERTY_IMAGE_SIZE = FOCAL_XP4_PROPERTY_IMAGE_SIZE,
    PROPERTY_SETUP_LCD_BRIGHTNESS = FOCAL_XP4_PROPERTY_SETUP_LCD_BRIGHTNESS,
    /* FLASH FUNCTION SETTING popup keys 0..2 set the 0x5d8 level; applied with no flash attached
     * they left the setting unchanged. Keys from 3 set the 0x5cd flash mode (key - 1), of which
     * stock takes two there (M and flash off). */
    FLASH_FIRST_MODE_KEY = 3,
    ROW_END = 0x7ffffffe, /* stock row-list end key */
    /* The rows of stock's own function list, counted in the firmware image by lib/menu's layout. */
    QUICK_LIST_STOCK_ROWS = XPP_STOCK_QUICK_ROWS,
    TABLE_ROWS = 128,
    POPUP_ROWS = 1024, /* above the longest popup: the X-T4's color temperatures, 751 */
    BRIGHTNESS_CAPTION_WORD = 1, /* the stock row's record word that points at its ASCII caption */
};

extern unsigned int setp_get(unsigned int property, unsigned int index);
extern unsigned int conv_lookup(unsigned int property, unsigned int value, unsigned int in,
                                unsigned int out);
extern struct menu_table *menu_row_child_by_key(unsigned int key, unsigned int row_key, int *row);
extern struct menu_table *menu_table_by_key(unsigned int key);
extern unsigned int setp_effective_get(unsigned int property);
extern int menucom_request(unsigned int property, unsigned int item);

/* Stock's row state (menucom_request) of a value: the stock menu dims a value it answers 2 for and
 * its list builder counts out one it answers 3 for (xt3_menu_model.c). */
enum { ITEM_DISABLED = 2, ITEM_HIDDEN = 3 };

/* The stock menu row (tab, row) that edits `property`; 1 when found. Q-only settings have none.
 * The join is kept in mod .bss across Q opens: a scan costs a row count per row. A hit is checked
 * with one row read and rescanned when stock's rows moved. A miss is kept only when the scan saw
 * every tab with rows. */
enum { JOIN_SLOTS = 32 };
static struct {
    unsigned short property;
    unsigned char tab, row, found, used;
} row_join[JOIN_SLOTS];

/* 1 when found; *complete is 1 when the scan saw every tab and each had rows. */
static int menu_row_scan(unsigned int property, unsigned int *tab, unsigned int *row, int *complete)
{
    unsigned int tabs = Focalized_xt3MenuTabCount();
    *complete = tabs != 0;
    for (*tab = 0; *tab < tabs; ++*tab) {
        unsigned int rows = Focalized_xt3MenuRowCount(*tab);
        if (!rows) *complete = 0;
        for (*row = 0; *row < rows; ++*row)
            if (Focalized_xt3MenuRowProperty(*tab, *row) == property) return 1;
    }
    return 0;
}

static int menu_row_of(unsigned int property, unsigned int *tab, unsigned int *row)
{
    unsigned int i, found;
    int complete;
    for (i = 0; i < JOIN_SLOTS && row_join[i].used; ++i)
        if (row_join[i].property == property) {
            if (!row_join[i].found) return 0;
            *tab = row_join[i].tab;
            *row = row_join[i].row;
            if (Focalized_xt3MenuRowProperty(*tab, *row) == property) return 1;
            break;
        }
    found = (unsigned int)menu_row_scan(property, tab, row, &complete);
    if ((found || complete) && i < JOIN_SLOTS && property <= 0xffffu && *tab <= 0xffu && *row <= 0xffu) {
        row_join[i].property = (unsigned short)property;
        row_join[i].tab = found ? (unsigned char)*tab : 0;
        row_join[i].row = found ? (unsigned char)*row : 0;
        row_join[i].found = (unsigned char)found;
        row_join[i].used = 1;
    }
    return (int)found;
}

/* Moves a leading private-use font icon (3 bytes of UTF-8) out of `title` into `*icon`. */
static void take_title_icon(char *title, unsigned int *icon)
{
    unsigned char *byte = (unsigned char *)title;
    if ((byte[0] & 0xf0u) != 0xe0u || (byte[1] & 0xc0u) != 0x80u || (byte[2] & 0xc0u) != 0x80u) return;
    *icon = ((byte[0] & 0x0fu) << 12) | ((byte[1] & 0x3fu) << 6) | (byte[2] & 0x3fu);
    if (*icon < 0xe000u) {
        *icon = 0;
        return;
    }
    memmove(title, title + 3, strlen(title + 3) + 1);
}

/* The stock SET UP row that edits LCD brightness (a table of the SET UP sections), or 0. */
static const struct menu_table *setup_brightness_table(void)
{
    const struct menu_table *tab = menu_table_by_key(FOCALIZED_XT3_KEY_SET_UP);
    unsigned int section, row;
    if (!tab || !tab->rows) return 0;
    for (section = 0; section < TABLE_ROWS && (int)tab->rows[section].key != ROW_END; ++section) {
        const struct menu_table *group = (const struct menu_table *)tab->rows[section].child;
        if (!group || !group->rows) continue;
        for (row = 0; row < TABLE_ROWS && (int)group->rows[row].key != ROW_END; ++row) {
            const struct menu_table *setting = (const struct menu_table *)group->rows[row].child;
            if (setting && setting->rows && setting->resources &&
                    setting->property == PROPERTY_SETUP_LCD_BRIGHTNESS)
                return setting;
        }
    }
    return 0;
}

/* The stock caption (a signed number) of brightness key `key`, or 0 when the SET UP row has none. */
static const char *brightness_caption(const struct menu_table *setting, unsigned int key)
{
    unsigned int row;
    for (row = 0; row < TABLE_ROWS && (int)setting->rows[row].key != ROW_END; ++row)
        if ((unsigned int)setting->rows[row].key == key)
            return (const char *)(unsigned long)setting->resources[row].words[BRIGHTNESS_CAPTION_WORD];
    return 0;
}

/* LCD brightness: the choices are the popup's keys in popup order, with the captions of the stock
 * SET UP LCD BRIGHTNESS row; a popup key that row does not list has no stock caption and is left
 * out. Stock commits the popup's key through setparam without the availability table (it has no
 * entry for property 70), so the choices are ungated. 1 when the current key is among them. */
static int brightness_tile(const struct menu_table *popup, struct Focalized_Xt3QuickTile *out)
{
    const struct menu_table *setting = setup_brightness_table();
    struct Focalized_XppChoices *choices = &out->choices;
    unsigned int current = setp_effective_get(PROPERTY_BRIGHTNESS), row, length;
    if (!setting || !popup->rows) return 0;
    choices->property = PROPERTY_BRIGHTNESS;
    out->end_stop = 1; /* an ordered -5..+5 scale: stock's dial stops at its ends */
    for (row = 0; row < TABLE_ROWS && (int)popup->rows[row].key != ROW_END; ++row) {
        unsigned int key = (unsigned int)popup->rows[row].key;
        const char *caption = brightness_caption(setting, key);
        struct Focalized_XppChoice *choice;
        if (!caption || choices->count >= choices->capacity) continue;
        choice = &choices->choice[choices->count];
        choice->key = key;
        choice->property = PROPERTY_BRIGHTNESS;
        choice->allowed = 1;
        choice->availability = FOCALIZED_XPP_AVAILABILITY_UNGATED;
        if (key == current) {
            choices->current = choices->count;
            for (length = 0; caption[length] && length + 1 < sizeof out->value; ++length)
                out->value[length] = caption[length];
            out->value[length] = 0;
            out->enumerated = 1;
        }
        ++choices->count;
        ++choices->allowed_count;
    }
    return out->enumerated;
}

unsigned int Focalized_xt3QuickHeld(unsigned int property)
{
    const volatile unsigned char *custom =
        property == Focal_xt3QuickCustomProperty() ? Focal_xt3QuickCustomHeld() : 0;
    unsigned int key;
    if (custom) return *custom;
    return Focal_xt3QuickMovieHeld(property, &key) ? key : setp_effective_get(property);
}

/* FOCAL_XP4_CUSTOM_SETTING_HELD: 1 where stock keeps the held custom setting and BASE's values apart from
 * the stored selection (the X-T3's custom_setting_held and custom_setting_base). 0 on the X-T4 2.12, which keeps
 * them for each position (Focal_xt3QuickCustomHeld), on the X-S10 3.11, whose Q open stores neither (0x020ea958
 * operation 1), and on the X-E4 2.01, where neither is located: their tile shows the stored selection. */
enum { CUSTOM_SETTING_BASE = 7 };
#if !FOCAL_XP4_CUSTOM_SETTING_HELD
void Focalized_xt3QuickHoldBase(void)
{
    volatile unsigned char *selected = Focal_xt3QuickCustomHeld();
    if (!selected) return;
    /* The position in use has its selection and the last one confirmed; the other position's stay. */
    selected[0] = selected[1] = CUSTOM_SETTING_BASE;
    Focal_xt3QuickCustomBaseCopy();
}

static unsigned int held_key(unsigned int property) { return Focalized_xt3QuickHeld(property); }
#else
extern volatile unsigned char custom_setting_held, custom_setting_held_at_open;
extern void custom_setting_base(unsigned int operation, unsigned int property);
enum { BASE_KEEP_ALL = 1 };

/* Stock's open also reads the seven custom settings' saved records again, for the red dot its own
 * popup draws on a changed one; recall does not use that copy. */
void Focalized_xt3QuickHoldBase(void)
{
    custom_setting_held = custom_setting_held_at_open = CUSTOM_SETTING_BASE;
    custom_setting_base(BASE_KEEP_ALL, 0);
}

/* The stored SELECT CUSTOM SETTING outlives the Q menu that chose it; the held one is what stock's
 * tile shows. */
static unsigned int held_key(unsigned int property)
{
    return property == Focal_xt3QuickCustomProperty() ? custom_setting_held : setp_effective_get(property);
}
#endif

/* The words of popup row `key` of a worded tile. */
static void popup_words(const struct menu_table *popup, unsigned int worded, unsigned int key, char *out,
                        unsigned int capacity)
{
    unsigned int length = 0, row, unit = 1;
    if (worded == FOCAL_XT3_QUICK_NUMBER) {
        while (key / unit >= 10u) unit *= 10u;
        for (; unit && length + 1u < capacity; unit /= 10u) out[length++] = (char)('0' + key / unit % 10u);
    } else {
        for (row = 0; row < POPUP_ROWS && (int)popup->rows[row].key != ROW_END; ++row)
            if ((unsigned int)popup->rows[row].key == key) {
                const char *text = (const char *)(unsigned long)popup->resources[row].words[POPUP_VALUE_WORD];
                for (; text && text[length] && length + 1u < capacity; ++length) out[length] = text[length];
                break;
            }
    }
    out[length] = 0;
}

int Focalized_xt3QuickChoiceText(const struct Focalized_Xt3QuickTile *tile, unsigned int index, char *out,
                                 unsigned int capacity)
{
    const struct menu_table *popup;
    int popup_row = 0;
    if (index >= tile->choices.count || !capacity) return 0;
    if (!tile->worded) return Focalized_xt3MenuChoiceText(&tile->choices.choice[index], out, capacity);
    popup = menu_row_child_by_key(QUICK_SELECTABLE_KEY, tile->item, &popup_row);
    out[0] = 0;
    if (popup && popup->rows && popup->resources)
        popup_words(popup, tile->worded, tile->choices.choice[index].key, out, capacity);
    return out[0] != 0;
}

/* A setting with no stock menu row (SELECT CUSTOM SETTING, FACE/EYE DETECTION SETTING, FLASH
 * FUNCTION SETTING): the choices are the popup's keys in popup order, the values the setting
 * holds; stock's Q steps them with the dial (the custom setting is recalled through
 * setp_apply_row). The tile shows the popup's value art, so it has no caption. Ungated by the stock
 * availability table, which has no entry for the property; stock's row state gates each key. 1 when
 * the held value is among them. */
static int popup_keys_tile(const struct menu_table *popup, unsigned int property,
                           struct Focalized_Xt3QuickTile *out)
{
    struct Focalized_XppChoices *choices = &out->choices;
    unsigned int current = held_key(property), rows = 0, first = 0, at, row;
    int state;
    if (!popup->rows) return 0;
    choices->property = property;
    /* A popup longer than the record is read around the held row, as a ring: the dial wraps in stock's as well. */
    for (; rows < POPUP_ROWS && (int)popup->rows[rows].key != ROW_END; ++rows)
        if ((unsigned int)popup->rows[rows].key == current) first = rows;
    first = rows > choices->capacity ? (first + rows - choices->capacity / 2u) % rows : 0;
    out->read_back = property == PROPERTY_FLASH_FUNCTION;
    for (at = 0; at < rows; ++at) {
        struct Focalized_XppChoice *choice;
        row = (first + at) % rows;
        if (choices->count >= choices->capacity) break;
        if (property == PROPERTY_FLASH_FUNCTION && (unsigned int)popup->rows[row].key < FLASH_FIRST_MODE_KEY)
            continue;
        /* The popup's keys go through stock's row state as the stock menu's values do: a key stock
         * counts out is not listed, one it disables is drawn dimmed (the held key stays either way).
         * With no flash unit the X-S10 3.11 counts out MULTI and COMMANDER and keeps M and flash
         * off, the two its apply takes (observed on the emulated camera in M). */
        state = Focalized_xppRowState(property, (unsigned int)popup->rows[row].key);
        if (state == ITEM_HIDDEN && (unsigned int)popup->rows[row].key != current) continue;
        choice = &choices->choice[choices->count];
        choice->key = (unsigned int)popup->rows[row].key;
        choice->property = property;
        choice->allowed = state != ITEM_DISABLED || choice->key == current;
        choice->availability = FOCALIZED_XPP_AVAILABILITY_UNGATED;
        if (choice->key == current) {
            choices->current = choices->count;
            out->enumerated = 1;
        }
        choices->allowed_count += choice->allowed != 0;
        ++choices->count;
    }
    /* A held value the popup does not list (the flash tile with no flash unit) is listed all the
     * same with none current, as the stock menu's unheld picker, so Q's band still opens. With no
     * value to pick either, the tile is dimmed. */
    if (choices->allowed_count && !out->enumerated) {
        choices->current = choices->count;
        out->enumerated = 1;
    }
    return out->enumerated;
}

/* A mod's row has the record of the stock row it stands on (lib/menu-stock-choices), with that row's
 * value art unless the mod drew its own. 1 when the value art of row `row` is such a copy: it shows
 * another setting, so the value is left to its caption. */
static int copied_value_art(const struct menu_table *popup, unsigned int row)
{
    unsigned int key = (unsigned int)popup->rows[row].key, stock = Focalized_xppStockKey(popup->property, key);
    unsigned int other, stock_value = 0;
    if (stock == key) return 0;
    for (other = 0; other < POPUP_ROWS && (int)popup->rows[other].key != ROW_END; ++other)
        if ((unsigned int)popup->rows[other].key == stock)
            stock_value = popup->resources[other].words[POPUP_VALUE_WORD];
    return popup->resources[row].words[POPUP_VALUE_WORD] == stock_value;
}

/* Each choice's badge and value icon ids, from the popup record of its key; a key the popup lacks
 * leaves both 0. A copied value art is left out; the badge stays, as on the tile. */
static void read_choice_art(const struct menu_table *popup, struct Focalized_Xt3QuickTile *out)
{
    unsigned int index, row;
    for (index = 0; index < out->choices.count && index < FOCALIZED_XT3_QUICK_CHOICES; ++index)
        for (row = 0; row < POPUP_ROWS && (int)popup->rows[row].key != ROW_END; ++row)
            if ((unsigned int)popup->rows[row].key == out->choices.choice[index].key) {
                out->choice_icon[index][1] =
                    out->worded || copied_value_art(popup, row) ? 0 : popup->resources[row].words[POPUP_VALUE_WORD];
                /* An added film's row (lib/menu-stock-choices) copies a stock film's record and puts
                 * its own whole 80x48 art (an xpp icon, past stock's ids) in the value word; the
                 * copied badge would draw a second film frame over it. */
                out->choice_icon[index][0] = (out->choice_icon[index][1] & 0xffffffu) >= XT3_XPP_ICON_FIRST ? 0 :
                                             popup->resources[row].words[POPUP_BADGE_WORD];
                break;
            }
}

/* Reads the popup record of `key`. 0 when the popup has no such row. A copied value art is left out;
 * the badge stays, for the caption to stand beside. */
static int read_value_art(const struct menu_table *popup, unsigned int key, struct Focalized_Xt3QuickTile *out)
{
    unsigned int row;
    for (row = 0; row < POPUP_ROWS && (int)popup->rows[row].key != ROW_END; ++row)
        if ((unsigned int)popup->rows[row].key == key) {
            out->badge_icon = popup->resources[row].words[POPUP_BADGE_WORD];
            out->mod_value = !out->worded && copied_value_art(popup, row);
            out->value_icon = out->worded || out->mod_value ? 0 : popup->resources[row].words[POPUP_VALUE_WORD];
            return 1;
        }
    out->mod_value = 0;
    out->value_icon = 0;
    return 0;
}

/* Reads the label id and, from the popup record of the value the setting holds, the badge and
 * value icon ids. The current key is the enumerated choice's, else the setting's effective value
 * (the flash, face and brightness tiles). A key the popup lacks leaves both ids 0. */
static void read_art(const struct menu_table *popup, struct Focalized_Xt3QuickTile *out)
{
    unsigned int held;
    if (!popup->resources || !popup->rows) return;
    read_choice_art(popup, out);
    out->label_message = popup->resources[0].words[POPUP_LABEL_WORD];
    held = setp_effective_get(popup->property);
    /* The choice's key is the stock menu's and a popup can key its rows otherwise (face detection,
     * flash): the setting's effective value is the popup's own key. */
    if (out->choices.current < out->choices.count &&
        read_value_art(popup, out->choices.choice[out->choices.current].key, out)) return;
    if (read_value_art(popup, held, out) || out->choices.count) return;
    /* A setting stock disables whole can hold none of its values: AF MODE on the X-T4 in manual focus. The tile
     * shows the row stock's menu list shows then, or the popup's first. A fixed tile (the X-S10's shooting mode)
     * shows no art for a mode its popup does not list. */
    if (out->fixed) return;
    held = Focalized_xppListedKey(out->choices.table ? out->choices.table : popup->index, popup->property);
    if (!read_value_art(popup, held, out)) (void)read_value_art(popup, (unsigned int)popup->rows[0].key, out);
}

/* The slot set stock's Q screen shows: its first slot property and its tile count, as the body's
 * Focalized_xt3QuickSlotSet names them (quick_slot_set.h). */
static unsigned int quick_slots(unsigned int *first_property)
{
    unsigned int tiles;
    *first_property = QUICK_SLOT_PROPERTY;
    tiles = Focalized_xt3QuickSlotSet(first_property);
    return tiles < FOCALIZED_XT3_QUICK_TILES ? tiles : FOCALIZED_XT3_QUICK_TILES;
}

unsigned int Focalized_xt3QuickTileCount(void)
{
    unsigned int first;
    return quick_slots(&first);
}

/* The item stock's Q screen gives tile `slot` without reading its slot, or 0. */
static unsigned int fixed_item(unsigned int slot)
{
    return slot ? 0 : QUICK_FIRST_TILE_ITEM;
}

/* A fixed tile shows what stock's shows: the label and the art of the popup row whose key the
 * popup's property holds. The X-S10's shooting mode popup labels its rows by group: SHOOTING MODE
 * for P, S, A, M and AUTO, SCENE POSITION for the scenes, FILTER for the filters. It lists no
 * choices: stock steps the scene or the filter there with the command dial, and the popup's apply
 * has not been compared with stock's. */
static void fixed_tile(const struct menu_table *popup, struct Focalized_Xt3QuickTile *out)
{
    unsigned int held, row, label = 0;
    out->fixed = 1;
    if (!popup->rows || !popup->resources) return;
    held = setp_effective_get(popup->property);
    for (row = 0; row < TABLE_ROWS && (int)popup->rows[row].key != ROW_END; ++row)
        if ((unsigned int)popup->rows[row].key == held) {
            label = row;
            break;
        }
    read_art(popup, out);
    out->label_message = popup->resources[label].words[POPUP_LABEL_WORD];
    Focalized_xt3ResourceText(out->label_message, out->title, sizeof out->title);
    take_title_icon(out->title, &out->icon);
}

static int quick_tile(unsigned int slot, int brief, struct Focalized_Xt3QuickTile *out)
{
    const struct menu_table *popup;
    volatile unsigned char *custom;
    unsigned int item, tab = 0, row = 0, first;
    struct Focal_Row label;
    int popup_row = 0, has_row, named = 0, fixed;
    memset(out, 0, sizeof *out);
    Focalized_xppChoicesBind(&out->choices, out->rows, FOCALIZED_XT3_QUICK_CHOICES);
    if (slot >= quick_slots(&first)) return 0;
    out->slot = slot;
    out->function = setp_get(first + slot, 0);
    item = fixed_item(slot);
    fixed = item != 0;
    if (!fixed) item = Focal_xt3QuickMovieItem(conv_lookup(QUICK_CONV_PROPERTY, out->function, 1, 0));
    popup = menu_row_child_by_key(QUICK_SELECTABLE_KEY, item, &popup_row);
    if (!popup) return 0;
    out->item = item;
    out->property = popup->property;
    out->worded = Focal_xt3QuickWords(popup);
    custom = out->property == Focal_xt3QuickCustomProperty() ? Focal_xt3QuickCustomHeld() : 0;
    if (fixed) {
        fixed_tile(popup, out);
        return 1;
    }
    /* Every record of a popup carries the setting's label in word 0 (the values are icons). */
    if (popup->resources)
        Focalized_xt3ResourceText(popup->resources[0].words[POPUP_LABEL_WORD], out->title,
                                  sizeof out->title);
    take_title_icon(out->title, &out->icon);
    /* The popup's label can be a fragment (SELECT CUSTOM SETTING's reads "SELECT "), so a setting
     * with a stock menu row is titled by that row's label. */
    has_row = menu_row_of(out->property, &tab, &row);
    if (has_row) {
        /* Reading SELECT CUSTOM SETTING's row for its label sets stock's selection to the row its menu starts on (C1). */
        const unsigned int selected = custom ? *custom : 0;
        named = Focalized_xt3MenuRow(tab, row, &label);
        if (custom) *custom = (unsigned char)selected;
    }
    if (named && label.label.utf8[0]) {
        unsigned int icon = 0;
        memcpy(out->title, label.label.utf8, sizeof out->title);
        take_title_icon(out->title, &icon);
        if (icon) out->icon = icon;
    }
    if (brief) Focalized_xppRowStatesBrief(custom ? *custom : Focalized_xppShownKey(out->property));
    if (out->property == PROPERTY_BRIGHTNESS) {
        if (!brightness_tile(popup, out)) Focalized_xppChoicesBind(&out->choices, out->rows, FOCALIZED_XT3_QUICK_CHOICES);
        read_art(popup, out);
        return 1;
    }
    if (out->property == Focal_xt3QuickCustomProperty() || out->property == PROPERTY_FACE_DETECTION ||
            Focal_xt3QuickIsMoviePopupProperty(out->property) ||
            out->property == PROPERTY_FLASH_FUNCTION) {
        if (!popup_keys_tile(popup, out->property, out)) Focalized_xppChoicesBind(&out->choices, out->rows, FOCALIZED_XT3_QUICK_CHOICES);
        read_art(popup, out);
        if (out->worded)
            popup_words(popup, out->worded, Focalized_xt3QuickHeld(out->property), out->value, sizeof out->value);
        return 1;
    }
    if (out->property == PROPERTY_TOUCH) {
        read_art(popup, out);
        return 1;
    }
    /* The value captions are the stock menu's: the choices come from the stock row of the same
     * setting, in the stock menu's own value keys. A mod can hide that row (TONE CURVE stands for
     * HIGHLIGHT TONE and SHADOW TONE); the setting keeps its tile and its choices. */
    if (has_row ? Focalized_xt3MenuChoices(tab, 0, 0, row, &out->choices)
                : Focalized_xt3HiddenChoices(out->property, &out->choices)) {
        out->enumerated = 1;
        /* The Q popup commits every one of its sizes (see PROPERTY_IMAGE_SIZE). */
        if (out->property == PROPERTY_IMAGE_SIZE) {
            unsigned int index;
            out->read_back = 1; /* stock leaves the size alone (or snaps it) when the aspect excludes a choice */
            out->choices.allowed_count = 0;
            for (index = 0; index < out->choices.count; ++index) {
                out->choices.choice[index].allowed = 1;
                out->choices.choice[index].availability = FOCALIZED_XPP_AVAILABILITY_UNGATED;
                ++out->choices.allowed_count;
            }
        }
        Focalized_xt3MenuChoiceText(&out->choices.choice[out->choices.current], out->value,
                                    sizeof out->value);
    }
    /* No stock row lists the values (tone-curve hides the HIGHLIGHT and SHADOW TONE rows, a row
     * whose values stock disables): the popup's own keys, as stock's Q band lists them. The tile
     * keeps its popup art for a caption; the apply asks stock's row state (menucom). */
    if (!out->enumerated) {
        const unsigned int table = out->choices.table;
        Focalized_xppChoicesBind(&out->choices, out->rows, FOCALIZED_XT3_QUICK_CHOICES);
        if (!popup_keys_tile(popup, out->property, out)) {
            Focalized_xppChoicesBind(&out->choices, out->rows, FOCALIZED_XT3_QUICK_CHOICES);
            out->choices.table = table; /* read_art asks it */
        }
    }
    read_art(popup, out);
    return 1;
}

/* In the movie position stock's Q dims a tile whose setting something else holds, and its dial does nothing there: S.S.
 * and ISO without MOVIE OPTIMIZED CONTROL, the color temperature while WHITE BALANCE is not K. Its row state of the
 * tile's own item says so. The still pictures' tiles are dimmed by their values alone. */
static void movie_tile_state(struct Focalized_Xt3QuickTile *out)
{
    int state;
    if (!out->item || !Focal_xt3QuickMovieList()) return;
    state = menucom_request(QUICK_CONV_PROPERTY, out->item);
    if (state == ITEM_DISABLED || state == ITEM_HIDDEN || Focal_xt3QuickMovieFixed(out->property)) out->enumerated = 0;
}

/* A tile finds its stock menu row by walking every tab's rows; the walk asks stock which rows its
 * list builder counts out once per table instead of once per row visited. */
int Focalized_xt3QuickTile(unsigned int slot, struct Focalized_Xt3QuickTile *out)
{
    int found;
    Focalized_xppRowMasksBegin();
    found = quick_tile(slot, 0, out);
    if (found) movie_tile_state(out);
    Focalized_xppRowMasksEnd();
    return found;
}

int Focalized_xt3QuickTileBrief(unsigned int slot, struct Focalized_Xt3QuickTile *out)
{
    int found;
    Focalized_xppRowMasksBegin();
    found = quick_tile(slot, 1, out);
    Focalized_xppRowStatesBriefEnd();
    if (found) movie_tile_state(out);
    Focalized_xppRowMasksEnd();
    return found;
}


/* Stock's own EDIT/SAVE QUICK MENU function list (RECMENU_QMENU_SELECT1_TBL): the functions a tile
 * can hold, in stock's order, with stock's captions. Its header property is the first slot's; stock's
 * getter and applier of that property work on one tile of the slot set, which each reads from its
 * own place in stock's UI state: the applier from the edited-slot byte
 * (menu_layout.ui_info.quick_slot), the getter from a word (quick_tile). A row key is a row
 * of the slot properties' conversion table, whose word 0 is the function id a slot stores. The list
 * of selectable functions (property 9's table) is keyed otherwise and also holds functions no slot
 * can store (the movie variants), so it is not the list a tile is assigned from.
 *
 * Only stock's own rows are offered. lib/menu appends a row for each of its entries (ASPECT RATIO,
 * HALATION, a film, ...) after them, for stock's own edit screen, and this model has no tile for an
 * entry: a tile is read from the slot of the set in use, lib/menu keeps an entry's tile as a bit of
 * the 16 tile set only, and an entry's values do not apply through lib/stock-settings/xp4 (their
 * property is past the stock getter's bound). Chosen here, an entry's row showed no tile, and on
 * the X-S10 3.11 with 12 tiles lib/menu handed stock's applier the function the 16 tile set holds at
 * that tile, which stock stored in the 12 tile set: SELF-TIMER on tile 9 became HIGHLIGHT TONE
 * (bank 0 byte 0x223, 43 to 9; emulator, 2026-12-22). */
extern char quick_menu_item_table[];

static const struct menu_table *quick_function_list(void)
{
    const struct menu_table *movie = Focal_xt3QuickMovieList();
    return movie ? movie : (const struct menu_table *)quick_menu_item_table;
}

/* The word the getter reads (menu_layout.ui_info.quick_tile). A body that has not located it has a
 * null pointer there and lists no function: the getter would answer for another tile, and the checked
 * apply would take that answer for a failed write and store the old function again. */
static volatile unsigned int *quick_tile_word(void)
{
    return XPP_UI_INFO_QUICK_TILE;
}

/* Names `slot` as the tile stock's getter and applier of the function list's property work on, for
 * the length of one call of either. The earlier names go to `was`. */
static void quick_tile_name(unsigned int slot, unsigned int was[2])
{
    was[0] = *XPP_UI_INFO_QUICK_SLOT;
    was[1] = *quick_tile_word();
    *XPP_UI_INFO_QUICK_SLOT = (unsigned char)slot;
    *quick_tile_word() = slot;
}

static void quick_tile_restore(const unsigned int was[2])
{
    *XPP_UI_INFO_QUICK_SLOT = (unsigned char)was[0];
    *quick_tile_word() = was[1];
}

int Focalized_xt3QuickAssignable(unsigned int slot)
{
    return slot < Focalized_xt3QuickTileCount() && !fixed_item(slot);
}

unsigned int Focalized_xt3QuickAssignCount(void)
{
    const struct menu_table *list = quick_function_list();
    unsigned int row = 0;
    if (!quick_tile_word() || !list->rows || !list->resources) return 0;
    while (row < QUICK_LIST_STOCK_ROWS && (int)list->rows[row].key != ROW_END) ++row;
    return row;
}

int Focalized_xt3QuickAssignOption(unsigned int index, char *title, unsigned int cap, unsigned int *icon)
{
    const struct menu_table *list = quick_function_list();
    unsigned int lead;
    if (!title || !cap) return 0;
    if (index >= Focalized_xt3QuickAssignCount()) return 0;
    title[0] = 0;
    Focalized_xt3ResourceText(list->resources[index].words[LIST_LABEL_WORD], title, cap);
    take_title_icon(title, &lead); /* every label leads with the same Q glyph */
    if (icon) *icon = list->resources[index].words[LIST_ICON_WORD];
    return title[0] != 0;
}

unsigned int Focalized_xt3QuickAssignCurrent(unsigned int slot)
{
    const struct menu_table *list = quick_function_list();
    unsigned int count = Focalized_xt3QuickAssignCount(), i, key, was[2];
    if (!count || !Focalized_xt3QuickAssignable(slot)) return count;
    quick_tile_name(slot, was);
    key = Focalized_xppShownKey(list->property);
    quick_tile_restore(was);
    for (i = 0; i < count; ++i)
        if ((unsigned int)list->rows[i].key == key) return i;
    return count;
}

int Focalized_xt3QuickAssignApply(unsigned int slot, unsigned int index)
{
    const struct menu_table *list = quick_function_list();
    unsigned int was[2];
    int applied;
    if (!Focalized_xt3QuickAssignable(slot)) return 0;
    if (index >= Focalized_xt3QuickAssignCount()) return 0;
    quick_tile_name(slot, was);
    applied = Focalized_xppKeyApply(list->property, (unsigned int)list->rows[index].key);
    quick_tile_restore(was);
    return applied;
}
