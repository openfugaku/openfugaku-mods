#include "fm_log.h"
/* Candidate custom graphics boundary, exercised by tests/canvas-probe.
 * No hook word: the host's draw/input adapters use lib/menu's owned routes. */
#include "api.h"
#include "x70_canvas.h"
#include "x70_screen_overlay.h"
#include "canvas_submit_internal.h"
#include "x70_text.h"
#include "ui/render/ov48b_state.h"
extern int ov48u_panel_font;
extern const struct x70_menu_item *x70_menu_overlay_item;
extern unsigned int x70_menu_close_pending, x70_menu_rewrite_keys;
extern unsigned char x70_menu_rewrite_code[10];
int x70_menu_internal_overlay_mount(const struct x70_menu_item *, unsigned int flags);
int x70_menu_internal_overlay_unmount(const struct x70_menu_item *);
const struct x70_menu_item *x70_menu_internal_overlay_screen(void);
const struct x70_menu_item *x70_menu_internal_active_item(void);

X70_SHARED static const struct x70_canvas *mounted;
X70_SHARED static const struct x70_menu_item *card_host;
X70_SHARED static enum x70_canvas_host mounted_host;
X70_SHARED static const struct x70_canvas_rect *mounted_body;
X70_SHARED static unsigned int changed, passed_keys;
void (*x70_canvas_theme_scope)(enum x70_canvas_host host, int enter);
void (*x70_canvas_theme_colors)(enum x70_canvas_host host, struct x70_canvas_colors *colors);
static const struct x70_canvas_context *drawing;
static const struct x70_menu_item overlay_bridge;
static unsigned int rectangles;
/* UILIB pass scope. Once a plate/slot creates fresh VGL handles, later
 * ordinary fills must also create handles in submission order. Stock's
 * cached handles keep their previous VGL order despite list re-append. */
static int overlay_order_scope;
static int overlay_saved_reuse;
int x70_canvas_overlay_order_begin(void)
{
    if (overlay_order_scope) return 0;
    overlay_saved_reuse = ov48b_palette.reuse_disabled;
    overlay_order_scope = 1;
    return 1;
}
void x70_canvas_overlay_order_end(void)
{
    ov48b_palette.reuse_disabled = overlay_saved_reuse;
    overlay_order_scope = 0;
}
static void ordered_overlay(void)
{
    if (overlay_order_scope) ov48b_palette.reuse_disabled = 1;
}


/* The step-1 adapter is attached to the consumer's EXISTING overlay item.
 * It supplies only graphics, never replacement screen/input/chrome. */
X70_SHARED static const struct x70_menu_item *slot_overlay;
X70_SHARED static const struct x70_canvas *slot_table;
X70_SHARED static unsigned int slot_count, slot_mask;
X70_SHARED static unsigned int rendered_mask;
X70_SHARED static unsigned int canvas_status;

int x70_canvas_internal_closing(void)
{
    unsigned int key, held = READ(x70_menu_rewrite_keys);
    if (READ(x70_menu_close_pending)) return 1;
    if (!READ(menu_cursor.active_1368)) return 0;
    for (key = 0; key <= 9; ++key)
        if ((held & (1u << key)) && READ(x70_menu_rewrite_code[key]) == 9) return 1;
    return 0;
}

/* Native text/help use the same pass-local order as plates and graphics.
 * A callback keeps packet/font policy in its owning native adapter. */
int x70_canvas_internal_submit(x70_canvas_submission_fn emit, void *data)
{
    struct ov48b_palette_config palette;
    struct ov48b_halfword_state halfwords;
    struct ov48b_resource_object *previous, *object;
    unsigned int bank, count = 0;
    int result;
    if (!x70_menu_foreground_is_drawing() && (x70_canvas_internal_closing() || !x70_menu_internal_overlay_screen())) return 0;
    if (!emit || drawing) return -1;
    ordered_overlay();
    palette = ov48b_palette; halfwords = ov48b_halfwords; bank = ov48u_panel_font;
    overlay_select_panel_font(X70_MENU_BANK);
    ov48b_palette.reuse_disabled = 1;
    previous = ov48b_object_lists[X70_MENU_BANK].tail;
    result = emit(data);
    /* Native resource text ignores reuse_disabled when matching a cached
     * glyph object. Retire only this emitter's appended handles through
     * stock, then let the stock bank walk recreate them in list order. */
    object = previous ? previous->next : ov48b_object_lists[X70_MENU_BANK].head;
    while (object && count++ < 128) {
        if(x70_menu_foreground_is_drawing())object->bank=X70_SCREEN_FOREGROUND_GROUP;
        object->handle = x70_menu_retire_handle(object->handle, object->kind);
        object->allocation_state = 0;
        object->enabled = 0;
        if (object == ov48b_object_lists[X70_MENU_BANK].tail) break;
        object = object->next;
    }
    overlay_select_panel_font(bank);
    ov48b_palette = palette; ov48b_halfwords = halfwords;
    return result;
}

static int valid(const struct x70_canvas *canvas, const struct x70_canvas_rect *body, int card)
{
    const struct x70_canvas_rect *r;
    if (!canvas || !body || !canvas->draw || (canvas->flags & ~X70_MENU_OVERLAY_HIDE_INFO)) return 0;
    if (body->width <= 0 || body->height <= 0 || body->x < 0 || body->y < 0 ||
        body->x > 640 - body->width || body->y > 480 - body->height) return 0;
    r = &canvas->inset;
    if (r->width <= 0 || r->height <= 0 || r->x < 0 || r->y < 0 ||
        r->x > body->width - r->width || r->y > body->height - r->height) return 0;
    if (card) return !canvas->flags && body->x >= 80 && body->y >= 72 &&
        body->width <= 620 - body->x && body->height <= 408 - body->y;
    /* Live card body or bottom panel only; never an opaque full-screen host. */
    return (body->y >= 228 && body->height <= 440 - body->y) ||
        (body->x >= 80 && body->width <= 540 && body->y >= 72 && body->height <= 336);
}

int x70_canvas_active(void) { return READ(mounted) != 0 || READ(slot_overlay) != 0; }
unsigned int x70_canvas_status(void) { return READ(canvas_status); }
void x70_canvas_clear_status(unsigned int mask)
{
    WRITE(canvas_status, READ(canvas_status) & ~mask);
}
static unsigned int table_mask(unsigned int count)
{
    return count == 32 ? ~0u : (1u << count) - 1;
}
int x70_canvas_mount(const struct x70_menu_item *overlay,
                     const struct x70_canvas *slots, unsigned int count)
{
    unsigned int i;
    if (!overlay || !overlay->draw || !slots || !count || count > 32 || READ(mounted) ||
        (READ(slot_overlay) && READ(slot_overlay) != overlay)) return -1;
    for (i = 0; i < count; ++i)
        if (!slots[i].draw || !slots[i].body_fn || slots[i].flags) return -1;
    /* A repeat entry is idempotent; select controls screen changes. */
    if (READ(slot_overlay) == overlay && READ(slot_table) == slots && READ(slot_count) == count) return 0;
    WRITE(slot_table, slots);
    WRITE(slot_count, count);
    WRITE(slot_mask, 0);
    WRITE(rendered_mask, 0);
    WRITE(slot_overlay, overlay);
    return 0;
}
int x70_canvas_unmount(void)
{
    WRITE(slot_overlay, (const struct x70_menu_item *)0);
    WRITE(slot_table, (const struct x70_canvas *)0);
    WRITE(slot_count, 0);
    WRITE(slot_mask, 0);
    WRITE(rendered_mask, 0);
    return 0; /* Consumer closes/redraws its overlay; no close-barrier post. */
}
int x70_canvas_select(unsigned int mask)
{
    if (!READ(slot_overlay) || (mask & ~table_mask(READ(slot_count)))) return -1;
    if (READ(slot_mask) != mask) WRITE(rendered_mask, 0);
    WRITE(slot_mask, mask);
    return 0;
}
void x70_canvas_changed(unsigned int slot_mask)
{
    (void)slot_mask;
    if (READ(slot_overlay) && !x70_canvas_internal_closing()) x70_menu_redraw();
}

int x70_canvas_open_overlay(const struct x70_canvas *canvas, const struct x70_canvas_rect *body)
{
    if (READ(slot_overlay) || !valid(canvas, body, 0) ||
        (READ(mounted) && READ(mounted) != canvas) ||
        (READ(x70_menu_overlay_item) && READ(x70_menu_overlay_item) != &overlay_bridge)) return -1;
    if (READ(mounted) && READ(mounted_host) != X70_CANVAS_OVERLAY) return -1;
    WRITE(card_host, (const struct x70_menu_item *)0);
    WRITE(mounted_host, X70_CANVAS_OVERLAY);
    WRITE(mounted_body, body);
    WRITE(mounted, canvas);
    WRITE(changed, READ(menu_cursor.active_1368) ? 1 : 0);
    x70_menu_internal_overlay_mount(&overlay_bridge, canvas->flags);
    if (!READ(menu_cursor.active_1368)) x70_canvas_redraw();
    return 0;
}

int x70_canvas_open_card(const struct x70_canvas *canvas, const struct x70_menu_item *host,
                         const struct x70_canvas_rect *body)
{
    if (READ(slot_overlay) || !valid(canvas, body, 1) || !host || !host->page ||
        host->draw != x70_canvas_card_draw || host->input != x70_canvas_card_input ||
        !x70_menu_item_node(host) ||
        (READ(mounted) && (READ(mounted) != canvas || READ(card_host) != host))) return -1;
    WRITE(card_host, host);
    WRITE(mounted_host, X70_CANVAS_CARD);
    WRITE(mounted_body, body);
    WRITE(mounted, canvas);
    WRITE(changed, 0);
    x70_canvas_redraw();
    return 0;
}

int x70_canvas_close(void)
{
    if (!READ(mounted)) return 0;
    WRITE(mounted, (const struct x70_canvas *)0);
    WRITE(mounted_body, (const struct x70_canvas_rect *)0);
    WRITE(changed, 0);
    WRITE(card_host, (const struct x70_menu_item *)0);
    if (READ(mounted_host) == X70_CANVAS_OVERLAY && READ(x70_menu_overlay_item) == &overlay_bridge)
        x70_menu_internal_overlay_unmount(&overlay_bridge);
    if (!x70_canvas_internal_closing()) x70_menu_redraw();
    return 0;
}

int x70_canvas_leave(void)
{
    if (READ(mounted) && READ(mounted_host) == X70_CANVAS_CARD && x70_menu_close() != 0) return -1;
    return x70_canvas_close();
}

void x70_canvas_redraw(void)
{
    unsigned int pending;
    if (!READ(mounted)) return;
    pending = READ(changed);
    WRITE(changed, 1);
    if (!pending && !x70_canvas_internal_closing()) x70_menu_redraw();
}

static int visible(const struct x70_menu_item *host)
{
    if (!READ(mounted) || x70_canvas_internal_closing()) return 0;
    if (READ(mounted_host) == X70_CANVAS_OVERLAY)
        return host == &overlay_bridge && x70_menu_internal_overlay_screen() == host;
    return host == READ(card_host) && READ(menu_cursor.active_1368) &&
        x70_menu_internal_active_item() == host;
}

static void render_at(const struct x70_canvas *canvas, const struct x70_canvas_rect *body,
                       enum x70_canvas_host kind, const struct x70_canvas_colors *slot_colors)
{
    struct x70_canvas_context context;
    struct ov48b_palette_config saved_palette;
    struct ov48b_halfword_state saved_halfwords;
    unsigned int saved_bank;
    const struct x70_canvas_context *previous;
    void (*scope)(enum x70_canvas_host, int) = x70_canvas_theme_scope;
    void (*colors)(enum x70_canvas_host, struct x70_canvas_colors *) = x70_canvas_theme_colors;
    unsigned int i;
    if (drawing) return;
    if (kind == X70_CANVAS_OVERLAY) ordered_overlay();
    context.canvas = canvas;
    context.host = kind;
    context.body = *body;
    context.region = context.canvas->inset;
    context.region.x += context.body.x; context.region.y += context.body.y;
    context.origin_x = (short)ov48b_halfwords.values[6];
    context.origin_y = (short)ov48b_halfwords.values[7];
    context.bank = X70_MENU_BANK;
    context.colors = (struct x70_canvas_colors){{
        context.host == X70_CANVAS_CARD ? 0 : 7,
        context.host == X70_CANVAS_CARD ? 7 : 0,
        6, X70_TEXT_DIM, 0, 7}};
    saved_palette = ov48b_palette; saved_halfwords = ov48b_halfwords; saved_bank = ov48u_panel_font;
    if (scope) scope(context.host, 1);
    if (colors) colors(context.host, &context.colors);
    if (slot_colors) context.colors = *slot_colors;
    for (i = 0; i < X70_CANVAS_ROLES; ++i)
        if (context.colors.palette[i] < 0 || context.colors.palette[i] > X70_TEXT_DIM)
            context.colors.palette[i] = i == X70_CANVAS_PAPER ? 0 : 7;
    overlay_select_panel_font(context.bank);
    previous = drawing; drawing = &context;
    FM_LOG_VOID(context.canvas, context.canvas->draw, Callback_Draw, 0, 0, context.canvas->draw(&context, context.canvas->user));
    WRITE(changed, 0);
    drawing = previous;
    if (scope) scope(context.host, 0);
    overlay_select_panel_font(saved_bank);
    ov48b_palette = saved_palette; ov48b_halfwords = saved_halfwords;
}

static void render(const struct x70_menu_item *host)
{
    if (!visible(host)) return;
    rectangles = 0;
    render_at(READ(mounted), READ(mounted_body), READ(mounted_host), 0);
}
int x70_canvas_render(unsigned int slot)
{
    struct x70_canvas_rect body = {0,0,0,0};
    const struct x70_canvas *canvas;
    unsigned int bit, selected;
    if (!READ(slot_overlay) || x70_canvas_internal_closing() || drawing ||
        x70_menu_internal_overlay_screen() != READ(slot_overlay)) return 0;
    if (slot >= READ(slot_count)) return -1;
    bit = 1u << slot; selected = READ(slot_mask);
    if (!(selected & bit)) return 0;
    /* Once per selected slot: repeated first/only slot starts a fresh pass;
     * distinct selected slots share the 80-rectangle prefix in any order.
     * Omitted/invalid bodies still participate in pass completion. */
    if (!READ(rendered_mask) || (READ(rendered_mask) & bit)) { rectangles = 0; WRITE(rendered_mask, 0); }
    WRITE(rendered_mask, READ(rendered_mask) | bit);
    if ((READ(rendered_mask) & selected) == selected) WRITE(rendered_mask, 0);
    canvas = &READ(slot_table)[slot];
    if (FM_LOG_INT(canvas, canvas->body_fn, Callback_Query, 0, 0, canvas->body_fn(canvas->user, &body)) != 1) return 0;
    if (!valid(canvas, &body, 0)) {
        WRITE(canvas_status, READ(canvas_status) | X70_CANVAS_BAD_BODY);
        return -1;
    }
    render_at(canvas, &body, X70_CANVAS_OVERLAY, canvas->colors);
    return 1;
}
void x70_canvas_card_draw(const struct x70_menu_item *host) { render(host); }
static void overlay_draw(const struct x70_menu_item *host) { render(host); }

int x70_canvas_card_input(const struct x70_menu_item *host, unsigned int key, unsigned int phase)
{
    const struct x70_canvas *canvas;
    if (key < 2 || key > 5 || !visible(host) || phase == X70_MENU_KEY_RELEASE) return -1;
    canvas = READ(mounted);
    return canvas->input ? FM_LOG_INT(canvas, canvas->input, Callback_Input, (key | (phase << 16)), 1, canvas->input(key, phase, canvas->user)) : -1;
}
static int overlay_input(const struct x70_menu_item *host, unsigned int key, unsigned int phase)
{
    int result = x70_canvas_card_input(host, key, phase);
    if (key >= 2 && key <= 5 && phase == X70_MENU_KEY_PRESS && result == -1)
        WRITE(passed_keys, READ(passed_keys) | (1u << key));
    return result;
}
static const struct x70_menu_item overlay_bridge = {
    .label = "CUSTOM CANVAS", .draw = overlay_draw, .input = overlay_input,
};

/* Private overlay adapter: only this bridge opts into directional repeats.
 * Existing overlays retain their consumed-repeat behavior. */
int x70_canvas_overlay_repeats(const struct x70_menu_item *host)
{
    return host == &overlay_bridge && visible(host);
}
int x70_canvas_overlay_pass(unsigned int key, unsigned int phase)
{
    unsigned int bit;
    if (key < 2 || key > 5) return 0;
    bit = 1u << key;
    if (!(READ(passed_keys) & bit)) return 0;
    if (phase == X70_MENU_KEY_RELEASE) WRITE(passed_keys, READ(passed_keys) & ~bit);
    return 1;
}

static int usable(const struct x70_canvas_context *context, enum x70_canvas_role role)
{
    return context && context == drawing && role >= 0 && role < X70_CANVAS_ROLES;
}
static void bounds(const struct x70_canvas_context *context)
{
    int x = context->region.x + context->origin_x, y = context->region.y + context->origin_y;
    int right = x + context->region.width, bottom = y + context->region.height;
    if (x < 0) x = 0; if (y < 0) y = 0;
    if (right > 640) right = 640; if (bottom > 480) bottom = 480;
    overlay_set_drawing_bounds(x, y, right > x ? right - x : 1, bottom > y ? bottom - y : 1);
    ov48b_palette.flags |= 0x40;
    ov48b_palette.reuse_disabled = 1;
}
static void objects(const struct x70_canvas_context *context, struct ov48b_resource_object *previous)
{
    struct ov48b_resource_object *object = previous ? previous->next : ov48b_object_lists[context->bank].head;
    unsigned int count = 0;
    while (object && count++ < 128) {
        object->enabled = context->host == X70_CANVAS_CARD;
        if (object == ov48b_object_lists[context->bank].tail) break;
        object = object->next;
    }
}

int x70_canvas_fill(const struct x70_canvas_context *context, int x, int y, int width, int height,
                    enum x70_canvas_role role, unsigned int alpha)
{
    struct ov48b_resource_object *previous;
    int right, bottom;
    if (!usable(context, role) || width <= 0 || height <= 0 || alpha > 255 ||
        x < -640 || y < -480 || width > 1280 || height > 960 || x > 640 || y > 480) return -1;
    right = x + width; bottom = y + height;
    if (x < 0) x = 0; if (y < 0) y = 0;
    if (right > context->region.width) right = context->region.width;
    if (bottom > context->region.height) bottom = context->region.height;
    if (right <= x || bottom <= y) return 0;
    if (rectangles == 80) {
        WRITE(canvas_status, READ(canvas_status) | X70_CANVAS_RECTANGLE_OVERFLOW);
        return -1;
    }
    ++rectangles;
    bounds(context);
    previous = ov48b_object_lists[context->bank].tail;
    overlay_fill_pixel_rectangle(context->region.x + x, context->region.y + y,
        context->region.x + right - 1, context->region.y + bottom - 1,
        context->bank, context->colors.palette[role], alpha);
    objects(context, previous);
    return 1;
}

/* Chrome is a named stock paint, separate from the graphics-slot budget.
 * The consumer calls this from its overlay pass, before graphics/text. */
int x70_canvas_plate(enum x70_canvas_plate_role role, const struct x70_canvas_rect *rect)
{
    static const unsigned char ink[X70_CANVAS_PLATES] = {0, 7, 7, 0, 0};
    static const unsigned char alpha[X70_CANVAS_PLATES] = {76, 153, 229, 191, 127};
    struct x70_canvas_context context;
    struct ov48b_palette_config palette;
    struct ov48b_halfword_state halfwords;
    struct ov48b_resource_object *previous;
    unsigned int bank;
    int x, y, right, bottom;
    if (x70_canvas_internal_closing() || !x70_menu_internal_overlay_screen()) return 0;
    if (drawing || !rect || role < 0 || role >= X70_CANVAS_PLATES ||
        rect->width <= 0 || rect->height <= 0 || rect->width > 1280 || rect->height > 960 ||
        rect->x < -640 || rect->x > 640 || rect->y < -480 || rect->y > 480) return -1;
    x = rect->x; y = rect->y; right = x + rect->width; bottom = y + rect->height;
    if (x < 0) x = 0; if (y < 0) y = 0;
    if (right > 640) right = 640; if (bottom > 480) bottom = 480;
    if (right <= x || bottom <= y) return 0;
    ordered_overlay();
    palette = ov48b_palette; halfwords = ov48b_halfwords; bank = ov48u_panel_font;
    context.host = X70_CANVAS_OVERLAY;
    context.region = (struct x70_canvas_rect){x, y, right - x, bottom - y};
    context.origin_x = (short)halfwords.values[6]; context.origin_y = (short)halfwords.values[7];
    context.bank = X70_MENU_BANK;
    overlay_select_panel_font(context.bank);
    bounds(&context);
    previous = ov48b_object_lists[context.bank].tail;
    overlay_fill_pixel_rectangle(x, y, right - 1, bottom - 1, context.bank, ink[role], alpha[role]);
    objects(&context, previous);
    overlay_select_panel_font(bank);
    ov48b_palette = palette; ov48b_halfwords = halfwords;
    return 1;
}
