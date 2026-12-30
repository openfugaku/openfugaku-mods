/* Plain catalog glyphs in original stock font objects; no hook sites. */
#include "api.h"
#include "x70_text.h"
#include "ui/render/ov48b_state.h"
#include "menu_text_target.h"
/* The selected body's ISO caption: text IDs differ per body (generate.py). */
#define STOCK_MENU_FONT MENU_TEXT_STOCK_MENU_FONT
#define STOCK_TEXT_CACHE_ROWS 50u
#define BMP_THREE_BYTE_MIN 0x800u
#define SURROGATE_FIRST 0xd800u
#define SURROGATE_LAST 0xdfffu

/* out 0 counts only: the same result without a glyph buffer. A writer
 * stores at most capacity glyphs plus the terminator. */
static int encode_native(const char *text,unsigned short *out,unsigned int capacity)
{
    unsigned int count=0,value,continuation,i;
    const unsigned char *p=(const unsigned char *)text;
    if (!p) { if (out) out[0]=0; return 0; }
    while (*p) {
        if (count==capacity) return -2;
        value=*p++;
        if (value<128) continuation=0;
        else if (value>=0xc2 && value<=0xdf) { value&=31; continuation=1; }
        else if (value>=0xe0 && value<=0xef) { value&=15; continuation=2; }
        else return -1;
        for (i=0;i<continuation;++i) {
            if ((*p&0xc0)!=0x80) return -1;
            value=(value<<6)|(*p++&63);
        }
        if ((continuation==1 && value<128) || (continuation==2 && value<BMP_THREE_BYTE_MIN) ||
            (value>=SURROGATE_FIRST && value<=SURROGATE_LAST) || value<32) return -1;
        if (out) out[count]=(unsigned short)value;
        ++count;
    }
    if (out) out[count]=0;
    return count;
}

int x70_text_encode_native(const char *text,unsigned short *out,unsigned int capacity)
{
    if (!out) return -1;
    return encode_native(text,out,capacity);
}

int x70_text_native_width(const char *text)
{
    unsigned short encoded[X70_NATIVE_TEXT_MAX+1];
    struct ov48b_text_configuration font={0};
    struct ov48b_text_metrics metrics={0};
    int count=x70_text_encode_native(text,encoded,X70_NATIVE_TEXT_MAX);
    if (count<=0) return count;
    if (!ov48b_font_engine.handle) return -1;
    font.width=ov48b_resource_cell_width(STOCK_MENU_FONT);
    font.height=ov48b_resource_cell_height(STOCK_MENU_FONT);
    font.format=2;
    if (!ov48b_configure_font(&font) || !ov48b_get_text_metrics(encoded,&metrics)) return -1;
    return metrics.width;
}

/* cell_height 0 keeps the stock menu cell; otherwise the cell, its width
 * and its pitch scale together to that height before the width fit.
 * The glyphs are encoded straight into the reserved cache rows (counted
 * first), not through a 258-byte stack copy: this runs at the leaf of
 * UILIB's row, Q tile and dialog draws (guarded 4 KiB stack). */
static int native_current(int x,int y,const char *text,enum x70_text_align align,
    unsigned short prefix,unsigned int available,int native_alignment,unsigned short extent,
    unsigned int cell_height)
{
    unsigned short width=0,height=0;
    struct ov48b_palette_config saved=ov48b_palette;
    struct ov48b_resource_object *object;
    unsigned int bank,slot=ov48b_text_cache.count,sx,sy,rows,skip=prefix ? 1 : 0;
    unsigned short *destination;
    int count=encode_native(text,0,X70_NATIVE_TEXT_MAX-skip),glyphs;
    if (count<0) return count;
    glyphs=count;
    if (prefix) ++count;
    if (!count) return 0;
    if (align<X70_TEXT_LEFT || align>X70_TEXT_CENTER || !ov48b_font_engine.handle) return -1;
    rows=((unsigned int)count+1+X70_TEXT_MAX)/(X70_TEXT_MAX+1);
    if (rows>STOCK_TEXT_CACHE_ROWS || slot>STOCK_TEXT_CACHE_ROWS-rows) return -2;
    overlay_prepare_drawing_components();
    bank=ov48b_adjust_palette_index(ov48b_palette.resource_argument);
    if (!bank || bank>=20) { ov48b_palette=saved;return -1; }
    object=ov48b_allocate_object(bank);
    if (!object) { ov48b_palette=saved;return -2; }
    /* Stock catalog rasterization accepts a full native run. Reserve enough
     * adjacent reset-per-pass cache rows, without crossing the cache body. */
    destination=(unsigned short *)ov48b_text_cache.rows+slot*(X70_TEXT_MAX+1);
    if (prefix) destination[0]=prefix;
    /* Capacity = the counted glyphs, so the write stays inside the count+1
     * halfwords reserved above even if text changed in between; the
     * terminator is then stored as the copy stored it. */
    encode_native(text,destination+skip,(unsigned int)glyphs);
    destination[count]=0;
    object->allocation_state=0;object->identifier=0;object->kind=1;
    object->text=destination;object->bank=bank;
    object->x=x+ov48b_halfwords.values[6];object->y=y+ov48b_halfwords.values[7];
    object->alignment=native_alignment;
    object->alignment_extent=extent;
    object->clip_x=ov48b_palette.bounds[0];object->clip_y=ov48b_palette.bounds[1];
    object->clip_width=ov48b_palette.bounds[2];object->clip_height=ov48b_palette.bounds[3];
    if (!object->clip_width || !object->clip_height) {
        object->clip_x=object->clip_y=0;
        object->clip_width=ov48b_updates.requested_state==4 ? 1920 : ov48b_display_width();
        object->clip_height=ov48b_updates.requested_state==4 ? 1080 : ov48b_display_height();
    }
    sx=ov48b_palette.scale_x ? ov48b_palette.scale_x : 100;
    sy=ov48b_palette.text_scale ? ov48b_palette.text_scale : 100;
    object->palette_width=ov48b_resource_cell_width(STOCK_MENU_FONT);
    object->palette_height=ov48b_resource_cell_height(STOCK_MENU_FONT);
    object->advance=ov48b_resource_style(STOCK_MENU_FONT);
    if (cell_height && object->palette_height) {
        object->palette_width=object->palette_width*cell_height/object->palette_height;
        object->advance=object->advance*cell_height/object->palette_height;
        object->palette_height=cell_height;
        if (!object->palette_width) object->palette_width=1;
    }
    object->scale_x=sx;object->scale_y=sy;
    ov48b_apply_palette_options(object);
    ov48b_apply_item_components((struct ov48b_colored_item *)object);
    if (!ov48b_object_text_size(object,&width,&height)) {
        object->allocation_state=2;ov48b_palette=saved;return -1;
    }
    /* Catalog rows carry a language-specific horizontal font fit. For a
     * dynamic label, find the largest cell that fits the same row budget.
     * Height, pitch and the caller's bitmap scale stay unchanged. Native
     * icon glyphs retain their own advance as the Latin cell shrinks. */
    if (available && width>available*sx/100 && object->palette_width>1) {
        /* Width scales with the cell: start from the proportional cell, then
         * settle on the largest cell that fits, measuring a few times. */
        unsigned short cell=object->palette_width;
        object->palette_width=(unsigned short)(cell*(available*sx/100)/width);
        if (!object->palette_width) object->palette_width=1;
        if (!ov48b_object_text_size(object,&width,&height)) {
            object->allocation_state=2;ov48b_palette=saved;return -1;
        }
        while (width<=available*sx/100 && object->palette_width<cell-1) {
            unsigned short fitted=width,fitted_height=height;
            ++object->palette_width;
            if (!ov48b_object_text_size(object,&width,&height)) {
                object->allocation_state=2;ov48b_palette=saved;return -1;
            }
            if (width>available*sx/100) {
                --object->palette_width;width=fitted;height=fitted_height;break;
            }
        }
    }
    while (available && width>available*sx/100 && object->palette_width>1) {
        --object->palette_width;
        if (!ov48b_object_text_size(object,&width,&height)) {
            object->allocation_state=2;ov48b_palette=saved;return -1;
        }
    }
    if (available && width>available*sx/100) {
        object->allocation_state=2;ov48b_palette=saved;return -2;
    }
    /* Same object translation as stock ov48b_create_resource. Native box
     * alignment is retained for rasterization and the value palette role. */
    if (native_alignment==2) object->x+=extent-width;
    else if (native_alignment==1) object->x+=((int)extent-width)/2;
    else if (align==X70_TEXT_RIGHT) object->x-=width;
    else if (align==X70_TEXT_CENTER) object->x-=width/2;
    ov48b_append_object(bank,object);ov48b_text_cache.count=slot+rows;
    ov48b_palette=saved;
    overlay_set_palette_x(object->x+width-1);overlay_set_palette_y(object->y);
    return width;
}

int x70_text_native_current(int x,int y,const char *text,enum x70_text_align align)
{
    return native_current(x,y,text,align,0,0,0,0,0);
}
int x70_text_native_box_current(int x,int y,unsigned int extent,const char *text,enum x70_text_align align)
{
    if (extent>65535) return -1;
    return native_current(x,y,text,align,0,0,
        align==X70_TEXT_RIGHT ? 2 : align==X70_TEXT_CENTER ? 1 : 0,(unsigned short)extent,0);
}
int x70_text_native_row(int x,int y,const char *text,unsigned short icon,unsigned int available)
{
    return native_current(x,y,text,X70_TEXT_LEFT,icon,available,0,0,0);
}
int x70_text_native_fit_right(int right,int y,const char *text,unsigned int available)
{
    if (!available) return -2;
    return native_current(right,y,text,X70_TEXT_RIGHT,0,available,0,0,0);
}

void x70_text_objects_mark(struct x70_text_mark *mark)
{
    unsigned int bank;
    for (bank=0;bank<20;++bank) mark->tails[bank]=ov48b_object_lists[bank].tail;
}

/* Text objects are measured as native_current measures them; other kinds
 * carry their drawn width. Objects hold pane-translated x. */
int x70_text_objects_right(const struct x70_text_mark *mark)
{
    int right=-1,edge;
    unsigned int bank,guard;
    unsigned short width,height;
    for (bank=0;bank<20;++bank) {
        const struct ov48b_resource_object *tail=mark->tails[bank];
        struct ov48b_resource_object *object=tail ? tail->next : ov48b_object_lists[bank].head;
        if (tail==ov48b_object_lists[bank].tail) continue;
        for (guard=0;object && guard<128;object=object->next,++guard) {
            if (object->kind==1) {
                if (!ov48b_object_text_size(object,&width,&height)) continue;
            } else width=object->width;
            edge=object->x+width-ov48b_halfwords.values[6];
            if (edge>right) right=edge;
        }
    }
    return right;
}
/* The stock font layout has a bounded glyph list. Long plain titles must
 * be offered as separate runs, even though our text cache can store them. */
static const char *native_chunk(const char *text,char *chunk)
{
    unsigned int count=0,n=0,bytes,i;
    while (*text && count<X70_TEXT_MAX) {
        bytes=(unsigned char)*text<128 ? 1 : (unsigned char)*text<0xe0 ? 2 : 3;
        for (i=0;i<bytes;++i) chunk[n++]=*text++;
        ++count;
    }
    chunk[n]=0;
    return text;
}
static int native_fit(int x,int y,const char *text,unsigned int available,unsigned int cell_height)
{
    char chunk[X70_TEXT_MAX*3+1];
    const char *cursor=text;
    unsigned int total=0,remaining=available,budget;
    int count=encode_native(text,0,X70_NATIVE_TEXT_MAX),width,result,start=x;
    if (count<=0) return count;
    if (!available) return -1;
    if (count<=X70_TEXT_MAX) return native_current(x,y,text,X70_TEXT_LEFT,0,available,0,0,cell_height);
    while (*cursor) {
        cursor=native_chunk(cursor,chunk);
        width=x70_text_native_width(chunk);
        if (width<0) return width;
        total+=(unsigned int)width;
    }
    if (!total) return 0;
    cursor=text;
    while (*cursor) {
        cursor=native_chunk(cursor,chunk);
        width=x70_text_native_width(chunk);
        if (width<0) return width;
        budget=*cursor ? remaining*(unsigned int)width/total : remaining;
        if (!budget) return -2;
        result=native_current(x,y,chunk,X70_TEXT_LEFT,0,budget,0,0,cell_height);
        if (result<0) return result;
        x+=result;remaining-=budget;total-=(unsigned int)width;
    }
    return x-start;
}
int x70_text_native_fit_current(int x,int y,const char *text,unsigned int available)
{
    return native_fit(x,y,text,available,0);
}
int x70_text_native_small_fit_current(int x,int y,const char *text,unsigned int cell_height,unsigned int available)
{
    if (!cell_height) return -1;
    return native_fit(x,y,text,available,cell_height);
}
int x70_text_native_icon_advance(void)
{
    /* The ISO catalog prefix is a stock row icon; its advance is independent
     * of the Latin cell's horizontal fit. This is a metric, not a drawn icon. */
    const unsigned short *text=ov48b_resource_text(STOCK_MENU_FONT,0);
    unsigned short glyphs[2];
    struct ov48b_text_configuration font={0};
    struct ov48b_text_metrics metrics={0};
    if (!ov48b_font_engine.handle || !text || !*text) return -1;
    glyphs[0]=text[0];glyphs[1]=0;
    font.width=ov48b_resource_cell_width(STOCK_MENU_FONT);
    font.height=ov48b_resource_cell_height(STOCK_MENU_FONT);font.format=2;
    return ov48b_configure_font(&font) && ov48b_get_text_metrics(glyphs,&metrics) ? (int)metrics.width : -1;
}
