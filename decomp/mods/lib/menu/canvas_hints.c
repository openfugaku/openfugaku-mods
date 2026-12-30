/* Stock help glyphs and border; no library pill artwork or ASCII painter. */
#include "api.h"
#include "canvas_native_internal.h"
#include "canvas_submit_internal.h"
#include "ui/render/ov48b_state.h"
#define STOCK_HELP_BACK 0xf000u
#define STOCK_HELP_OK 0xf001u
#define STOCK_HELP_MENU 0xf002u
#define STOCK_HELP_DISP 0xf003u
#define STOCK_HELP_DOWN 0xf004u
#define STOCK_HELP_LEFT 0xf005u
#define STOCK_HELP_RIGHT 0xf006u
#define STOCK_HELP_UP 0xf007u
#define STOCK_HELP_DIAL 0xf008u
static const unsigned short glyphs[X70_CANVAS_HINT_KEYS]={
    STOCK_HELP_BACK,STOCK_HELP_OK,STOCK_HELP_MENU,STOCK_HELP_DISP,
    STOCK_HELP_DOWN,STOCK_HELP_LEFT,STOCK_HELP_RIGHT,STOCK_HELP_UP,STOCK_HELP_DIAL,
};
extern unsigned int x70_menu_close_pending,ov48u_panel_font;
const struct x70_menu_item *x70_menu_internal_overlay_screen(void);
static int overflow(void)
{
    x70_canvas_internal_native_flag(X70_CANVAS_NATIVE_HELP_OVERFLOW);
    return -2;
}

struct hint_call {
    int x,y;
    enum x70_canvas_hint_key key;
    const char *label;
};
static int emit_hint(void *data)
{
    const struct hint_call *call=data;
    enum x70_canvas_hint_key key=call->key;
    const char *label=call->label;
    if (key<0 || key>=X70_CANVAS_HINT_KEYS) return -1;
    return x70_canvas_internal_native_text(X70_CANVAS_NATIVE_HELP_STYLE,call->x,call->y,label,
        glyphs[key],label ? (const void *)label : (const void *)&glyphs[key],key,X70_CANVAS_TEXT_LEFT);
}
int x70_canvas_key_hint(int x,int y,enum x70_canvas_hint_key key,const char *label)
{
    struct hint_call call={x,y,key,label};
    return x70_canvas_internal_submit(emit_hint,&call);
}
struct help_call { const struct x70_canvas_hint *hints;unsigned int count; };
static int emit_help(void *data)
{
    const struct help_call *call=data;
    const struct x70_canvas_hint *hints=call->hints;
    unsigned int count=call->count;
    struct ov48b_palette_config palette;
    struct ov48b_halfword_state halfwords;
    unsigned int bank,i,cells;
    int result,width;
    /* A whole bar is one glyph run; native Unicode control glyphs are
     * encoded as UTF-8 here, then the shared native path decodes them. */
    char text[X70_CANVAS_NATIVE_GLYPHS*3+1];
    unsigned int used=3;
    if (!x70_menu_foreground_is_drawing() && (READ(x70_menu_close_pending) || !x70_menu_internal_overlay_screen())) return 0;
    if (!hints || !count || count>8) return -1;
    text[0]=0xee;text[1]=0x84;text[2]=0xa0; /* stock UTF-8 E120 spacer */
    for (i=0;i<count;++i) {
        const unsigned char *label=(const unsigned char *)hints[i].label;
        unsigned int glyph;
        if (hints[i].key<0 || hints[i].key>=X70_CANVAS_HINT_KEYS) return -1;
        glyph=glyphs[hints[i].key];
        if (i) {
            if (used+2>=sizeof text) return overflow();
            text[used++]=' ';text[used++]=' ';
        }
        if (used+3>=sizeof text) return overflow();
        text[used++]=0xe0|(glyph>>12);text[used++]=0x80|((glyph>>6)&63);text[used++]=0x80|(glyph&63);
        if (label) while (*label) {
            if (used+1>=sizeof text) return overflow();
            text[used++]=*label++;
        }
    }
    text[used]=0;
    width=x70_canvas_text_width(X70_CANVAS_TEXT_HELP,text);
    if (width==-2) return overflow();
    if (width<=0) return width;
    if ((unsigned int)width>X70_CANVAS_NATIVE_HELP_WIDTH) return overflow();
    cells=((unsigned int)width+19)/20;
    palette=ov48b_palette;halfwords=ov48b_halfwords;bank=ov48u_panel_font;
    overlay_apply_grid_palette(11);
    /* Stock rounds a resource's measured run up to 20-pixel grid cells.
     * Use this bar's whole run, not the single BACK/EXIT resource's width. */
    overlay_draw_direction_border(3,1,19,1+cells,20,16,1);
    /* Leading stock spacer is included by the native helper's prefix.
     * Supply the first glyph separately; the remaining run is plain UTF-8. */
    result=x70_canvas_internal_native_text(X70_CANVAS_NATIVE_HELP_STYLE,0,432,text+6,
        glyphs[hints[0].key],hints,0,X70_CANVAS_TEXT_LEFT);
    overlay_select_panel_font(bank);ov48b_palette=palette;ov48b_halfwords=halfwords;
    return result;
}
int x70_canvas_help_bar(const struct x70_canvas_hint *hints,unsigned int count)
{
    struct help_call call={hints,count};
    return x70_canvas_internal_submit(emit_help,&call);
}
