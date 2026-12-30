#include "api.h"
#include "x70_canvas.h"
#include "x70_resources.h"
#include "x70_text.h"
#include "ui/menus/selection_renderer_views.h"
#include "ui/menus/ui_drawing.h"
#include "../../canvas_native_internal.h"
#include "../../canvas_submit_internal.h"
#include "ui/render/ov48b_state.h"
extern const struct native_canvas_packet x70_canvas_picker_packets[];
extern struct x70_menu_node ui_shooting_menu_node;
int x70_canvas_overlay_order_begin(void);
void x70_canvas_overlay_order_end(void);
#define NATIVE_HELP_FIRST 0xf000u
X70_SHARED unsigned int native_mode,native_changed,native_provider_calls,native_gallery_first,native_tagging;
static const char *provider(const struct x70_text_resource *resource)
{
    (void)resource;
    WRITE(native_provider_calls,READ(native_provider_calls)+1);
    return READ(native_changed)==2 ? "WWWWWWWWW" : READ(native_changed) ? "ii" : "WW";
}
X70_TEXT_RESOURCE(native_dynamic)={.magic=X70_TEXT_RESOURCE_MAGIC,.text_fn=provider};
X70_TEXT_RESOURCE(native_name)={.magic=X70_TEXT_RESOURCE_MAGIC,.text="\xef\x81\xb1/SOFT"};
X70_TEXT_RESOURCE(native_body)={.magic=X70_TEXT_RESOURCE_MAGIC,.text="Softer color and"};
X70_TEXT_RESOURCE(native_title)={.magic=X70_TEXT_RESOURCE_MAGIC,.text="FILM SIMULATION"};
extern struct x70_menu_node ui_shooting_menu_node;
unsigned int x70_menu_item_label_resource(const struct x70_menu_item *);
static const struct x70_menu_page native_row_page={.title="ROW FIT"};
X70_MENU_ITEM(native_row_card, PAGE)={.parent=&ui_shooting_menu_node,.key=0x181,
    .label="ROW FIT",.page=&native_row_page};
X70_MENU_ITEM(native_row_iso, INFO)={.parent_item=&native_row_card,.key=0,
    .label="ISO",.icon_resource=0x9e9};
X70_MENU_ITEM(native_row_save, INFO)={.parent_item=&native_row_card,.key=1,
    .label="SAVE CURRENT SETTINGS",.icon_resource=0x521};
X70_MENU_ITEM(native_row_choose, INFO)={.parent_item=&native_row_card,.key=2,
    .label="CHOOSE FROM SD CARD",.icon_resource=X70_MENU_BITMAP(0x15d)};
X70_MENU_ITEM(native_row_save_new, INFO)={.parent_item=&native_row_card,.key=3,
    .label="SAVE AS NEW RECIPE",.icon_resource=X70_MENU_BITMAP(0x150)};
X70_MENU_ITEM(native_row_clear, INFO)={.parent_item=&native_row_card,.key=4,
    .label="CLEAR SLOT",.icon_resource=X70_MENU_BITMAP(0x45c)};
X70_TEXT_RESOURCE(native_long_name)={.magic=X70_TEXT_RESOURCE_MAGIC,.text="Kodachrome 64"};
X70_SHARED unsigned int native_resource_widths[3];
static struct ov48b_resource_object *native_row_objects[5];
X70_SHARED struct ov48b_resource_object native_row_snapshots[5];
X70_SHARED unsigned short native_row_metrics[5][7][2];
static const char *const resource_names[]={"Kodachrome 64","Neutral Color","Warm Color"};
X70_TEXT_RESOURCE(native_label_iso)={.magic=X70_TEXT_RESOURCE_MAGIC,.text="ISO",.row_label=1};
X70_TEXT_RESOURCE(native_off)={.magic=X70_TEXT_RESOURCE_MAGIC,.text="OFF"};
void x70_resources_tree_row_resource(int,int,unsigned int,int);
void x70_resources_tree_aligned_resource(int,int,int,int,int,int,unsigned int,short,unsigned short,unsigned short);
/* A row label and a right-aligned value, through the menu tree's draw hooks. */
X70_TEXT_RESOURCE(native_fit_label)={.magic=X70_TEXT_RESOURCE_MAGIC,.text="WWWWWWWWWWWW"};
X70_TEXT_RESOURCE(native_fit_wide_label)={.magic=X70_TEXT_RESOURCE_MAGIC,.text="WWWWWWWWWWWWWWWWW"};
X70_TEXT_RESOURCE(native_fit_short)={.magic=X70_TEXT_RESOURCE_MAGIC,.text="WW"};
X70_TEXT_RESOURCE(native_fit_long)={.magic=X70_TEXT_RESOURCE_MAGIC,.text="WWWWWWWW"};
void x70_resources_tree_item(const struct item_019c *);
int x70_resources_tree_selection_value(struct ov48u_selection_value_request *);
static const struct x70_canvas_hint hints[]={{X70_CANVAS_HINT_BACK,"EXIT"}};
static const struct x70_canvas_hint apply_hints[]={
    {X70_CANVAS_HINT_OK,"SET"},{X70_CANVAS_HINT_BACK,"CANCEL"},
};
static const struct x70_canvas_hint wide_hints[]={
    {X70_CANVAS_HINT_BACK,"WWWWWWWWWWWWWWWWWWWWWW"},
};
static const char *const samples[]={"WWii","WiW","iii"};
#define WIDTH_ROW { \
    {.magic=X70_TEXT_RESOURCE_MAGIC,.text="WWii"}, \
    {.magic=X70_TEXT_RESOURCE_MAGIC,.text="WiW"}, \
    {.magic=X70_TEXT_RESOURCE_MAGIC,.text="iii"}, \
}
static const struct x70_text_resource width_resources[5][3]={
    WIDTH_ROW,WIDTH_ROW,WIDTH_ROW,WIDTH_ROW,WIDTH_ROW,
};
X70_SHARED unsigned int native_widths[15],native_draw_results[15];
X70_SHARED char native_reference[5][32];
static const struct x70_text_resource truncate_resources[5]={
    {.magic=X70_TEXT_RESOURCE_MAGIC,.text="WWWWWWWWWWWWWWWWWWWWWWWW"},
    {.magic=X70_TEXT_RESOURCE_MAGIC,.text="WWWWWWWWWWWWWWWWWWWWWWWW"},
    {.magic=X70_TEXT_RESOURCE_MAGIC,.text="WWWWWWWWWWWWWWWWWWWWWWWW"},
    {.magic=X70_TEXT_RESOURCE_MAGIC,.text="WWWWWWWWWWWWWWWWWWWWWWWW"},
    {.magic=X70_TEXT_RESOURCE_MAGIC,.text="WWWWWWWWWWWWWWWWWWWWWWWW"},
};
static struct x70_text_resource reference_resources[5];
static unsigned short gallery[16][3];
static const struct x70_menu_item native_overlay;
static int slot_body(void *user,struct x70_canvas_rect *body)
{
    (void)user;*body=(struct x70_canvas_rect){440,260,80,40};return 1;
}
static void slot_draw(const struct x70_canvas_context *context,void *user)
{
    (void)user;x70_canvas_fill(context,0,0,20,20,X70_CANVAS_ACCENT,255);
}
static const struct x70_canvas slots[]={
    {.inset={0,0,80,40},.draw=slot_draw,.body_fn=slot_body},
};
static void plates(void)
{
    const struct x70_canvas_rect title={90,10,350,39},name={190,218,270,43},body={190,262,270,108};
    x70_canvas_plate(X70_CANVAS_PLATE_TITLE,&title);
    x70_canvas_plate(X70_CANVAS_PLATE_NAME,&name);
    x70_canvas_plate(X70_CANVAS_PLATE_BODY,&body);
}
static int stock_picker_text(void *data)
{
    struct native_canvas_packet packet;
    (void)data;
    packet=x70_canvas_picker_packets[6];packet.attribute=1;
    overlay_draw_canvas_packet(&packet);
    packet=x70_canvas_picker_packets[8];packet.id=0xc60;packet.attribute=1;
    overlay_draw_canvas_packet(&packet);
    packet=x70_canvas_picker_packets[10];packet.id=0x3fb;packet.attribute=1;
    overlay_draw_canvas_packet(&packet);
    return 1;
}
static int stock_help(void *data)
{
    unsigned int resource=*(const unsigned int *)data;
    overlay_draw_resource_at_grid(resource,1,19);return 1;
}
static void snapshot_row(unsigned int index,struct ov48b_resource_object *object)
{
    unsigned int i,repeat;
    const char *letters="SACHOEI";
    native_row_snapshots[index]=*object;
    for (i=0;i<7;++i) for (repeat=0;repeat<2;++repeat) {
        struct ov48b_resource_object sample=*object;
        unsigned short glyphs[3]={(unsigned short)letters[i],repeat ? (unsigned short)letters[i] : 0,0};
        unsigned short width=0,height=0;
        sample.text=glyphs;
        if (ov48b_object_text_size(&sample,&width,&height)) native_row_metrics[index][i][repeat]=width;
    }
}
static void consumer_row(const struct x70_menu_item *row,int y)
{
    struct item_019c item;
    overlay_initialize_resource_item(&item);
    item.id_04=x70_menu_item_label_resource(row);item.x_10=100;item.y_12=y;
    item.halign_20=4;item.valign_24=3;item.value_3c=1;
    x70_resources_tree_item(&item);
}
static void draw_content(const struct x70_menu_item *item)
{
    unsigned int i;
    (void)item;
    if (READ(native_mode)==25) {
        const struct x70_menu_item *rows[]={&native_row_save,&native_row_choose,&native_row_save_new,&native_row_clear};
        unsigned int index;
        overlay_select_panel_font(1);overlay_set_descriptor_highlight(1,0);
        overlay_fill_pixel_rectangle(80,24,619,71,1,7,255);
        overlay_draw_grid_resource_with_mode(6,2,0x521,1);
        native_row_objects[4]=ov48b_object_lists[1].tail;snapshot_row(4,native_row_objects[4]);
        for (index=0;index<4;++index) {
            int y=96+72*index;
            overlay_fill_pixel_rectangle(80,y,619,y+47,1,7,255);
            consumer_row(rows[index],y);
            native_row_objects[index]=ov48b_object_lists[1].tail;snapshot_row(index,native_row_objects[index]);
        }
        return;
    }
    if (READ(native_mode)==30 || READ(native_mode)==31) {
        unsigned int index;
        overlay_select_panel_font(1);
        overlay_set_descriptor_highlight(READ(native_mode)==31,0);
        for (index=0;index<3;++index) {
            int y=192+48*index;
            overlay_fill_pixel_rectangle(240,y,619,y+47,1,7,255);
            WRITE(native_resource_widths[index],x70_text_native_current(262,y,resource_names[index],X70_TEXT_LEFT));
        }
        return;
    }
    if (READ(native_mode)>=26 && READ(native_mode)<=29) {
        struct ov48u_selection_value_request request={0};
        unsigned int stock=!(READ(native_mode)&1),selected=READ(native_mode)>=28;
        overlay_select_panel_font(1);
        overlay_set_descriptor_highlight(selected,0);
        overlay_fill_pixel_rectangle(80,24,619,71,1,7,255);
        overlay_fill_pixel_rectangle(80,96,619,143,1,7,255);
        overlay_fill_pixel_rectangle(240,192,619,239,1,7,255);
        if (stock) {
            overlay_draw_grid_resource_with_mode(6,5,0x522,1);
            overlay_draw_pixel_resource_default(262,192,0x15);
            overlay_draw_pixel_resource_default(80,24,0xc27);
        } else {
            consumer_row(&native_row_iso,96);
            request.event=0x7fff;request.setting=0x7fff;request.column=13;request.row=9;
            request.brackets=selected;request.resource=X70_RESOURCE_ID(native_off);
            x70_resources_tree_selection_value(&request);
            x70_text_native_current(80,24,"FILM SIMULATION",X70_TEXT_LEFT);
        }
        return;
    }
    if (READ(native_mode)==21 || READ(native_mode)==24) {
        unsigned int role;
        x70_canvas_clear_native_status(3);
        for (role=0;role<5;++role) {
            int y=64+64*role;
            const struct x70_text_resource *text=&truncate_resources[role];
            overlay_fill_pixel_rectangle(80,y,639,y+47,1,
                role==X70_CANVAS_TEXT_NAME || role==X70_CANVAS_TEXT_BODY ? 7 : 0,255);
            if (READ(native_mode)==24) {
                reference_resources[role].magic=X70_TEXT_RESOURCE_MAGIC;
                reference_resources[role].text=native_reference[role];
                text=&reference_resources[role];
            }
            WRITE(native_draw_results[role],x70_canvas_text(role,80,y,text,X70_CANVAS_TEXT_LEFT));
        }
        return;
    }
    if (READ(native_mode)==22 || READ(native_mode)==23) {
        plates();x70_canvas_clear_native_status(3);
        if (READ(native_mode)==23) WRITE(native_draw_results[0],x70_canvas_help_bar(wide_hints,1));
        return;
    }
    if (READ(native_mode)==20) {
        unsigned int role,sample;
        for (role=0;role<5;++role) for (sample=0;sample<3;++sample) {
            int x=32+192*sample,y=64+64*role;
            unsigned int background=role==X70_CANVAS_TEXT_NAME || role==X70_CANVAS_TEXT_BODY ? 7 : 0;
            overlay_fill_pixel_rectangle(x,y,x+159,y+47,1,background,255);
            WRITE(native_widths[role*3+sample],x70_canvas_text_width(role,samples[sample]));
            WRITE(native_draw_results[role*3+sample],x70_canvas_text(role,x,y,&width_resources[role][sample],X70_CANVAS_TEXT_LEFT));
        }
        return;
    }
    if (READ(native_mode)==3 || READ(native_mode)==4 || READ(native_mode)==10 || READ(native_mode)==11) {
        /* Match the editor: plates, ordinary fills, text, slot, help last.
         * None covers the footer; its own native backing must cover it. */
        plates();
        overlay_fill_pixel_rectangle(400,180,459,199,1,7,255);
        x70_canvas_text(X70_CANVAS_TEXT_TITLE,100,15,&native_title,X70_CANVAS_TEXT_LEFT);
        x70_canvas_text(X70_CANVAS_TEXT_NAME,200,225,&native_name,X70_CANVAS_TEXT_LEFT);
        x70_canvas_text(X70_CANVAS_TEXT_BODY,200,272,&native_body,X70_CANVAS_TEXT_LEFT);
        x70_canvas_render(0);
        if (READ(native_mode)==3) { const unsigned int resource=0x814;x70_canvas_internal_submit(stock_help,(void *)&resource); }
        else if (READ(native_mode)==4) x70_canvas_help_bar(hints,1);
        else if (READ(native_mode)==10) { const unsigned int resource=0x37;x70_canvas_internal_submit(stock_help,(void *)&resource); }
        else x70_canvas_help_bar(apply_hints,2);
        return;
    }
    if (READ(native_mode)==2) {
        for (i=0;i<16;++i) {
            struct ov48b_resource_object *old=ov48b_object_lists[1].tail,*object;
            gallery[i][0]=(READ(native_gallery_first) ? READ(native_gallery_first) : NATIVE_HELP_FIRST)+i; gallery[i][1]=0;
            ov48b_draw_grid_text(1,1,7,14,gallery[i]);
            object=ov48b_object_lists[1].tail;
            if (object && object!=old) {
                object->x=40+(i%4)*150;object->y=40+(i/4)*95;
                object->palette_width=30;object->palette_height=36;object->enabled=0;
            }
        }
        return;
    }
    plates();
    if (READ(native_mode)==0) {
        x70_canvas_internal_submit(stock_picker_text,0);
    } else {
        x70_canvas_text(X70_CANVAS_TEXT_TITLE,100,15,&native_title,X70_CANVAS_TEXT_LEFT);
        x70_canvas_text(X70_CANVAS_TEXT_NAME,200,225,&native_name,X70_CANVAS_TEXT_LEFT);
        x70_canvas_text(X70_CANVAS_TEXT_BODY,200,272,&native_body,X70_CANVAS_TEXT_LEFT);
    }
}
static void draw(const struct x70_menu_item *item)
{
    unsigned int i,mode=READ(native_mode);
    draw_content(item);
    if (!READ(native_tagging)) return;
    /* Fixture-only semantic publication tag, outside every compared crop.
     * Rejected help uses the same tag as its blank reference so the complete
     * frame can still prove that overflow submitted nothing. */
    if (mode==23) mode=22;
    for (i=0;i<5;++i) overlay_fill_pixel_rectangle(600+6*i,48,603+6*i,51,1,
        mode&(1u<<i) ? 7 : 0,255);
}
static const struct x70_menu_item native_overlay={.draw=draw};
static int open(const struct x70_menu_item *item,int event)
{
    (void)item;(void)event;
    x70_canvas_mount(&native_overlay,slots,1);x70_canvas_select(1);
    return x70_menu_overlay_open_flags(&native_overlay,X70_MENU_OVERLAY_HIDE_INFO) ? 1 : X70_MENU_KEY_TO_STOCK(9);
}
X70_MENU_ITEM(native_action, COMMAND)={.parent=&ui_shooting_menu_node,.key=0x180,.label="NATIVE TYPE",.activate=open};
__attribute__((section(".text.x70mod_runtime")))
int native_probe(unsigned int op,unsigned int a,unsigned int b,unsigned int c)
{
    if (op==0) {
        x70_canvas_mount(&native_overlay,slots,1);x70_canvas_select(1);
        return x70_menu_overlay_open_flags(&native_overlay,X70_MENU_OVERLAY_HIDE_INFO);
    }
    if (op==1) {WRITE(native_mode,a);x70_menu_redraw();return 0;}
    if (op==2) return x70_canvas_text(a,(int)b,(int)c,&native_dynamic,X70_CANVAS_TEXT_LEFT);
    if (op==3) return x70_canvas_text(X70_CANVAS_TEXT_NAME,300,200,&native_dynamic,a);
    if (op==4) {WRITE(native_changed,a);return 0;}
    if (op==30) {
        overlay_select_panel_font(1);
        x70_resources_tree_row_resource(6,3,b ? X70_RESOURCE_ID(native_fit_wide_label) : X70_RESOURCE_ID(native_fit_label),1);
        x70_resources_tree_aligned_resource(-20,0,3,0,4,3,a ? X70_RESOURCE_ID(native_fit_long) : X70_RESOURCE_ID(native_fit_short),
                                            0,100,100);
        return 0;
    }
    if (op==5) return ov48b_reset_object_banks();
    if (op==6) return x70_canvas_key_hint(0,432,a,"EXIT");
    if (op==7) return x70_canvas_help_bar(hints,1);
    if (op==9) {WRITE(native_gallery_first,a);return 0;}
    if (op==10) return x70_canvas_help_bar(apply_hints,2);
    if (op==11) return b<3 ? x70_canvas_text_width(a,samples[b]) : -1;
    if (op==12) return x70_canvas_help_bar(wide_hints,1);
    if (op==13) return x70_canvas_native_status();
    if (op==14) {x70_canvas_clear_native_status(a);return 0;}
    if (op==15) return x70_canvas_text_width(a,"W");
    if (op==16) {
        unsigned int i;
        if (a>=5 || b>31) return -1;
        for (i=0;i<b;++i) native_reference[a][i]='W';
        native_reference[a][b]=0;return 0;
    }
    if (op==18) {WRITE(native_tagging,a);return 0;}
    if (op==25) {
        static char label[379];
        static const struct x70_canvas_hint capacity_hints[]={
            {X70_CANVAS_HINT_BACK,label},{X70_CANVAS_HINT_OK,"SET"},
        };
        unsigned int i;
        for (i=0;i<126;++i) {
            label[i*3]=0xef;label[i*3+1]=0x81;label[i*3+2]=0xb1;
        }
        label[378]=0;return x70_canvas_help_bar(capacity_hints,2);
    }
    if (op==24) {
        const struct x70_menu_item *rows[]={&native_row_iso,&native_row_save,&native_row_choose,
            &native_row_save_new,&native_row_clear};
        return a<5 ? x70_menu_item_label_resource(rows[a]) : 0;
    }
    if (op==27) {
        struct ov48b_resource_object object;
        unsigned short glyphs[3]={(unsigned short)b,c ? (unsigned short)b : 0,0};
        unsigned short width=0,height=0;
        if (a>=5 || !native_row_objects[a]) return -1;
        object=native_row_snapshots[a];object.text=glyphs;
        return ov48b_object_text_size(&object,&width,&height) ? width : -1;
    }
    if (op==26) return x70_text_native_row(100,96,"WWWWWWWWW",0xf03d,340);
    if (op==23) return x70_text_native_width("WiW");
    if (op==22) return (unsigned int)&ov48b_callback_state;
    if (op==20) return x70_text_native_width(a==0 ? "\xef\x80\xbd" : a==1 ? "ISO" : "\xef\x80\xbdISO");
    if (op==19) return x70_text_native_current(a,b,"WiW",c);
    if (op==17) {
        static char label[130];
        static const struct x70_canvas_hint capacity_hints[]={{X70_CANVAS_HINT_BACK,label}};
        unsigned int i;
        for (i=0;i<129;++i) label[i]='i';
        label[129]=0;return x70_canvas_help_bar(capacity_hints,1);
    }
    if (op==8) {
        const struct x70_canvas_rect rect={190,218,270,43};
        int result=0;
        if (!x70_canvas_overlay_order_begin()) return -1;
        result+=x70_canvas_plate(X70_CANVAS_PLATE_NAME,&rect);
        result+=x70_canvas_text(X70_CANVAS_TEXT_NAME,200,225,&native_dynamic,X70_CANVAS_TEXT_LEFT);
        result+=x70_canvas_plate(X70_CANVAS_PLATE_NAME,&rect);
        result+=x70_canvas_text(X70_CANVAS_TEXT_NAME,200,225,&native_dynamic,X70_CANVAS_TEXT_LEFT);
        x70_canvas_overlay_order_end();
        return result;
    }
    x70_menu_overlay_close();return 0;
}
