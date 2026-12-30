/* The stock keyboard over the card that opened it, on the bodies whose
 * native keyboard generate_stock_keyboard.py binds (X-E2 4.11, X-E2S 1.11, X-T10 1.31, X100T 1.11).
 * The renderer borrows the stock grid and navigation table; text and
 * callbacks live in the shared FM_TextEntry session. */
#include <string.h>
#include "x70mod.h"
#include "api.h"
#include "x70_menu.h"
#include "x70_text.h"
#include "x70_resources.h"
#include "text_entry_stock.h"
#include "fm_event_rows.h"
#include "stock_keyboard.generated.h"

#include "ui/menus/text_keyboard_views.h"
#include "ui/menus/selection_panel_views.h"
#include "ui/menus/menu_cache.h"

enum { PAGE_COUNT = 3, KEY_COUNT = 43, TEXT_CELLS = 24 };
struct stock_navigation_key { uint8_t neighbors[4]; int8_t character; };
struct stock_navigation_page { struct stock_navigation_key keys[KEY_COUNT]; };
extern const struct stock_navigation_page playback_text_key_pages[PAGE_COUNT];

X70_SHARED struct FM_TextEntryNativeState FM_TextEntry_nativeState;
#define native FM_TextEntry_nativeState
static X70_SHARED struct x70_menu_node *owner;
static X70_SHARED unsigned int owner_row, native_scene;
static X70_SHARED unsigned short title_glyphs[FM_TEXT_ENTRY_TITLE];
static unsigned short *(*previous_catalog_offer)(unsigned int, int);

static int active(void)
{
    return READ(native.opened) && READ(FM_TextEntry_state.opened) &&
        !x70_menu_page_presenting() && !x70_menu_closing() &&
        READ(menu_cursor.active_1368) && READ(owner) == READ(menu_cursor.node_0) &&
        READ(owner_row) == READ(menu_cursor.start_8);
}

static int begin(const struct FM_TextEntryRequest *request)
{
    /* The stock grid has its own return label and no waiting presentation. */
    if ((request->waiting && request->waiting[0]) ||
        (request->action && strcmp(request->action, "OK")) ||
        !READ(menu_cursor.active_1368) || !READ(menu_cursor.node_0) || x70_menu_closing()) return 0;
    if (x70_text_encode_native(request->title, title_glyphs, FM_TEXT_ENTRY_TITLE - 1u) < 0) return 0;
    owner = READ(menu_cursor.node_0);
    owner_row = READ(menu_cursor.start_8);
    native = (struct FM_TextEntryNativeState){.opened = 1};
    return 1;
}

static void end(void) { WRITE(native.opened, 0); }

const struct FM_TextEntryStockKeyboard FM_TextEntry__stockKeyboard = {
    .begin = begin, .active = active, .end = end,
};

static uint8_t visible_first(unsigned int cursor)
{
    unsigned int first = READ(native.first);
    if (cursor < first) return (uint8_t)cursor;
    if (cursor - first >= TEXT_CELLS) return (uint8_t)(cursor - TEXT_CELLS + 1u);
    return (uint8_t)first;
}

static void press_key(void)
{
    unsigned int key = native.focus;
    if (key >= 39) {
        static const enum FM_TextEntryKeyKind actions[] = {
            FM_TEXT_ENTRY_KEY_CARET_LEFT, FM_TEXT_ENTRY_KEY_CARET_RIGHT,
            FM_TEXT_ENTRY_KEY_DELETE, FM_TEXT_ENTRY_KEY_RETURN,
        };
        FM_TextEntry__stockKey(actions[key - 39], 0);
    } else {
        int character = playback_text_key_pages[native.layout].keys[key].character;
        if (character >= 32 && character <= 126)
            FM_TextEntry__stockKey(FM_TEXT_ENTRY_KEY_CHARACTER, (char)character);
    }
}

static void move_focus(enum FM_TextEntryButton direction)
{
    uint8_t key = native.focus, page = native.layout;
    native.focus = playback_text_key_pages[page].keys[key].neighbors[direction];
    /* The left and right edges cycle stock's three layout pages. */
    if (direction == FM_TEXT_ENTRY_LEFT && (key == 0 || key == 13 || key == 26 || key == 39))
        native.layout = (page + PAGE_COUNT - 1u) % PAGE_COUNT;
    if (direction == FM_TEXT_ENTRY_RIGHT && (key == 12 || key == 25 || key == 38 || key == 42))
        native.layout = (page + 1u) % PAGE_COUNT;
    x70_menu_redraw();
}

/* The menu input hook owns release suppression after a key closes the
 * keyboard. Ignore OK and BACK repeats and use D-pad repeats for movement. */
int FM_TextEntry_nativeInput(unsigned int key, unsigned int phase)
{
    if (!READ(native.opened)) return -1;
    if (!active()) { FM_TextEntry_cancel(); return -1; }
    if (key >= 2 && key <= 5) {
        if (phase != X70_MENU_KEY_RELEASE) move_focus((enum FM_TextEntryButton)(key - 2u));
    } else if (key == 1 || key == 9) {
        if (phase == X70_MENU_KEY_PRESS) {
            if (key == 1) press_key();
            else FM_TextEntry_cancel();
        }
    } else return -1;
    return 0;
}

static unsigned short *title_offer(unsigned int resource, int variant)
{
    if (resource == FM_TEXT_ENTRY_TEXT_TITLE) return title_glyphs;
    return previous_catalog_offer ? previous_catalog_offer(resource, variant) : 0;
}

/* Stock's panel fonts and palette entries for this page. */
enum {
    FONT_TYPED_FOCUS = 0xd, FONT_FOCUS = 0xe, FONT_KEYS = 0xf, FONT_FRAME = 0x10,
    FONT_FIELD = 0x11, FONT_PANEL = 0x12,
    INK_TEXT = 0, INK_TYPED_FOCUS = 7, INK_PANEL = 0x6a, INK_FOCUS = 0x6b, INK_RETURN = 0x6c,
};
enum { TEXT_COLUMN = 6, TEXT_ROW = 5, RETURN_KEY = 41 };

static void ink(unsigned int color) { overlay_set_palette_components(color, 0xff, 0, 0); }

static void draw_text_key(const struct ov48u_password_key *key)
{
    overlay_set_grid_cursor_value(key->column, key->row, (unsigned int)key->text);
}

/* Returns 0 at the entry that ends a page's table. */
static int draw_key(const struct ov48u_password_key *key)
{
    enum { KEY_ICON = 2, KEY_ALTERNATE_ICON = 3, KEY_TEXT = 4, KEY_END = 5 };
    if (key->kind == KEY_TEXT) draw_text_key(key);
    else if (key->kind == KEY_ICON || key->kind == KEY_ALTERNATE_ICON)
        overlay_draw_grid_resource((int8_t)key->column, (int8_t)key->row,
                                   key->kind == KEY_ICON ? key->resource : key->alternate);
    return key->kind != KEY_END;
}

/* The focus frame of each key style: its artwork, and the columns of its two
 * ends relative to the key. A frame wider than three cells repeats its middle. */
static void draw_focus_frame(const struct ov48u_password_key *key)
{
    static const struct { const struct ov48u_password_frame *art; int8_t left, right; } shapes[] = {
        {&ov48u_password_frames[0], -1, 1}, {&ov48u_password_frames[1], -1, 1},
        {&ov48u_password_frames[2], -1, 1}, {&ov48u_password_alt_frames[0], 0, 2},
        {&ov48u_password_alt_frames[1], 0, 2}, {&ov48u_password_long_frame, -1, 16},
        {&ov48u_password_short_frame, -1, 3}, {&ov48u_password_short_frame, -1, 1},
    };
    if (key->style >= sizeof shapes / sizeof *shapes) return;
    const struct ov48u_password_frame *art = shapes[key->style].art;
    int left = (int8_t)key->column + shapes[key->style].left;
    int right = (int8_t)key->column + shapes[key->style].right;
    int row = (int8_t)key->row;
    overlay_draw_grid_resource(left, row, art->left);
    if (right - left == 2) overlay_draw_grid_resource(left + 1, row, art->middle);
    else overlay_fill_grid_rectangle(left + 1, right - 1, row, 1, 2, art->middle);
    overlay_draw_grid_resource(right, row, art->right);
}

static void draw_page(unsigned int page, unsigned int focus)
{
    const struct ov48u_password_key *keys = ov48u_password_layouts[page].keys;
    overlay_draw_grid_title(FM_TEXT_ENTRY_TEXT_TITLE, 0);
    overlay_select_panel_font(FONT_PANEL);
    overlay_fill_grid_cell_box(3, 2, 32, 19, 17, INK_PANEL, 0xff);
    overlay_draw_panel_frame_for_secondary_state();
    overlay_select_panel_font(FONT_FIELD);
    overlay_draw_grid_resource(4, 4, FM_TEXT_ENTRY_BITMAP_FIELD);
    ink(ov48u_password_bracket_color);
    overlay_draw_grid_resource(3, 10, FM_TEXT_ENTRY_BITMAP_LEFT);
    overlay_draw_grid_resource(32, 10, FM_TEXT_ENTRY_BITMAP_RIGHT);
    ink(INK_RETURN);
    draw_text_key(&keys[RETURN_KEY]);
    overlay_select_panel_font(FONT_KEYS);
    for (const struct ov48u_password_key *key = keys; draw_key(key); ++key) {}
    overlay_select_panel_font(FONT_FRAME);
    draw_focus_frame(&keys[focus]);
    overlay_select_panel_font(FONT_FOCUS);
    ink(INK_FOCUS);
    draw_key(&keys[focus]);
}

static void draw_text(unsigned int first, unsigned int cursor)
{
    char cells[TEXT_CELLS + 1] = {0}, focused[2] = {0};
    for (unsigned int cell = 0; cell < TEXT_CELLS; ++cell)
        cells[cell] = first + cell < FM_TextEntry_state.length ? FM_TextEntry_state.text[first + cell] : ' ';
    int column = TEXT_COLUMN + (int)(cursor - first);
    focused[0] = cells[cursor - first];
    overlay_select_panel_font(FONT_KEYS);
    ink(INK_TEXT);
    overlay_set_grid_text(TEXT_COLUMN, TEXT_ROW, cells);
    overlay_select_panel_font(FONT_FOCUS);
    ink(INK_TEXT);
    overlay_draw_grid_resource(column, TEXT_ROW, FM_TEXT_ENTRY_BITMAP_CURSOR);
    overlay_select_panel_font(FONT_TYPED_FOCUS);
    ink(INK_TYPED_FOCUS);
    overlay_set_grid_text(column, TEXT_ROW, focused);
}

static void draw_keyboard(void)
{
    unsigned int cursor = READ(FM_TextEntry_state.cursor);
    int font = ov48u_panel_font;
    draw_page(READ(native.layout), READ(native.focus));
    draw_text(visible_first(cursor), cursor);
    overlay_select_panel_font(FONT_KEYS);
    overlay_draw_resource_border_with_palette(FM_TEXT_ENTRY_TEXT_BORDER, 0);
    overlay_select_panel_font(font);
}

int FM_TextEntry_nativeDraw(void)
{
    if (!active()) return 0;
    int first = menu_cache.first, second = menu_cache.second;
    menu_cache.first = menu_cache.second = 0;
    previous_catalog_offer = x70_resources_catalog_offer;
    x70_resources_catalog_offer = title_offer;
    draw_keyboard();
    x70_resources_catalog_offer = previous_catalog_offer;
    menu_cache.first = first;
    menu_cache.second = second;
    return 1;
}

int FM_TextEntry_nativeRedraw(void)
{
    if (!active()) return 0;
    WRITE(native.first, visible_first(READ(FM_TextEntry_state.cursor)));
    ui_notify_record_event(FM_TEXT_ENTRY_COMMAND, 0);
    return 1;
}

unsigned int FM_TextEntry_nativeScene(unsigned int event)
{
    if (active() && (event == FUJIMOD_SCENE_CARD || event == FM_TEXT_ENTRY_SCENE)) {
        native_scene = 1;
        return FM_TEXT_ENTRY_SCENE;
    }
    if (native_scene) {
        native_scene = 0;
        if (event == FM_TEXT_ENTRY_SCENE) return FUJIMOD_SCENE_CARD;
    }
    return event;
}

static void keyboard_scene(void)
{
    if (!FM_TextEntry_nativeDraw()) overlay_draw_text_entry_keyboard();
}

FM_HOOK_WORD_AT(FM_EVENT_DRAW_SLOT_SOURCE(0x15e), FM_EVENT_DRAW_SLOT(FM_TEXT_ENTRY_SCENE),
                keyboard_scene, overlay_draw_text_entry_keyboard, FM_PHASE_OVERLAYS);
