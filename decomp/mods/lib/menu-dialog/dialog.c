#include "api.h"
#include "x70_menu.h"
#include "x70_dialog.h"
#include "fm_log.h"
#include "x70_text.h"
#include "x70_resources.h"
#include "x70_bitmaps.h"
#include "menu_scenes_target.h"
#include "menu_dialog_target.h"
#include "menu_text_target.h"
#include "ui/menus/menu_cache.h"
#include "ui/menus/parameters.h"
#include "ui/menus/ui_drawing.h"
#include "ui/render/ov48b_state.h"

extern void overlay_draw_grid_border(int first_column, int last_column, int row, int, int, int);

extern struct menu_cache_shared ui_menu_cache;

/* Resources: SETUP RESET title/question/second line; WRN_NOCARD_F.
 * Hook only substitutes text while this library calls the stock renderer.
 * No language catalog or supplementary table is replaced. */
#define TITLE FUJIMOD_DIALOG_TEXT_TITLE
#define QUESTION FUJIMOD_DIALOG_TEXT_QUESTION
#define SECOND_LINE FUJIMOD_DIALOG_TEXT_SECOND_LINE
#define NO_CARD FUJIMOD_DIALOG_TEXT_NO_CARD
/* Stock backup-completion panel: below the independently drawn title.
 * The stock panel helper accepts copied RAM text as well as catalog text. */
#define LIVE_NOTICE_BANK X70_MENU_BANK
extern unsigned int ov48u_panel_font;

static X70_SHARED char dialog_text[X70_DIALOG_LINE_MAX + 1];
static X70_SHARED char dialog_title[X70_DIALOG_TITLE_MAX + 1];
static X70_SHARED char dialog_line2[X70_DIALOG_LINE_MAX + 1];
static X70_SHARED unsigned int kind, selected, drawing;
static X70_SHARED char review_title[X70_DIALOG_REVIEW_TITLE_MAX + 1], review_buttons[2][24];
static X70_SHARED const struct x70_dialog_review_row *review_rows;
X70_SHARED struct x70_dialog_review_state x70_dialog_review_state;
X70_SHARED struct x70_dialog_message_state x70_dialog_message_state;
static X70_SHARED unsigned int review_return_scene;
#define REVIEW_VISIBLE 6u
static X70_SHARED void (*completion)(int);
static X70_SHARED struct x70_menu_node *owner;
static X70_SHARED unsigned int owner_row;
static X70_SHARED const struct x70_menu_item *presented_owner;
static X70_SHARED int tree_presented;
static X70_SHARED int (*tree_active)(void);
static X70_SHARED void (*tree_redraw)(void);
static X70_SHARED const void *live_owner;
static X70_SHARED enum x70_dialog_notice_style live_style;
/* UILIB pass marker: old consumers may still call draw after the new native
 * scene route. Do not queue the same template twice during migration. */
static X70_SHARED unsigned int native_drawn, native_scene, native_rendering;
static X70_SHARED unsigned short native_lines[3][X70_DIALOG_LINE_MAX + 1];
static X70_SHARED struct ov48b_resource_object *native_glyphs[3];
extern const unsigned int x70_dialog_card_backend __attribute__((weak));
extern unsigned int x70_menu_close_pending __attribute__((weak));
static int live_closing(void)
{
    return &x70_menu_close_pending && READ(x70_menu_close_pending);
}
void FM_MenuDialog_setPresenter(int (*active)(void), void (*redraw)(void))
{
    tree_active = active;
    tree_redraw = redraw;
}

static int tree_open(void) { return tree_active && tree_active(); }

static void redraw_dialog(int presented)
{
    if (!presented) x70_menu_redraw();
    /* The tree draws the dialog over a presented page too. */
    if (tree_open()) tree_redraw();
}

static int owns_dialog(void)
{
    const struct x70_menu_item *presented = READ(presented_owner);
    if (READ(live_owner)) return !READ(menu_cursor.active_1368) && !live_closing();
    if (READ(tree_presented)) return tree_open();
    if (presented)
        return x70_menu_page_presenting() && x70_menu_page_opener() == presented;
    return READ(menu_cursor.active_1368) && READ(owner) == READ(menu_cursor.node_0) &&
        READ(owner_row) == READ(menu_cursor.start_8);
}

int FM_MenuDialog_presenterOwnsInput(void)
{
    return READ(kind) && !READ(live_owner) && tree_open() && owns_dialog();
}

static int can_open(void)
{
    return !READ(kind) && (tree_open() || x70_menu_page_presenting() ||
        (READ(menu_cursor.node_0) && READ(menu_cursor.active_1368)));
}

/* Validate the whole string, copy its visible prefix, and mark a cut with
 * one dot. Do not publish kind until every supplied string is valid. */
static int copy_line(char *out, const char *text, unsigned int capacity, int required)
{
    unsigned int n;
    if (!text) { out[0] = 0; return !required; }
    for (n = 0; text[n]; ++n) {
        unsigned char c = text[n];
        if (c < 32 || c > 126) return 0;
        if (n < capacity) out[n] = c;
    }
    if (required && !n) return 0;
    if (n > capacity) { out[capacity - 1] = '.'; n = capacity; }
    out[n] = 0;
    return 1;
}

/* Queue stock's RESET presentation, not a redraw of the parent card. */
int x70_dialog_request_redraw(void)
{
    if (!&x70_dialog_card_backend || (READ(kind) != 1 && READ(kind) != 3) || READ(live_owner) ||
        READ(presented_owner) || READ(tree_presented) || live_closing() || !owns_dialog()) return 0;
    ui_notify_record_event(FUJIMOD_DIALOG_RESET_COMMAND, 0);
    return 1;
}

static int claim_dialog(unsigned int type, void (*done)(int), unsigned int initial)
{
    unsigned int line;
    for (line = 0; line < 3; ++line) WRITE(native_glyphs[line], 0);
    x70_text_encode_native(type == 1 ? dialog_title : dialog_text, native_lines[0], X70_DIALOG_LINE_MAX);
    x70_text_encode_native(type == 1 ? dialog_text : "", native_lines[1], X70_DIALOG_LINE_MAX);
    x70_text_encode_native(type == 1 ? dialog_line2 : "", native_lines[2], X70_DIALOG_LINE_MAX);
    WRITE(native_drawn, 0);
    WRITE(owner, READ(menu_cursor.node_0));
    WRITE(owner_row, READ(menu_cursor.start_8));
    WRITE(presented_owner, x70_menu_page_presenting() ? x70_menu_page_opener() : 0);
    WRITE(tree_presented, !READ(presented_owner) && tree_open());
    WRITE(completion, done);
    if (type == 3) WRITE(x70_dialog_review_state.selected_button, initial);
    else WRITE(selected, initial);
    WRITE(x70_dialog_review_state.active, type == 3);
    WRITE(x70_dialog_message_state.active, 0);
    if (type == 2) {
        WRITE(x70_dialog_message_state.owner, READ(owner));
        WRITE(x70_dialog_message_state.owner_row, READ(owner_row));
        WRITE(x70_dialog_message_state.text, dialog_text);
        WRITE(x70_dialog_message_state.active, 1);
    }
    WRITE(kind, type);
    FM_LOG(Dialog_Open, done, type, 0);
    redraw_dialog(READ(tree_presented));
    return 1;
}

static int open_dialog(const char *text, unsigned int type, void (*done)(int))
{
    unsigned int n;
    if (!can_open() || !text) return 0;
    for (n = 0; n <= X70_DIALOG_TEXT_MAX; ++n) {
        unsigned char c = text[n];
        if (!c) break;
        if (c < 32 || c > 126) return 0;
    }
    if (!n || n > X70_DIALOG_TEXT_MAX) return 0;
    copy_line(dialog_text, text, type == 1 ? X70_DIALOG_LINE_MAX : X70_DIALOG_TEXT_MAX, 1);
    if (type == 1) {
        copy_line(dialog_title, "CONFIRM", X70_DIALOG_TITLE_MAX, 1);
        dialog_line2[0] = 0;
    }
    return claim_dialog(type, done, 1);
}

int x70_dialog_confirm(const char *text, void (*done)(int))
{
    if (!done) return 0;
    return open_dialog(text, 1, done);
}

int x70_dialog_confirm2(const char *title, const char *line1, const char *line2, void (*done)(int))
{
    if (!done || !can_open()) return 0;
    if (!copy_line(dialog_title, title, X70_DIALOG_TITLE_MAX, 1) ||
        !copy_line(dialog_text, line1, X70_DIALOG_LINE_MAX, 1) ||
        !copy_line(dialog_line2, line2, X70_DIALOG_LINE_MAX, 0)) return 0;
    return claim_dialog(1, done, 1);
}

int x70_dialog_message(const char *text)
{
    return open_dialog(text, 2, 0);
}

int x70_dialog_review(const char *title, const struct x70_dialog_review_row *rows,
                       unsigned int count, const char *const buttons[2],
                       unsigned int initial_button, void (*done)(int))
{
    unsigned int i;
    if (!done || !can_open() || !rows || !count || count > X70_DIALOG_REVIEW_ROWS ||
        !buttons || initial_button > 1 || !title) return 0;
    for (i = 0; title[i]; ++i)
        if (i == X70_DIALOG_REVIEW_TITLE_MAX || title[i] < 32 || title[i] > 126) return 0;
    if (!i) return 0;
    copy_line(review_title, title, X70_DIALOG_REVIEW_TITLE_MAX, 1);
    for (i = 0; i < 2; ++i)
        if (!copy_line(review_buttons[i], buttons[i], sizeof review_buttons[i] - 1, 1)) return 0;
    WRITE(review_rows, rows);
    WRITE(x70_dialog_review_state.count, count); WRITE(x70_dialog_review_state.top, 0);
    WRITE(x70_dialog_review_state.owner, READ(menu_cursor.node_0));
    WRITE(x70_dialog_review_state.owner_row, READ(menu_cursor.start_8));
    WRITE(review_return_scene, overlay_current_event_reset_alias());
    return claim_dialog(3, done, initial_button);
}

int x70_dialog_live_message(const void *host, const char *text)
{
    return x70_dialog_live_message_style(host, text, X70_DIALOG_WARNING);
}
int x70_dialog_live_message_style(const void *host, const char *text,
                                  enum x70_dialog_notice_style style)
{
    unsigned int n;
    if ((style != X70_DIALOG_INFO && style != X70_DIALOG_WARNING) ||
        !host || !text || READ(menu_cursor.active_1368) || live_closing() ||
        (READ(kind) && READ(live_owner) != host)) return 0;
    for (n = 0; text[n]; ++n)
        if ((unsigned char)text[n] < 32 || (unsigned char)text[n] > 126) return 0;
    if (!n || n > X70_DIALOG_TEXT_MAX) return 0;
    copy_line(dialog_text, text, X70_DIALOG_TEXT_MAX, 1);
    WRITE(live_owner, host);
    WRITE(live_style, style);
    WRITE(completion, 0);
    WRITE(kind, 2);
    x70_menu_redraw();
    return 1;
}
void x70_dialog_live_cancel(const void *host)
{
    if (!host || READ(live_owner) != host) return;
    if (READ(kind)) FM_LOG(Dialog_Close, READ(live_owner), 0, 0);
    WRITE(x70_dialog_message_state.active, 0);
    WRITE(kind, 0);
    WRITE(x70_dialog_review_state.active, 0);
    WRITE(native_drawn, 0);
    WRITE(live_owner, (const void *)0);
    WRITE(completion, 0);
}
int x70_dialog_live_draw(const void *host)
{
    return host && READ(live_owner) == host ? x70_dialog_draw() : 0;
}

int x70_dialog_active(void)
{
    return READ(kind) != 0;
}

static void finish(int ok)
{
    void (*done)(int) = READ(completion);
    int presented = READ(tree_presented);
    if (!READ(kind)) return;
    if (READ(kind)) FM_LOG(Dialog_Close, READ(live_owner), 0, 0);
    WRITE(x70_dialog_message_state.active, 0);
    WRITE(kind, 0);
    WRITE(x70_dialog_review_state.active, 0);
    WRITE(native_drawn, 0);
    WRITE(live_owner, (const void *)0);
    WRITE(completion, 0);
    WRITE(tree_presented, 0);
    if (!live_closing()) redraw_dialog(presented);
    FM_LOG(Dialog_Result, done, ok, 0);
    if (done) FM_LOG_VOID(done, done, Callback_Choice, ok, 1, done(ok)); /* Clear first: callback may open another dialog. */
}

void x70_dialog_cancel(void)
{
    finish(READ(kind) == 3 ? 2 : 0);
}

void FM_MenuDialog_cancelPresented(void)
{
    if (READ(tree_presented)) x70_dialog_cancel();
}

int x70_dialog_describe(struct x70_dialog_view *out)
{
    unsigned int type = READ(kind);
    if (!out || !type || READ(live_owner) || !owns_dialog()) return 0;
    *out = (struct x70_dialog_view){.kind = type};
    if (type == 3) {
        out->title = review_title;
        out->selected = READ(x70_dialog_review_state.selected_button);
        out->rows = READ(review_rows);
        out->count = READ(x70_dialog_review_state.count);
        out->buttons[0] = review_buttons[0];
        out->buttons[1] = review_buttons[1];
    } else if (type == 1) {
        out->title = dialog_title;
        out->line1 = dialog_text;
        out->line2 = dialog_line2;
        out->selected = READ(selected);
    } else out->line1 = dialog_text;
    return 1;
}

int x70_dialog_input(unsigned int key, unsigned int phase)
{
    if (!READ(kind)) return -1;
    /* Busy notices never dismiss on a key; only their host clears them. */
    if (READ(live_owner)) return owns_dialog() ? 0 : -1;
    if (!owns_dialog()) {
        finish(READ(kind) == 3 ? 2 : 0);
        return -1;
    }
    if (phase == 0x80) return 0;
    if (READ(kind) == 3) {
        unsigned int button=READ(x70_dialog_review_state.selected_button);
        unsigned int count=READ(x70_dialog_review_state.count),top=READ(x70_dialog_review_state.top);
        if (key==4) button=0;
        else if (key==5) button=1;
        else if (key==2 && top) --top;
        else if (key==3 && top+REVIEW_VISIBLE<count) ++top;
        else if (!phase && key==1) { finish(button); return 0; }
        else if (!phase && key==9) { finish(2); return 0; }
        else return 0;
        WRITE(x70_dialog_review_state.selected_button,button);
        WRITE(x70_dialog_review_state.top,top);
        redraw_dialog(READ(tree_presented));
        return 0;
    }
    if (key == 2 || key == 3) {
        if (READ(kind) == 1) {
            WRITE(selected, READ(selected) ^ 1);
            redraw_dialog(READ(tree_presented));
        }
    } else if (!phase) {
        if (key == 1) finish(READ(kind) == 1 && READ(selected) == 0);
        else if (key == 4 || key == 9) finish(0);
    }
    return 0;
}

/* Preserve the canvas pass. Native notice fonts and fills use distinct
 * source banks; move just this notice's appended objects, background first,
 * into the canvas list. Stock recreates their handles after the canvas
 * objects in that list, even when a notice/text handle was cached. */
static void notice_bank(unsigned int bank, struct ov48b_resource_object *tail)
{
    struct ov48b_resource_object *object = tail ? tail->next : ov48b_object_lists[bank].head;
    unsigned int count = 0;
    if (tail) tail->next = 0;
    else ov48b_object_lists[bank].head = 0;
    ov48b_object_lists[bank].tail = tail;
    while (object && count++ < 128) {
        struct ov48b_resource_object *next = object->next;
        object->handle = x70_menu_retire_handle(object->handle, object->kind);
        object->allocation_state = 0;
        object->enabled = 0;
        object->bank = LIVE_NOTICE_BANK;
        ov48b_append_object(LIVE_NOTICE_BANK, object);
        object = next;
    }
}
static int draw_live_notice(void)
{
    struct ov48b_palette_config palette = ov48b_palette;
    struct ov48b_halfword_state halfwords = ov48b_halfwords;
    unsigned int bank = ov48u_panel_font;
    unsigned int background = READ(live_style) == X70_DIALOG_INFO ? 17 : 12;
    unsigned int foreground = READ(live_style) == X70_DIALOG_INFO ? 14 : 11;
    struct ov48b_resource_object *back = ov48b_object_lists[background].tail;
    struct ov48b_resource_object *front = ov48b_object_lists[foreground].tail;
    int first = ui_menu_cache.first, second = ui_menu_cache.second;
    unsigned char context = ui_menu_cache.field_0068;
    overlay_reset_drawing_palette();
    ov48b_palette.reuse_disabled = 1;
    ov48b_halfwords.values[6] = ov48b_halfwords.values[7] = 0;
    ui_menu_cache.first = ui_menu_cache.second = 0;
    /* Choose stock's opaque presentations, so previous canvas text cannot
     * show through the notice's paper. Restore the host's context below. */
    ui_menu_cache.field_0068 = READ(live_style) == X70_DIALOG_INFO ? 5 : 3;
    WRITE(drawing, 2);
    if (READ(live_style) == X70_DIALOG_INFO)
        overlay_draw_panel_with_text(100,168,144,96,27,7,0,dialog_text,X70_DIALOG_TEXT_MAX);
    else overlay_draw_modal_choice_panel(NO_CARD, 0, 0);
    WRITE(drawing, 0);
    notice_bank(background, back);
    notice_bank(foreground, front);
    ui_menu_cache.first = first; ui_menu_cache.second = second;
    ui_menu_cache.field_0068 = context;
    overlay_select_panel_font(bank);
    ov48b_palette = palette; ov48b_halfwords = halfwords;
    return 1;
}

static void review_value(const struct x70_dialog_review_value *value, int left, int right, int y)
{
    struct state_019c saved;
    app_copy_bytes(&saved,&ov48b_palette,sizeof saved);
    ov48b_set_bounds(left,y,right-left,48);
    if (value->resource) {
        struct spair_019c size;
        overlay_get_resource_pixel_size(value->resource,&size);
        /* Center once. The stock aligned helper also forwards its center
         * mode to the text constructor, which would shift this run twice. */
        overlay_draw_pixel_resource((left+right-size.x)/2,y,value->resource,0,0,0,0);
    }
    else if (value->text) {
        if (x70_text_native_width(value->text)>right-left)
            x70_text_native_fit_current(left,y,value->text,right-left);
        else x70_text_native_box_current(left,y,right-left,value->text,X70_TEXT_CENTER);
    }
    app_copy_bytes(&ov48b_palette,&saved,sizeof saved);
}

static void review_label(const struct x70_dialog_review_row *row,int y)
{
    const char *label=row->label;
    struct state_019c saved;
    enum { LEFT=148, WIDTH=200 };
    if (row->short_label && x70_text_native_width(label)>WIDTH) label=row->short_label;
    app_copy_bytes(&saved,&ov48b_palette,sizeof saved);
    ov48b_set_bounds(LEFT,y,WIDTH,48);
    x70_text_native_row(LEFT,y,label,0,WIDTH);
    app_copy_bytes(&ov48b_palette,&saved,sizeof saved);
}

/* The RESET paper/frame and native stock font/bitmap objects. No parent
 * cursor or language catalog is changed by the review's private focus. */
static void draw_review(void)
{
    unsigned int i, top = READ(x70_dialog_review_state.top), count = READ(x70_dialog_review_state.count), button = READ(x70_dialog_review_state.selected_button);
    const struct x70_dialog_review_row *rows = READ(review_rows);
    overlay_fill_grid_cell_box(3, 2, 32, 19, 18, 0x25, 255);
    overlay_draw_alternate_panel_frame();
    overlay_fill_pixel_rectangle(60,24,639,71,16,6,255);
    overlay_select_panel_font(15);
    overlay_apply_grid_palette(6);
    x70_text_native_fit_current(80, 24, review_title, 540);
    for (i = 0; i < REVIEW_VISIBLE && top + i < count; ++i) {
        const struct x70_dialog_review_row *row = &rows[top+i];
        int y = 72 + i*48;
        /* Stock bank 16 paints the paper/highlight behind bank 15's
         * retained glyphs and arrows when a scrolled row is reconstructed. */
        overlay_fill_grid_cell_box(5, 4+i*2, 31, 5+i*2, 16, 0x25, 255);
        overlay_select_panel_font(15);
        overlay_set_palette_components(0, 255, 0x25, 0);
        x70_resource_row_icon(row->icon, 100, y);
        review_label(row,y);
        review_value(&row->before, 388, 476, y);
        /* Stock's font has no U+2192. Its native right-arrow bitmap and
         * rectangle primitive form the arrow without a replacement font. */
        overlay_fill_pixel_rectangle(488, y+23, 503, y+24, 15, 0, 255);
        overlay_draw_resource_pixels(498, y+7, 20, 36, X70_STOCK_BITMAP(FUJIMOD_DIALOG_BITMAP_RIGHT_ARROW), 0, 4, 100, 100);
        review_value(&row->after, 524, 616, y);
    }
    /* Keep stock scroll artwork in the list gutter, clear of title and rows. */
    overlay_set_palette_components(0, 255, 0x25, 0);
    if (top) overlay_draw_pixel_resource(50,84,X70_STOCK_BITMAP(FUJIMOD_DIALOG_BITMAP_SCROLL_UP),0,0,0,0);
    if (top + REVIEW_VISIBLE < count) overlay_draw_pixel_resource(50,324,X70_STOCK_BITMAP(FUJIMOD_DIALOG_BITMAP_SCROLL_DOWN),0,0,0,0);
    for (i = 0; i < 2; ++i) {
        int chosen=button==i, column=7+i*11, x=120+i*220;
        overlay_select_panel_font(16);
        if (chosen) overlay_draw_grid_border(column,column+9,16,0,0,1);
        else overlay_draw_resource_fitted_to_grid(column,16,10,2,X70_STOCK_BITMAP(FUJIMOD_DIALOG_BITMAP_UNSELECTED_BUTTON));
        overlay_select_panel_font(15);
        overlay_set_palette_components(chosen ? 7 : 0,255,0x25,0);
        x70_text_native_box_current(x,360,200,review_buttons[i],X70_TEXT_CENTER);
    }
    /* Stock BACK/CANCEL resource and bordered bottom help bar. */
    overlay_draw_resource_at_grid(FUJIMOD_DIALOG_BACK_HELP_TEXT,1,19);

}

static int draw_dialog(int replace_parent)
{
    int first, second, action;
    volatile int *action_value;
    unsigned char context;
    unsigned int bank, paper_changed = 0;
    struct ov48b_palette_config palette;
    struct ov48b_halfword_state halfwords;
    if (!READ(kind) || READ(tree_presented) || !owns_dialog()) return 0;
    if (READ(live_owner)) return draw_live_notice();
    if (READ(native_drawn)) return 1;
    palette = ov48b_palette;
    halfwords = ov48b_halfwords;
    /* Only the legacy late call has a newly queued parent to retire. The
     * native scene owns an empty current pass; stock must retain its cached
     * handles. Deleting those on each early pass requests another redraw. */
    for (bank = 1; replace_parent && bank < 20; ++bank) {
        struct ov48b_resource_object *object = ov48b_object_lists[bank].head;
        unsigned int count;
        for (count = 0; object && count < 128; ++count, object = object->next) {
            if (object->handle) {
                if (object->kind - 4U < 3) ov48b_request_display_update((struct VglibObject *)object->handle);
                else ov48b_request_display_refresh((struct VglibObject *)object->handle);
                object->handle = 0;
            }
        }
    }
    if (replace_parent) overlay_reset_renderer_cache_entries();
    overlay_reset_drawing_palette();
    first = ui_menu_cache.first;
    second = ui_menu_cache.second;
    action_value = (volatile int *)((unsigned char *)ov48_parameters.value + FUJIMOD_DIALOG_ACTION_OFFSET);
    action = *action_value;
    context = ui_menu_cache.field_0068;
    if (!replace_parent) {
        /* A warning replaces its card just like a confirmation. Select
         * stock's opaque warning paper instead of inheriting the card's
         * context, whose text can otherwise remain behind the notice. */
        ui_menu_cache.field_0068 = READ(kind) == 2 ? 3 : 4;
    }
    ui_menu_cache.first = 0;
    ui_menu_cache.second = 0;
    /* RESET's policy is 1 for OK, 0 for CANCEL. Review paints its own two buttons
     * and does not pass its selection into the stock policy. */
    *action_value = READ(kind) == 3 ? 0 : READ(selected) ^ 1;
    /* The early warning route needs the same stable native glyph/cache
     * lifetime as confirmations; the ASCII path disables reused objects. */
    WRITE(native_rendering, !replace_parent);
    if (!replace_parent) ov48b_halfwords.values[6] = ov48b_halfwords.values[7] = 0;
    WRITE(drawing, READ(kind));
    if (READ(kind) == 3) draw_review();
    else if (READ(kind) == 1) overlay_render_secondary_message_915();
    else overlay_draw_modal_choice_panel(NO_CARD, 0, 0);
    WRITE(drawing, 0);
    WRITE(native_rendering, 0);
    /* Keep native bitmap cache flags as stock constructed them. Clearing
     * enabled here makes their next palette/cache comparison fail. If stock
     * reconstructs paper, cached glyph handles must be painted above it again.
     * The legacy late replacement still suppresses parent-popup animation. */
    if (!replace_parent) {
        for (bank = 1; bank < 20; ++bank) {
            struct ov48b_resource_object *object = ov48b_object_lists[bank].head;
            unsigned int count;
            for (count = 0; object && count < 128; ++count, object = object->next)
                if (object->kind != 1 && object->allocation_state != 3) paper_changed = 1;
        }
    }
    for (bank = 1; bank < 20; ++bank) {
        struct ov48b_resource_object *object = ov48b_object_lists[bank].head;
        unsigned int count;
        for (count = 0; object && count < 128; ++count, object = object->next) {
            if (replace_parent) object->enabled = 0;
            if (!replace_parent && paper_changed && object->kind == 1 && object->allocation_state != 0) {
                if (object->handle) {
                    while (ov48b_updates.busy == 1) dispatch_delay_ticks(3);
                    ov48b_request_display_refresh((struct VglibObject *)object->handle);
                    object->handle = 0;
                }
                object->allocation_state = 0;
            }
        }
    }
    ov48b_palette = palette;
    ov48b_halfwords = halfwords;
    *action_value = action;
    ui_menu_cache.field_0068 = context;
    ui_menu_cache.first = first;
    ui_menu_cache.second = second;
    return 1;
}

int x70_dialog_draw(void) { return draw_dialog(1); }

/* Keep RESET's native event context for its centered button resources.
 * The scanner cursor stays at the opener; redraw aliasing returns to that
 * card/popup after dismissal. Only the opt-in backend participates. */
unsigned int x70_dialog_resolve_scene(unsigned int event)
{
    /* A presenter hosting the owning page draws the dialog itself. */
    if (!&x70_dialog_card_backend || READ(tree_presented) || x70_menu_page_presenting()) return event;
    if (READ(kind) == 3 && !live_closing() && owns_dialog()) {
        WRITE(native_scene, 3);
        return FUJIMOD_DIALOG_RESET_SCENE;
    }
    if (READ(kind) == 1 && !READ(live_owner) && !live_closing() && owns_dialog() &&
        (event == FUJIMOD_SCENE_CARD || event == FUJIMOD_DIALOG_RESET_SCENE)) {
        WRITE(native_scene, 1);
        return FUJIMOD_DIALOG_RESET_SCENE;
    }
    /* A button/scroll draw can leave several RESET packets queued. Keep
     * handing them back to this unchanged opener until a different scene
     * or owner takes over; consuming the handoff at the first alias gate
     * lets a later packet restore RESET above the native picker. */
    if (READ(native_scene)==3 && !READ(kind) && owns_dialog() && !live_closing() &&
        (event==FUJIMOD_DIALOG_RESET_SCENE || event==READ(review_return_scene)))
        return READ(review_return_scene);
    if (READ(native_scene)) {
        unsigned int review = READ(native_scene) == 3;
        WRITE(native_scene, 0);
        if (event == FUJIMOD_DIALOG_RESET_SCENE) return review ? READ(review_return_scene) : FUJIMOD_SCENE_CARD;
    }
    return event;
}

/* Called before parent construction by menu/card-pages, or by the opt-in
 * RESET event-table body. Stock owns pass setup/completion; the scanner
 * cursor remains at the original card or popup row. */
int x70_dialog_menu_scene(void)
{
    int rendered;
    WRITE(native_drawn, 0);
    if (!&x70_dialog_card_backend || READ(live_owner) || live_closing()) return 0;
    rendered = draw_dialog(0);
    WRITE(native_drawn, rendered);
    return rendered;
}

/* The entry guard substitutes only this template's text. Native confirmation
 * glyphs, including card-owned warnings, use stock's catalog font and stable
 * copied text for cache matching. Legacy manual/live presentations retain
 * their ASCII frontend. */
int x70_dialog_resource(int col, int row, unsigned int id)
{
    const char *text;
    if (!READ(drawing)) return -1;
    if (READ(drawing) == 1) {
        if (id == SECOND_LINE) {
            if (!dialog_line2[0]) return 0;
            text = dialog_line2;
        }
        else if (id == TITLE) text = dialog_title;
        else if (id == QUESTION) text = dialog_text;
        else return -1;
    } else {
        if (READ(live_owner) && READ(live_style) == X70_DIALOG_INFO) return -1;
        if (id != NO_CARD) return -1;
        text = dialog_text;
    }
    if (READ(native_rendering)) {
        unsigned int line = id == QUESTION ? 1 : id == SECOND_LINE ? 2 : 0;
        int x = col == -20 ? ov48b_resource_width(id) : (col - 1) * 20;
        int y = row == -20 ? ov48b_resource_height(id) : (row - 1) * 24;
        struct ov48b_resource_object *object = READ(native_glyphs[line]);
        struct ov48b_palette_config saved = ov48b_palette;
        unsigned int bank;
        overlay_prepare_drawing_components();
        bank = ov48b_adjust_palette_index(ov48b_palette.resource_argument);
        if (object && object->kind == 1 && object->text == native_lines[line] &&
            object->handle && object->bank == bank && object->x == x && object->y == y &&
            ov48b_object_palette_matches(object, ov48b_resource_cell_width(MENU_TEXT_STOCK_MENU_FONT),
                                        ov48b_resource_cell_height(MENU_TEXT_STOCK_MENU_FONT))) {
            object->allocation_state = 3;
            ov48b_append_object(bank, object);
            ov48b_palette = saved;
            overlay_set_palette_x(x + object->width - 1);
            overlay_set_palette_y(y);
        } else {
            ov48b_palette = saved;
            if (x70_text_native_current(x, y, text, X70_TEXT_LEFT) >= 0) {
                object = ov48b_object_lists[bank].tail;
                if (object && object->kind == 1) {
                    object->text = native_lines[line];
                    WRITE(native_glyphs[line], object);
                }
            }
        }
    } else {
        x70_text_draw_current(col == -20 ? ov48b_resource_width(id) : (col - 1) * 20,
                              row == -20 ? ov48b_resource_height(id) : (row - 1) * 24,
                              text);
    }
    return 0;
}
