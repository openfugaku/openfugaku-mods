/* Native glyphs and stock font objects; no ASCII painter or hook sites. */
#include "api.h"
#include "canvas_native_internal.h"
#include "canvas_submit_internal.h"
#include "x70_resources.h"
#include "x70_text.h"
#include "x70_text_lease.h"
#include "ui/render/ov48b_state.h"
extern const struct native_canvas_packet x70_canvas_picker_packets[];
extern unsigned int x70_menu_close_pending;
extern unsigned int ov48u_panel_font;
const struct x70_menu_item *x70_menu_internal_overlay_screen(void);
int FM_ScreenOverlay_foregroundVisible(void);
#include "menu_text_target.h"
/* BACK EXIT footer: its text ID differs per body (menu-text generate.py). */
#define STOCK_HELP_RESOURCE MENU_TEXT_STOCK_HELP_FOOTER
#define STOCK_HELP_SPACE 0xe120u
#define STOCK_PICKER_BODY_WIDTH 21u /* effective stock ASTIA description font, packet fit */
struct native_text {
    const void *owner;
    unsigned int index;
    unsigned short glyphs[X70_CANVAS_NATIVE_GLYPHS+1];
};
/* One entry per stable (resource, index), independent of its position/role.
 * Recycled on subsequent passes; no growth as text changes. The entries are
 * leased from spare memory while a canvas, overlay screen or foreground can
 * draw text, and go back with their keys once none can (x70_text_lease.h). */
#define TEXT_BYTES (X70_CANVAS_NATIVE_RESOURCES * sizeof(struct native_text))
X70_SHARED static struct x70_text_lease text_lease;
FM_MEMORY_PLAN(text_plan, "menu/canvas-text", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES, "", FM_PLAN_DEVICE,
               TEXT_BYTES, 4, 1);
X70_SHARED static unsigned int text_count;
X70_SHARED static unsigned int native_status;
unsigned int x70_canvas_native_status(void) { return READ(native_status); }
void x70_canvas_clear_native_status(unsigned int mask)
{
    WRITE(native_status,READ(native_status)&~mask);
}
void x70_canvas_internal_native_flag(unsigned int flag)
{
    WRITE(native_status,READ(native_status)|flag);
}

static int encode(const char *text, unsigned short prefix, unsigned short *out)
{
    unsigned int prefix_count=prefix ? 2 : 0;
    int count;
    if (prefix) { out[0]=STOCK_HELP_SPACE;out[1]=prefix; }
    count=x70_text_encode_native(text,out+prefix_count,X70_CANVAS_NATIVE_GLYPHS-prefix_count);
    return count<0 ? count : count+prefix_count;
}
static struct native_text *buffer(const void *owner,unsigned int index)
{
    struct native_text *texts=X70_TEXT_LEASE_HOLD(&text_lease,FM_PLAN_RESERVE(text_plan,TEXT_BYTES));
    unsigned int i;
    if (!texts) { x70_canvas_internal_native_flag(X70_CANVAS_NATIVE_NO_MEMORY); return 0; }
    for (i=0;i<READ(text_count);++i)
        if (texts[i].owner==owner && texts[i].index==index) return &texts[i];
    if (i==X70_CANVAS_NATIVE_RESOURCES) return 0;
    texts[i].owner=owner; texts[i].index=index; WRITE(text_count,i+1);
    return &texts[i];
}
static int measure(unsigned int style,const unsigned short *text,struct ov48b_text_metrics *metrics)
{
    struct ov48b_text_configuration font={0};
    if (!ov48b_font_engine.handle) return 0;
    if (style==X70_CANVAS_NATIVE_HELP_STYLE) {
        font.width=ov48b_resource_cell_width(STOCK_HELP_RESOURCE);
        font.height=ov48b_resource_cell_height(STOCK_HELP_RESOURCE);
    } else {
        const struct native_canvas_packet *packet=&x70_canvas_picker_packets[style==X70_CANVAS_TEXT_BODY ? 10 :
            style==X70_CANVAS_TEXT_NAME ? 8 : 6];
        font.width=style==X70_CANVAS_TEXT_BODY ? STOCK_PICKER_BODY_WIDTH : packet->unknown_32;
        font.height=packet->unknown_30;
    }
    font.format=2;
    return ov48b_configure_font(&font) && ov48b_get_text_metrics(text,metrics);
}
/* Each overlay pass resolves its scene through lib/menu on the UI task,
 * outside any canvas draw. */
void x70_canvas_text_settle(void)
{
    if (x70_canvas_active() || x70_menu_internal_overlay_screen() ||
        FM_ScreenOverlay_foregroundVisible() || x70_menu_foreground_is_drawing())
        return;
    if (x70_text_lease_settle(&text_lease,TEXT_BYTES)) WRITE(text_count,0);
}
int x70_canvas_text_width(enum x70_canvas_text_role role,const char *text)
{
    struct ov48b_text_metrics metrics={0};
    unsigned short encoded[X70_CANVAS_NATIVE_GLYPHS+1];
    int count;
    if (role<0 || role>=X70_CANVAS_TEXT_ROLES) return -1;
    count=encode(text,0,encoded);
    if (count<=0) return count;
    if (!measure(role,encoded,&metrics)) return -1;
    return metrics.width;
}
static void paint(struct ov48b_resource_object *object,unsigned int value,unsigned int color)
{
    /* Actual +0x57 font paint bytes are R,G,B,A (stock packet/object dump),
     * despite the provisional components_high_to_low field name. */
    object->components_high_to_low[color][0]=value>>24;
    object->components_high_to_low[color][1]=value>>16;
    object->components_high_to_low[color][2]=value>>8;
    object->components_high_to_low[color][3]=(value&255)*255/100;
}
int x70_canvas_internal_native_text(unsigned int style,int x,int y,const char *text,
    unsigned short glyph,const void *owner,unsigned int index,enum x70_canvas_text_align align)
{
    struct native_text *entry;
    struct ov48b_palette_config saved_palette;
    struct ov48b_palette_config help_palette;
    struct ov48b_halfword_state saved_halfwords;
    struct ov48b_text_metrics metrics={0};
    struct ov48b_resource_object *previous,*object;
    const struct native_canvas_packet *packet;
    unsigned int width,height,advance,available,primary,secondary,tertiary,bank;
    unsigned short encoded[X70_CANVAS_NATIVE_GLYPHS+1];
    unsigned int i,color;
    int left,right,bottom,start,result,count,anchor,limit,truncated=0;
    if (!x70_menu_foreground_is_drawing() && (READ(x70_menu_close_pending) || !x70_menu_internal_overlay_screen())) return 0;
    if (style>X70_CANVAS_NATIVE_HELP_STYLE || !owner || align<0 || align>X70_CANVAS_TEXT_CENTRE ||
        x<-640 || x>1280 || y<-480 || y>960) return -1;
    count=encode(text,glyph,encoded);
    if (count<=0) return count;
    saved_palette=ov48b_palette; saved_halfwords=ov48b_halfwords; bank=ov48u_panel_font;
    if (style==X70_CANVAS_NATIVE_HELP_STYLE) {
        width=ov48b_resource_cell_width(STOCK_HELP_RESOURCE);
        height=ov48b_resource_cell_height(STOCK_HELP_RESOURCE);
        advance=ov48b_resource_style(STOCK_HELP_RESOURCE);
        available=X70_CANVAS_NATIVE_HELP_WIDTH;
        overlay_apply_grid_palette(11);
        overlay_prepare_drawing_components(); /* stock footer resolves transparent secondary paint */
        help_palette=ov48b_palette;
        primary=secondary=tertiary=0;
    } else {
        packet=&x70_canvas_picker_packets[style==X70_CANVAS_TEXT_BODY ? 10 :
            style==X70_CANVAS_TEXT_NAME ? 8 : 6];
        width=packet->unknown_32; height=packet->unknown_30; advance=packet->unknown_34;
        if (style==X70_CANVAS_TEXT_BODY) width=STOCK_PICKER_BODY_WIDTH;
        available=style==X70_CANVAS_TEXT_VALUE ? x70_canvas_picker_packets[8].unknown_1c : packet->unknown_1c;
        primary=packet->primary_color;
        secondary=packet->secondary_color ? packet->secondary_color : primary&~255u;
        tertiary=packet->tertiary_color ? packet->tertiary_color : primary&~255u;
    }
    if (!measure(style,encoded,&metrics)) {
        overlay_select_panel_font(bank);ov48b_palette=saved_palette;ov48b_halfwords=saved_halfwords;return -1;
    }
    left=align==X70_CANVAS_TEXT_RIGHT ? x-(int)available :
         align==X70_CANVAS_TEXT_CENTRE ? x-(int)available/2 : x;
    right=left+available; bottom=y+(int)(advance>height ? advance : height);
    if (left<0) left=0; if (right>640) right=640; if (bottom>480) bottom=480;
    if (right<=left || bottom<=0 || y>=480) {
        overlay_select_panel_font(bank);ov48b_palette=saved_palette;ov48b_halfwords=saved_halfwords;return 0;
    }
    anchor=x<left ? left : x>right ? right : x;
    limit=align==X70_CANVAS_TEXT_RIGHT ? anchor-left :
          align==X70_CANVAS_TEXT_CENTRE ? 2*(anchor-left<right-anchor ? anchor-left : right-anchor) : right-anchor;
    /* Measure complete native prefixes. Removing UTF-16 codepoints before
     * rasterization keeps the visible edge out of a glyph's bitmap. */
    while (metrics.width>(unsigned int)limit && count>0) {
        truncated=1;encoded[--count]=0;
        metrics=(struct ov48b_text_metrics){0};
        if (count && !ov48b_get_text_metrics(encoded,&metrics)) {
            overlay_select_panel_font(bank);ov48b_palette=saved_palette;ov48b_halfwords=saved_halfwords;return -1;
        }
    }
    if (truncated) x70_canvas_internal_native_flag(X70_CANVAS_NATIVE_TRUNCATED);
    if (!count) {
        overlay_select_panel_font(bank);ov48b_palette=saved_palette;ov48b_halfwords=saved_halfwords;return 2;
    }
    entry=buffer(owner,index);
    if (!entry) {
        overlay_select_panel_font(bank);ov48b_palette=saved_palette;ov48b_halfwords=saved_halfwords;return -1;
    }
    for (i=0;i<=(unsigned int)count;++i) entry->glyphs[i]=encoded[i];
    start=align==X70_CANVAS_TEXT_RIGHT ? anchor-(int)metrics.width :
          align==X70_CANVAS_TEXT_CENTRE ? anchor-(int)metrics.width/2 : anchor;
    overlay_select_panel_font(1);
    ov48b_palette.reuse_disabled=1; ov48b_palette.flags|=0x40;
    previous=ov48b_object_lists[1].tail;
    ov48b_draw_grid_text(1,1,7,14,entry->glyphs);
    object=ov48b_object_lists[1].tail;
    result=-1;
    if (object && object!=previous) {
        object->x=start; object->y=y;
        object->palette_width=width; object->palette_height=height; object->advance=advance;
        object->clip_x=left; object->clip_y=y<0 ? 0 : y;
        object->clip_width=right-left; object->clip_height=bottom-object->clip_y;
        object->style=0; object->enabled=0;
        if (style!=X70_CANVAS_NATIVE_HELP_STYLE) {
            paint(object,primary,0); paint(object,secondary,1); paint(object,tertiary,2);
        } else {
            for (color=0;color<3;++color) {
                const unsigned char *p=color==0 ? help_palette.primary :
                    color==1 ? help_palette.secondary : help_palette.tertiary;
                for (i=0;i<4;++i) object->components_high_to_low[color][i]=p[3-i];
            }
        }
        result=truncated ? 2 : 1;
    }
    overlay_select_panel_font(bank); ov48b_palette=saved_palette; ov48b_halfwords=saved_halfwords;
    return result;
}
struct canvas_text_call {
    enum x70_canvas_text_role role;
    int x,y;
    const struct x70_text_resource *resource;
    enum x70_canvas_text_align align;
};
static int emit_text(void *data)
{
    const struct canvas_text_call *call=data;
    const struct x70_text_resource *resource=call->resource;
    const char *text;
    if (call->role<0 || call->role>=X70_CANVAS_TEXT_ROLES || !resource || resource->magic!=X70_TEXT_RESOURCE_MAGIC) return -1;
    text=resource->text_fn ? resource->text_fn(resource) : resource->text;
    return x70_canvas_internal_native_text(call->role,call->x,call->y,text,0,resource,0,call->align);
}
int x70_canvas_text(enum x70_canvas_text_role role,int x,int y,
    const struct x70_text_resource *resource,enum x70_canvas_text_align align)
{
    struct canvas_text_call call={role,x,y,resource,align};
    return x70_canvas_internal_submit(emit_text,&call);
}
