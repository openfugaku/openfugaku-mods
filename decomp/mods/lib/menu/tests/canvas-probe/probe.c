#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "x70_canvas.h"
extern struct x70_menu_node ui_shooting_menu_node;
extern const struct x70_menu_item cp_card;
X70_SHARED unsigned int cp_draws, cp_keys, cp_key, cp_phase, cp_mode;
X70_SHARED unsigned int cp_scope, cp_scope_calls, cp_theme, cp_host;
X70_SHARED unsigned int cp_edit;
X70_SHARED int cp_budget_result;
X70_SHARED int cp_origin[2], cp_results[3];
X70_SHARED const struct x70_canvas_context *cp_last_context;
static void draw(const struct x70_canvas_context *context, void *user)
{
    (void)user;
    ++cp_draws; cp_host = context->host;
    cp_origin[0] = context->origin_x; cp_origin[1] = context->origin_y;
    cp_last_context = context;
    cp_results[0] = x70_canvas_fill(context, -10, -10, 200, 150, X70_CANVAS_PAPER, 191);
    cp_results[1] = x70_canvas_fill(context, 12 + cp_edit % 16, 12, 8, 8, X70_CANVAS_SELECTED_PAPER, 255);
    cp_results[2] = x70_canvas_fill(context, 300, 300, 2, 2, X70_CANVAS_INK, 255);
    if (cp_mode == 4) {
        unsigned int i;
        for (i = 0; i < 82; ++i)
            cp_budget_result = x70_canvas_fill(context, i, 32, 1, 1, X70_CANVAS_INK, 255);
    }
}
static int input(unsigned int key, unsigned int phase, void *user)
{
    (void)user; ++cp_keys; cp_key = key; cp_phase = phase;
    if (key == 4 && cp_mode == 2) { x70_canvas_leave(); return 1; }
    if (key == 5 && cp_mode) { x70_canvas_close(); return X70_MENU_KEY_TO_STOCK(4); }
    if (key == 3 && cp_mode == 3) return -1;
    ++cp_edit;
    x70_canvas_redraw();
    return 1;
}
const struct x70_canvas_rect cp_bottom_body = {0, 228, 640, 212};
const struct x70_canvas_rect cp_card_body = {80, 72, 540, 336};
const struct x70_canvas cp_live = {
    .inset = {240, 12, 160, 120}, .draw = draw, .input = input,
};
const struct x70_canvas cp_graph = {
    .inset = {240, 24, 160, 120}, .draw = draw, .input = input,
};
static void scope(enum x70_canvas_host host, int enter)
{
    (void)host; cp_scope += enter ? 1 : -1; ++cp_scope_calls;
}
static void colors(enum x70_canvas_host host, struct x70_canvas_colors *colors)
{
    (void)host;
    if (cp_theme) colors->palette[X70_CANVAS_INK] = 0;
}
static void cp_theme_init(void)
{
    x70_canvas_theme_scope = scope;
    x70_canvas_theme_colors = colors;
}
FM_ON(FM_BootSettings, cp_theme_init);
static int open_live(const struct x70_menu_item *item, int event)
{
    (void)item; (void)event;
    if (x70_canvas_open_overlay(&cp_live, &cp_bottom_body) != 0) return 1;
    return X70_MENU_KEY_TO_STOCK(9);
}
static int open_card(const struct x70_menu_item *item, int event)
{
    (void)event;
    return x70_canvas_open_card(&cp_graph, item, &cp_card_body) == 0 ? -1 : 1;
}
static const struct x70_menu_page page = { .title = "CANVAS CARD" };
X70_MENU_ITEM(cp_action, COMMAND) = {
    .parent = &ui_shooting_menu_node, .key = 0x182,
    .label = "LIVE CANVAS", .activate = open_live,
};
X70_MENU_ITEM(cp_card, PAGE) = {
    .parent = &ui_shooting_menu_node, .key = 0x181,
    .label = "CANVAS CARD", .page = &page, .activate = open_card,
    .draw = x70_canvas_card_draw, .input = x70_canvas_card_input,
};
X70_MENU_ITEM(cp_legend, INFO) = {
    .parent_item = &cp_card, .key = 0, .label = "GRAPH",
};
__attribute__((section(".text.x70mod_runtime")))
int cp_status(void) { return x70_canvas_active(); }
