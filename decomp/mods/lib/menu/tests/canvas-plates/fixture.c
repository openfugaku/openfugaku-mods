#include "api.h"
#include "x70_canvas.h"
#include "x70_text.h"
#include "../../canvas_submit_internal.h"
#include "../../canvas_native_internal.h"
#include "ui/render/ov48b_state.h"
extern struct x70_menu_node ui_shooting_menu_node;
extern unsigned char stock_film_picker_packets[];
static const struct x70_canvas_rect title = {90,10,350,39};
static const struct x70_canvas_rect name = {190,218,270,43};
static const struct x70_canvas_rect body = {190,262,270,108};
static const struct x70_canvas_rect band = {0,400,640,40};
static const struct x70_canvas_rect column = {470,266,50,50};
/* Original registered X70 1.10 picker table, matching decomp C:
 * status_panel_01b04024:sprite_table, 72 packets of 92 bytes. No copy/patch. */
X70_SHARED unsigned int plate_reference;
static int slot_body(void *user,struct x70_canvas_rect *out)
{
    (void)user; *out=(struct x70_canvas_rect){0,228,640,212}; return 1;
}
static void accent(const struct x70_canvas_context *context,void *user)
{
    (void)user; x70_canvas_fill(context,0,0,10,6,X70_CANVAS_ACCENT,255);
}
static const struct x70_canvas accent_slot[]={
    {.inset={460,9,10,6},.draw=accent,.body_fn=slot_body}, /* NULL colors: default roles */
};
static const struct x70_menu_item plate_overlay;
static int mount(void)
{
    if (x70_canvas_mount(&plate_overlay,accent_slot,1)) return -1;
    return x70_canvas_select(1);
}
X70_SHARED unsigned int plate_submit_calls,plate_submit_bank,plate_submit_reuse;
extern int ov48u_panel_font;
static int submit_text(void *data)
{
    struct native_canvas_packet packet;
    (void)data;
    ++plate_submit_calls;
    plate_submit_bank=ov48u_panel_font;
    plate_submit_reuse=ov48b_palette.reuse_disabled;
    packet=*(const struct native_canvas_packet *)(stock_film_picker_packets+8*92);
    packet.attribute=1; packet.id=0xc60; packet.x=160; packet.y=228;
    overlay_draw_canvas_packet(&packet);
    return 1;
}
static void draw(const struct x70_menu_item *item)
{
    (void)item;
    if (READ(plate_reference)==7 || READ(plate_reference)==8) {
        static const struct x70_canvas_rect overlap={120,200,300,120};
        if (READ(plate_reference)==7) x70_canvas_plate(X70_CANVAS_PLATE_BAND,&overlap);
        else overlay_fill_pixel_rectangle(120,200,419,319,X70_MENU_BANK,0,191);
        overlay_fill_pixel_rectangle(140,220,389,279,X70_MENU_BANK,7,255);
        x70_canvas_internal_submit(submit_text,0);
        overlay_fill_pixel_rectangle(150,242,179,255,X70_MENU_BANK,6,255);
        return;
    }
    if (READ(plate_reference)==3 || READ(plate_reference)==4) {
        static const struct x70_canvas_rect overlap={120,200,300,120};
        if (READ(plate_reference)==3) x70_canvas_plate(X70_CANVAS_PLATE_BAND,&overlap);
        else overlay_fill_pixel_rectangle(120,200,419,319,X70_MENU_BANK,0,191);
        overlay_fill_pixel_rectangle(140,220,299,279,X70_MENU_BANK,7,255);
        x70_text_draw(160,228,"ORDER",0,7,0,X70_TEXT_LEFT);
        return;
    }
    if (READ(plate_reference) && READ(plate_reference)!=5) {
        overlay_set_dimensions(640,480);
        overlay_draw_canvas_packet(stock_film_picker_packets + 5*92);
        overlay_draw_canvas_packet(stock_film_picker_packets + 7*92);
        overlay_draw_canvas_packet(stock_film_picker_packets + 9*92);
        if (READ(plate_reference)==6) overlay_draw_canvas_packet(stock_film_picker_packets + 51*92);
        overlay_fill_pixel_rectangle(0,400,639,439,X70_MENU_BANK,0,191);
        if (READ(plate_reference)==2) overlay_draw_canvas_packet(stock_film_picker_packets + 11*92);
        else overlay_fill_pixel_rectangle(460,237,469,242,X70_MENU_BANK,6,255);
        return;
    }
    x70_canvas_plate(X70_CANVAS_PLATE_TITLE,&title);
    x70_canvas_plate(X70_CANVAS_PLATE_NAME,&name);
    x70_canvas_plate(X70_CANVAS_PLATE_BODY,&body);
    x70_canvas_plate(X70_CANVAS_PLATE_BAND,&band);
    if (READ(plate_reference)==5) x70_canvas_plate(X70_CANVAS_PLATE_COLUMN,&column);
    x70_canvas_render(0);
}
static const struct x70_menu_item plate_overlay = {.draw=draw};
static int open(const struct x70_menu_item *item,int event)
{
    (void)item; (void)event;
    if (mount()) return 1;
    return x70_menu_overlay_open_flags(&plate_overlay,X70_MENU_OVERLAY_HIDE_INFO) ? 1 : X70_MENU_KEY_TO_STOCK(9);
}
X70_MENU_ITEM(plate_action, COMMAND) = {.parent=&ui_shooting_menu_node,.key=0x184,.label="PLATES",.activate=open};
__attribute__((section(".text.x70mod_runtime")))
int plate_probe(unsigned int operation, unsigned int role, const struct x70_canvas_rect *rect)
{
    if (operation==0 && mount()) return -1;
    if (operation==0) return x70_menu_overlay_open_flags(&plate_overlay,X70_MENU_OVERLAY_HIDE_INFO);
    if (operation==1) return x70_canvas_plate(role,rect);
    if (operation==5) return x70_canvas_internal_submit(submit_text,0);
    if (operation==4) { overlay_get_palette_rgb(role,(void *)rect); return 0; }
    if (operation==3) { WRITE(plate_reference,role); x70_menu_redraw(); return 0; }
    x70_canvas_unmount(); x70_menu_overlay_close(); return 0;
}
