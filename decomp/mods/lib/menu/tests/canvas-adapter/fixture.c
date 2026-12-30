#include "api.h"
#include "x70_canvas.h"
#include "x70_menu.h"
extern struct x70_menu_node ui_shooting_menu_node;

X70_SHARED unsigned int ad_draws[5], ad_bodies[5], ad_input, ad_key, ad_phase;
X70_SHARED unsigned int ad_budget, ad_order[8], ad_order_count, ad_omit;
X70_SHARED int ad_dx, ad_invalid, ad_results[5];
X70_SHARED const struct x70_canvas_context *ad_context;
static const struct x70_canvas_colors home_colors = {{0,7,0x39,0,0,7}};
static const struct x70_canvas_colors panel_colors = {{7,0,0x39,7,0,7}};
static int body(void *user, struct x70_canvas_rect *out)
{
    unsigned int slot = (unsigned int)user;
    ++ad_bodies[slot];
    if (ad_omit & (1u << slot)) return 0;
    *out = slot ? (struct x70_canvas_rect){0,228,640,212} :
        (struct x70_canvas_rect){120 + ad_dx,210,376,140};
    if (ad_invalid) out->width = 0;
    return 1;
}
static void graphic(const struct x70_canvas_context *context, void *user)
{
    unsigned int i, slot = (unsigned int)user;
    ++ad_draws[slot]; ad_context = context;
    if (ad_order_count < 8) ad_order[ad_order_count++] = 10 + slot;
    ad_results[0] = x70_canvas_fill(context,-5,-6,90,70,X70_CANVAS_INK,70);
    ad_results[1] = x70_canvas_fill(context,10,11,5,7,X70_CANVAS_PAPER,128);
    ad_results[2] = x70_canvas_fill(context,20,21,6,8,X70_CANVAS_ACCENT,160);
    if (ad_budget)
        for (i=0;i<50;++i) ad_results[3] = x70_canvas_fill(context,i,30,1,1,X70_CANVAS_INK,230);
}
const struct x70_canvas ad_slots[] = {
    {.inset={24,48,328,80}, .user=(void *)0, .draw=graphic, .body_fn=body, .colors=&home_colors},
    {.inset={40,16,330,180}, .user=(void *)1, .draw=graphic, .body_fn=body, .colors=&panel_colors},
    {.inset={470,22,140,140}, .user=(void *)2, .draw=graphic, .body_fn=body, .colors=&panel_colors},
    {.inset={480,32,120,120}, .user=(void *)3, .draw=graphic, .body_fn=body, .colors=&panel_colors},
    {.inset={40,16,560,120}, .user=(void *)4, .draw=graphic, .body_fn=body, .colors=&panel_colors},
};
static void overlay_draw(const struct x70_menu_item *item)
{
    unsigned int i;
    (void)item;
    ad_order_count = 0; ad_order[ad_order_count++] = 1; /* Consumer background boundary. */
    for (i=0;i<5;++i) x70_canvas_render(i);
    ad_order[ad_order_count++] = 2; /* Consumer text boundary. */
}
static int overlay_input(const struct x70_menu_item *item, unsigned int key, unsigned int phase)
{
    (void)item; ++ad_input; ad_key=key; ad_phase=phase;
    return key==3 ? 1 : -1; /* Existing consumer input; slot inputs are NULL. */
}
const struct x70_menu_item ad_overlay = {.label="ADAPTER", .draw=overlay_draw, .input=overlay_input};
__attribute__((section(".text.x70mod_runtime")))
int ad_mount(void) { return x70_canvas_mount(&ad_overlay,ad_slots,5); }
__attribute__((section(".text.x70mod_runtime")))
int ad_open(void) { return x70_menu_overlay_open_flags(&ad_overlay,X70_MENU_OVERLAY_HIDE_INFO); }
static int ad_open_from_menu(const struct x70_menu_item *item, int event)
{
    (void)item; (void)event;
    return ad_open()==0 ? X70_MENU_KEY_TO_STOCK(9) : 1;
}
X70_MENU_ITEM(ad_menu_item, COMMAND) = {
    .parent=&ui_shooting_menu_node, .key=0x180,
    .label="CANVAS ADAPTER", .activate=ad_open_from_menu,
};
__attribute__((section(".text.x70mod_runtime")))
int ad_select(unsigned int mask) { return x70_canvas_select(mask); }
__attribute__((section(".text.x70mod_runtime")))
int ad_render(unsigned int slot) { return x70_canvas_render(slot); }
__attribute__((section(".text.x70mod_runtime")))
void ad_changed(void) { x70_canvas_changed(31); }
__attribute__((section(".text.x70mod_runtime")))
int ad_unmount(void) { return x70_canvas_unmount(); }
__attribute__((section(".text.x70mod_runtime")))
unsigned int ad_status(void) { return x70_canvas_status(); }
__attribute__((section(".text.x70mod_runtime")))
void ad_clear(void) { x70_canvas_clear_status(~0u); }
