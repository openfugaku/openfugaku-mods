/* Stock owns visibility/placement; replace only the ME glyph while a sequence is selected. */
#include "fm_event.h"
#include "api.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_screen_overlay.h"
#include "../../include/fm_stock_display.h"
#include "x70_bitmaps.h"
#include "x70_text.h"
#include "ui/render/ui_presets.h"
#include "ui/render/ov48b_state.h"
#include "ui/record/frame_policy.h"
#include "ui/record/ui_input_settings.h"
#include "internal.h"
extern unsigned int ov48u_panel_font;
/* UILIB pass-local observations, consumed by its existing passive overlay. */
static struct overlay_canvas_packet anchor;
static unsigned int anchored;
X70_SHARED int FM_StockDisplay_sequenceStatus,FM_StockDisplay_sequenceProgressStatus;
X70_SHARED unsigned int FM_StockDisplay_sequenceProgressSeen;
static uint32_t sequence_icon;
static bool (*sequence_shown)(void), (*sequence_refused)(void);
static void (*sequence_read)(struct FM_StockDisplaySequence *);

bool FM_StockDisplay_sequenceShown(void) { return sequence_shown && sequence_shown(); }
bool FM_StockDisplay_sequenceRefused(void) { return sequence_refused(); }
bool FM_StockDisplay_sequenceVisible(void)
{
    return FM_StockDisplay_sequenceShown() && READ(frame_policy.field_ce08)==3 &&
        !READ(menu_cursor.active_1368);
}
static void __attribute__((noinline)) FM_StockDisplay_sequenceIcon(
    const struct overlay_canvas_packet *packet,unsigned int icon,
    const struct FM_StockDisplayChain *next)
{
    struct overlay_canvas_packet copy=*packet;
    copy.id=icon;copy.width=40;copy.height=30;
    anchor=copy;anchored=1;
    FM_StockDisplay_next(&copy,next);
}
static void indicator(void *source,const struct FM_StockDisplayChain *next)
{
    const struct overlay_canvas_packet *packet=source;
    const uint32_t icon=sequence_icon;
    if(FM_StockDisplay_sequenceVisible() && icon && packet->type==0 && packet->id==X70_STOCK_BITMAP(0xc3))
        FM_StockDisplay_sequenceIcon(packet,icon,next);
    else FM_StockDisplay_next(source,next);
}
FM_STOCK_DISPLAY_FILTER(220,indicator);
static void draw(void)
{
    struct FM_StockDisplaySequence sequence={{0},{0},0};
    struct ov48b_palette_config palette;
    struct ov48b_halfword_state halfwords;
    unsigned int bank;
    unsigned int height=12,width=18;
    int x,y;
    unsigned int has_anchor=anchored;
    anchored=0;
    if(!FM_StockDisplay_sequenceVisible())return;
    sequence_read(&sequence);
    palette=ov48b_palette;halfwords=ov48b_halfwords;bank=ov48u_panel_font;
    overlay_reset_drawing_palette();
    overlay_select_panel_font(1);
    overlay_set_palette_components(7,255,0,0);
    x=has_anchor ? anchor.x+anchor.width+8 : 300;y=has_anchor ? anchor.y+2 : 284;
    if(READ(ui_input_settings.disp_mode)==5) {
        /* INFO's large mode icon is above its MODE/QUAL grid. Its spare
         * column before the shutter value is wider than a grid value cell. */
        x=104;y=263;height=18;width=24;
    }
    FM_StockDisplay_sequenceStatus=x70_text_native_small_fit_current(x,y,sequence.value,height,width);
    if(sequence.progress[0]) {
        overlay_set_palette_components(7,255,0,160);
        FM_StockDisplay_sequenceProgressStatus=has_anchor ?
            x70_text_native_small_fit_current(x,y+14,sequence.progress,10,18) :
            x70_text_native_small_fit_current(300,300,sequence.progress,20,80);
        if(FM_StockDisplay_sequenceProgressStatus>0 && sequence.frames<=16)
            FM_StockDisplay_sequenceProgressSeen|=1u<<sequence.frames;
    }
    overlay_select_panel_font(bank);ov48b_palette=palette;ov48b_halfwords=halfwords;
}

void FM_StockDisplay_showSequence(uint32_t icon,bool (*shown)(void),bool (*refused)(void),
    void (*read)(struct FM_StockDisplaySequence *out))
{
    sequence_icon=icon;sequence_refused=refused;sequence_read=read;
    __sync_synchronize();
    sequence_shown=shown;
    FM_StockDisplay_sequenceStatus=x70_screen_overlay_register(draw);
}
