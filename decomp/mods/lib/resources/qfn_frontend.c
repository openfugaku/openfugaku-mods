/* Stock Fn construction, with presentation family separated from data root. */
#include "api.h"
#include "x70mod.h"
#include "x70_qfn.h"
#include "fm_stock_display.h"
#include "fm_stock_display_packet.h"
#include "x70_resources.h"
#include "x70_text.h"
#include "x70_bitmaps.h"
#if X70_MENU_NODE_BYTES == 0x24
#include "ui/core/ui_core_frame_state.h"
#endif
#include "ui/menus/overlay_time_status.h"
#include "ui/render/ov48b_state.h"
#include "native_state_target.h"
#include "fn_scenes_target.h"
#include "fm_event_rows.h"
#include "x70_text_lease.h"

/* The native menu cursor's active word. The stock tree_cursor above pins it
 * at the X70's offset (0x1368); lib/menu reads it at this body's offset
 * (x70_menu_abi.h: 0x1364 on the X-T10). */
extern int x70_menu_cursor_active(void) __attribute__((weak));
static int cursor_active(void)
{
    return x70_menu_cursor_active ? x70_menu_cursor_active() : menu_cursor.active_1368;
}

#define FN_PRESENTATION_MENU FUJIMOD_MENU_FN_PRESENTATION
#define FN_SCENE FUJIMOD_SCENE_FN
#define REC_SCENE FUJIMOD_SCENE_REC
/* ov48_option_sprites_01c62218.records[1], drawn by the native Fn scene. */
#define FN_TITLE FUJIMOD_PART_FN_TITLE
#define FN_ROW_TEMPLATE FUJIMOD_PART_FN_ROW_TEMPLATE
#define FN_CAPTION_TEMPLATE FUJIMOD_PART_FN_CAPTION_TEMPLATE
#define FN_RIGHT_COLUMN 460
#define FN_STOCK_RIGHT_EDGE 520
#define FN_LABEL_X 475
#define FN_LABEL_MARGIN 5
#define FN_VIEWPORT_RIGHT 640
/* The sidebar's label box is 39 pixels high (xe2s-111 Fn view packets). */
#define FN_LABEL_HEIGHT 39
/* The final link sizes the active view from the largest compiled choice
 * capacity. Discovery links reserve only the title and are never executed. */
extern const unsigned int __x70_qfn_text_rows;
#define FN_SIDEBAR_GLYPHS 4u
/* Stock's native icon glyphs (overlay_x70.c). */
#define NATIVE_ICON_FIRST 0xf000u
#define NATIVE_ICON_LAST 0xfaffu
#if FM_STOCK_DISPLAY_PACKET_TYPE_WORD
/* Narrow mod view of the verified 92-byte stock packet. A bitmap sidebar
 * offer becomes a native text offer; retain its rectangle and palette. */
struct fn_packet {
    unsigned short type, reserved;
    unsigned int id;
    int value, style;
    short x, y;
    unsigned short origin_x, origin_y, width, height;
    short fit_width, fit_height;
    unsigned char before_cells[0x30 - 0x20];
    unsigned short cell_width, cell_height;
    int pitch;
    unsigned short scale_x, scale_y;
    unsigned char tail[92 - 0x3c];
};
typedef char fn_packet_stride[sizeof(struct fn_packet) == 92 ? 1 : -1];
/* On UP/DOWN stock slides and fades the Fn scene's objects marked enabled,
 * and sets them aside, still, the ones that are not (the plates, the title
 * bar, the selected label). The text path marks every text object enabled,
 * so the title slid and faded in again with the choices while its bar
 * stayed. The title names the view, not the choice: it is marked still. */
#define FN_STILL_TITLE 1
extern int ov48u_panel_font;
#else
/* X30 canvas packet (0x70 bytes, no type word): x onward sit 4 bytes before their X70 offsets. */
struct fn_packet {
    unsigned int id;
    int style;
    int value;
    short x, y;
    unsigned short origin_x, origin_y, width, height;
    short fit_width, fit_height;
    unsigned char before_cells[16];
    unsigned short cell_width, cell_height;
    int pitch;
    unsigned short scale_x, scale_y;
    unsigned char tail[FM_STOCK_DISPLAY_PACKET_BYTES - 56];
};
typedef char fn_packet_stride[sizeof(struct fn_packet) == FM_STOCK_DISPLAY_PACKET_BYTES ? 1 : -1];
typedef char fn_packet_cell_width[__builtin_offsetof(struct fn_packet, cell_width) == 44 ? 1 : -1];
typedef char fn_packet_pitch[__builtin_offsetof(struct fn_packet, pitch) == 48 ? 1 : -1];
#endif
extern x70_qfn_node x70_qfn_fn_view;
const struct x70_qfn_binding *x70_qfn_fn_active_binding(void);
static const struct x70_qfn_binding *rendering;
static struct fn_font {
    unsigned short width, height;
    int pitch;
} native_font;
static const unsigned short *caption;
static unsigned int caption_template;
static unsigned int column_right = FN_STOCK_RIGHT_EDGE;
static unsigned int owned_scene;
static unsigned int shooting_scene = REC_SCENE;
static int shooting_display_mode;
/* Native raster work retains text after the packet call, so the single
 * active view's caption and column glyphs live in a spare-memory lease
 * (x70_text_lease.h) rather than on the stack: captions for every row plus
 * the title, then the sidebar columns. It is held while the view draws and
 * released once the view has closed and stock has made every handle. */
typedef unsigned short fn_glyphs[X70_NATIVE_TEXT_MAX + 1];
#define FN_GLYPH_BYTES ((2 * __x70_qfn_text_rows + 1) * sizeof(fn_glyphs))
static struct x70_text_lease glyph_lease;
/* Sized by the link: one caption and one column per row (4-byte id each between __start_ and __stop_x70_qfn_column_ids,
 * decomp/tools/mod.py) and the title. */
FM_MEMORY_PLAN_ITEMS(glyph_plan, "resources/fn-glyphs", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES, "", FM_PLAN_DEVICE,
                     sizeof(fn_glyphs), 4, 1, "x70_qfn_column_ids", 4, 2 * sizeof(fn_glyphs));
static fn_glyphs *captions, *columns;
extern unsigned int __x70_qfn_column_ids[];
const unsigned int x70_qfn_text_layout[]
__attribute__((used, aligned(4), section(".x70mod.qfn_text_layout"))) = {
    0x58514654u, 1, sizeof(unsigned short), X70_NATIVE_TEXT_MAX + 1,
    sizeof(unsigned int), X70_QFN_MAX_VALUES
};

static int hold_glyphs(void)
{
    fn_glyphs *storage = X70_TEXT_LEASE_HOLD(&glyph_lease, FM_PLAN_RESERVE_ITEMS(glyph_plan, FN_GLYPH_BYTES));
    captions = storage;
    columns = storage ? storage + __x70_qfn_text_rows + 1 : 0;
    return storage != 0;
}

/* Stock's Fn controller has closed and no longer selects the Fn scene. */
static void settle_glyphs(void)
{
    if (x70_text_lease_settle(&glyph_lease, FN_GLYPH_BYTES))
        captions = columns = 0;
}

static int encode_resource(unsigned int id, unsigned short *out)
{
    struct x70_text_view view;
    const struct x70_text_resource *resource = x70_text_view(id, &view);
    const char *text;
    if (!resource) return 0; /* The original stock resource stays native. */
    text = resource->text ? resource->text : resource->text_fn ? resource->text_fn(resource) : 0;
    return x70_text_encode_native(text, out, X70_NATIVE_TEXT_MAX) < 0 ? -1 : 0;
}

/* The sidebar shows a row's icon alone, as stock's Fn lists do, unless its
 * column resource is a value of its own. A row label (icon, then name) keeps
 * its icon cells only. */
static void sidebar_cut(unsigned int i, unsigned int source, unsigned short *glyphs)
{
    struct x70_text_view view;
    const struct x70_text_resource *resource = x70_text_view(source, &view);
    unsigned int cell = 0;
    if (resource && resource->row_label) {
        while (cell < X70_NATIVE_TEXT_MAX && glyphs[cell] >= NATIVE_ICON_FIRST && glyphs[cell] <= NATIVE_ICON_LAST)
            ++cell;
        glyphs[cell] = 0;
    } else if (!__x70_qfn_column_ids[i]) {
        glyphs[glyphs[FN_SIDEBAR_GLYPHS] ? 3 : FN_SIDEBAR_GLYPHS] = 0;
    }
}

int x70_qfn_fn_frontend_prepare(const struct x70_qfn_binding *binding)
{
    unsigned int i, count;
    binding->setting->current(binding->setting->context);
    count = binding->setting->count(binding->setting->context);
    unsigned short validation[X70_NATIVE_TEXT_MAX + 1];
    x70_qfn_record *records = binding->popup->records_1c;
    if (count > __x70_qfn_text_rows || encode_resource(binding->label, validation)) return -1;
    /* Validate before changing the records. Word 0/1 and all stock data stay
     * unchanged; native Fn sprites offer word 5/6, ordinary popups use 0/1. */
    for (i = 0; i < count; ++i) {
        if (encode_resource(records[i].word[1], validation)) return -1;
        __x70_qfn_column_ids[i] = binding->fn_column_resource ? binding->fn_column_resource(
            binding->setting->context, binding->setting->key(binding->setting->context, i)) : 0;
        if (__x70_qfn_column_ids[i] && encode_resource(__x70_qfn_column_ids[i], validation)) return -1;
    }
    for (i = 0; i < count; ++i) {
        records[i].word[5] = __x70_qfn_column_ids[i] ? __x70_qfn_column_ids[i] : (unsigned int)records[i].word[1];
        records[i].word[6] = records[i].word[1];
    }
    /* Activation prepares the popup before stock opens its controller.
     * Remember the actual REC scene, before Fn's transient query context.
     * Draw-time preparation must never overwrite it with the picker. */
    if (!cursor_active()) {
        unsigned int scene = overlay_current_event_reset_alias();
        if (scene && scene < 0x80) {
            shooting_scene = scene;
            shooting_display_mode = (*(const volatile int *)FUJIMOD_NATIVE_DISPLAY_ADDRESS);
        }
    }
    return 0;
}

unsigned short *x70_qfn_fn_catalog(unsigned int resource, int variant)
{
    (void)variant;
    return caption && resource == caption_template ? (unsigned short *)caption : 0;
}

/* A mod picture's width in the sidebar at `height`, scaled by its own
 * proportions; 0 for anything else. Stock fits a picture to its packet's
 * box, so a 40-pixel box would squeeze an 80x48 Q value picture. */
static unsigned int picture_width(unsigned int source, unsigned int height)
{
    const struct x70_bitmap_resource *bitmap = x70_bitmap_resource(source);
    return bitmap ? (bitmap->width * height + bitmap->height / 2) / bitmap->height : 0;
}

/* The stock ruler uses a 40-pixel label box, a 60-pixel dark tile, and
 * a separate white selected-row plate. Measure every offered label once per
 * draw, including offscreen rows, so scrolling never changes their common edge. */
static unsigned int fn_column_right(void)
{
    unsigned int i, source, widest = 40;
    unsigned int count = rendering->setting->count(rendering->setting->context);
    unsigned int previous_template = caption_template;
    const unsigned short *previous_caption = caption;
    unsigned short width;
    unsigned short cell_width = ov48b_resource_cell_width(FN_ROW_TEMPLATE);
    unsigned short cell_height = ov48b_resource_cell_height(FN_ROW_TEMPLATE);
    for (i = 0; i < count; ++i) {
        source = rendering->popup->records_1c[i].word[5];
        if (x70_text_id(source)) {
            unsigned short *glyphs;
            if (!columns) continue;
            glyphs = columns[i];
            if (encode_resource(source, glyphs)) continue;
            sidebar_cut(i, source, glyphs);
            caption = glyphs;
            caption_template = FN_ROW_TEMPLATE;
            source = FN_ROW_TEMPLATE;
        } else if ((width = picture_width(source, FN_LABEL_HEIGHT))) {
            if (width > widest) widest = width;
            continue;
        } else if (ov48b_classify_resource(source) != 1) continue;
        if (ov48b_maximum_text_width(source, 0, 2, cell_height, cell_width, &width) && width > widest)
            widest = width;
    }
    caption = previous_caption;
    caption_template = previous_template;
    if (widest > FN_VIEWPORT_RIGHT - FN_LABEL_X - FN_LABEL_MARGIN)
        widest = FN_VIEWPORT_RIGHT - FN_LABEL_X - FN_LABEL_MARGIN;
    return FN_LABEL_X + widest + FN_LABEL_MARGIN;
}

/* The packet copies live in these helpers' frames, only while a packet
 * this filter rewrites draws. Every packet it passes unchanged (all of them
 * outside the Fn view) tail-calls the chain with no frame of ours left on
 * UILIB's stack (lib/stock-display README). */
static void __attribute__((noinline)) fn_ruler_packet(const struct fn_packet *original,
                                                      const struct FM_StockDisplayChain *next)
{
    struct fn_packet packet = *original;
    packet.width += column_right - FN_STOCK_RIGHT_EDGE;
    FM_StockDisplay_next(&packet, next);
}

static void __attribute__((noinline)) fn_caption_packet(const struct fn_packet *original, unsigned int i,
                                                        unsigned int source, const struct FM_StockDisplayChain *next)
{
    struct fn_packet packet = *original;
    const unsigned short *previous_caption = caption;
    unsigned int previous_template = caption_template;
    unsigned int column = packet.x >= FN_RIGHT_COLUMN;
    unsigned char flags;
    unsigned short *glyphs;
    int reuse;
    /* The central caption's working cells size native icon glyphs in the
     * sidebar. Record them whether that caption is stock or mod text: a mod
     * choice's caption must not leave stock glyph rows undrawn. */
    if (i < __x70_qfn_text_rows && !column && packet.style == 7)
        native_font = (struct fn_font){packet.cell_width, packet.cell_height, packet.pitch};
    if (!x70_text_id(source)) {
        unsigned int picture = column ? picture_width(source, packet.height) : 0;
        packet.id = source;
        if (picture) {
            if (packet.x >= (int)column_right - FN_LABEL_MARGIN) return;
            if (picture > column_right - FN_LABEL_MARGIN - packet.x)
                picture = column_right - FN_LABEL_MARGIN - packet.x;
            packet.width = picture;
        } else if (column && ov48b_classify_resource(source) == 1) {
            unsigned short width;
            unsigned int scale = 100;
            if (!native_font.width || !native_font.height || native_font.pitch <= 0 ||
                !ov48b_maximum_text_width(source, 0, 2, native_font.height, native_font.width, &width) || !width)
                return;
            /* Native icon glyphs have fixed bitmap metrics: the text fit
             * loop cannot shrink them by reducing font width. Render with
             * the central caption's working cells, then scale the sprite
             * into the original sidebar box instead. */
            if (width > packet.width) scale = packet.width * 100u / width;
            if ((unsigned int)native_font.pitch * scale > packet.height * 100u)
                scale = packet.height * 100u / native_font.pitch;
            if (!scale) return;
            packet.style = 7;
            packet.width = packet.height = 0;
            packet.fit_width = 0;
            packet.cell_width = native_font.width;
            packet.cell_height = native_font.height;
            packet.pitch = native_font.pitch;
            packet.scale_x = packet.scale_y = scale;
        }
        FM_StockDisplay_next(&packet, next);
        return;
    }
    /* Native catalog templates keep the stock font path. The sidebar's
     * text style/fit is adapted below; position, palette and clip stay native. */
    /* Without the lease the view draws stock's own text and takes input. */
    if (!captions) return;
    glyphs = column ? columns[i] : captions[i];
    if (encode_resource(source, glyphs)) return;
    caption = glyphs;
    caption_template = i == __x70_qfn_text_rows ? FN_TITLE : column ? FN_ROW_TEMPLATE : FN_CAPTION_TEMPLATE;
    if (caption_template == FN_ROW_TEMPLATE) sidebar_cut(i, source, glyphs);
    packet.id = caption_template;
    if (caption_template == FN_ROW_TEMPLATE) {
        /* Use the same measured edge as the background and selection plate.
         * The stock fit loop reduces only cell width, so leave fitting off. */
        if (packet.x >= (int)column_right - FN_LABEL_MARGIN) return;
        packet.style = 7;
        packet.width = column_right - FN_LABEL_MARGIN - packet.x;
        packet.fit_width = 0;
        packet.cell_width = ov48b_resource_cell_width(FN_ROW_TEMPLATE);
        packet.cell_height = ov48b_resource_cell_height(FN_ROW_TEMPLATE);
        packet.pitch = packet.height;
    }
    flags = ov48b_palette.flags;
    reuse = ov48b_palette.reuse_disabled;
    ov48b_palette.flags = flags | 0x40;
    ov48b_palette.reuse_disabled = 1;
    FM_StockDisplay_next(&packet, next);
    ov48b_palette.flags = flags;
    ov48b_palette.reuse_disabled = reuse;
    caption = previous_caption;
    caption_template = previous_template;
}

#ifdef FN_STILL_TITLE
static void __attribute__((noinline)) fn_title_still(void)
{
    const int bank = ov48u_panel_font;
    struct ov48b_resource_object *object;
    unsigned int count = 0;
    if (bank < 0 || bank >= (int)(sizeof ov48b_object_lists / sizeof ov48b_object_lists[0])) return;
    for (object = ov48b_object_lists[bank].head; object && count++ < 128; object = object->next) {
        if (object->identifier == FN_TITLE && object->kind == 1)
            object->enabled = 0;
        if (object == ov48b_object_lists[bank].tail) break;
    }
}
#endif

static void x70_qfn_fn_canvas_packet(void *data, const struct FM_StockDisplayChain *next)
{
    const struct fn_packet *original = data;
    unsigned int i, count, source = original->id;
    unsigned int column = original->x >= FN_RIGHT_COLUMN;
    if (!rendering) { FM_StockDisplay_next(data, next); return; }
    /* Native state_sprites records 10/24/28/... tile the dark ruler;
     * record 8 supplies the white selected-row extension beside the caption.
     * Keep the left ruler and tick positions, extending both to the label edge. */
    if ((source == 0xff000038u && original->style == 6 && original->x == FN_RIGHT_COLUMN && original->width == 60) ||
        (source == 0xff000000u && original->style == 5 && original->x == 470 &&
         original->y == 218 && original->width == 50 && original->height == 44)) {
        fn_ruler_packet(original, next);
        return;
    }
    if (source == FN_TITLE && !column) {
        fn_caption_packet(original, __x70_qfn_text_rows, rendering->label, next);
#ifdef FN_STILL_TITLE
        fn_title_still();
#endif
        return;
    } else {
        count = rendering->setting->count(rendering->setting->context);
        if (count > __x70_qfn_text_rows) return;
        for (i = 0; i < count; ++i)
            if ((unsigned int)rendering->popup->records_1c[i].word[column ? 5 : 6] == source) break;
        if (i == count) { FM_StockDisplay_next(data, next); return; }
    }
    fn_caption_packet(original, i, source, next);
}
FM_STOCK_DISPLAY_FILTER(100, x70_qfn_fn_canvas_packet);

static void draw_fn(void)
{
    const struct x70_qfn_binding *previous = rendering;
    struct fn_font previous_font = native_font;
    unsigned int previous_right = column_right;
    native_font = (struct fn_font){0};
    rendering = x70_qfn_fn_active_binding();
    owned_scene = !!rendering;
    if (rendering && x70_qfn_fn_frontend_prepare(rendering)) rendering = 0;
    if (rendering) {
        hold_glyphs();
        column_right = fn_column_right();
    }
    ov48_draw_option_panel_01b02214();
    rendering = previous;
    native_font = previous_font;
    column_right = previous_right;
}
#if X70_MENU_NODE_BYTES == 0x24
FM_HOOK_WORD(FM_EVENT_DRAW_SLOT(FN_SCENE),
              draw_fn, ov48_draw_option_panel_01b02214, FM_PHASE_OVERLAYS);
#else
FM_HOOK_WORD_AT(FM_EVENT_DRAW_SLOT_SOURCE(FUJIMOD_SCENE_FN_SOURCE), FM_EVENT_DRAW_SLOT(FN_SCENE),
                draw_fn, ov48_draw_option_panel_01b02214, FM_PHASE_OVERLAYS);
#endif

/* SET closes the controller before consumer refresh notifications redraw
 * the cached Fn scene. Answer only that closed, previously-owned view;
 * stock and another active menu retain their original scene selection. */
static int fn_transient_scene(unsigned int scene)
{
    switch (scene) {
#define TRANSIENT_CASE(value) case value: return 1;
        FUJIMOD_FN_TRANSIENT_SCENES(TRANSIENT_CASE)
#undef TRANSIENT_CASE
    default: return 0;
    }
}

unsigned int x70_qfn_fn_return_scene(unsigned int scene)
{
    if (owned_scene && !cursor_active()) {
        /* A commit can queue several cached/REC redraws. Keep the handoff
         * until native selection catches up, or the display level changes. */
        if ((*(const volatile int *)FUJIMOD_NATIVE_DISPLAY_ADDRESS) == shooting_display_mode && scene != shooting_scene &&
            (fn_transient_scene(scene) || scene == 1 || scene == REC_SCENE))
            return shooting_scene;
        owned_scene = 0;
    }
    if (cursor_active() && menu_cursor.node_0 != &x70_qfn_fn_view)
        owned_scene = 0;
    /* Every overlay pass resolves its scene here, on the UI task and outside
     * any Fn draw: the view's glyphs go back once it has closed. */
    if (!owned_scene && (!cursor_active() || menu_cursor.node_0 != &x70_qfn_fn_view))
        settle_glyphs();
    return scene;
}

/* Scene admission uses the native type-4 panel queries, before drawing.
 * Describe only those local query reports as the Fn selector family. Keep
 * the setting, selection and backend's original report/root unchanged. */
int x70_qfn_fn_panel_query(struct state_info *report)
{
    int result = ui_menu_collect_current_report(report);
    if (report && report->event == x70_qfn_fn_view.index_0 && report->state == 4 &&
        x70_qfn_fn_active_binding())
        report->event = FN_PRESENTATION_MENU;
    return result;
}

/* Shared by the existing card selection and picker mode read receivers. */
int x70_qfn_fn_frontend_index(int original)
{
    return original == x70_qfn_fn_view.index_0 && x70_qfn_fn_active_binding() ?
        FN_PRESENTATION_MENU : original;
}
