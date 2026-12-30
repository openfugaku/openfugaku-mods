/* Native packet order and variants from ov48b_draw_descriptor_selection.
 * The same category table drives the sidebar and cursor tree. Where each part
 * is in the body's stock packets comes from layouts.json (fm_drive_layout.h):
 * stock's static layout bank, or the packets a body's drawer builds on the
 * stack. */
#include "api.h"
#include "internal.h"
#include "x70_text.h"
#include "fm_event_rows.h"
#include "fm_drive_layout.h"
extern unsigned int ov48u_panel_font;
extern void ov48b_draw_descriptor_selection(void);
struct drive_category {
    unsigned char key;
    unsigned char icons[3]; /* selected, disabled, unselected */
    unsigned char detail, packet, setting;
};
enum { DETAIL_PAIR, DETAIL_DRIVE, DETAIL_THREE, DETAIL_ADV };
static const struct drive_category categories[]={FM_DRIVE_CATEGORIES};
static const unsigned int three_settings[]={0,X70_DRIVE_AE_BKT_SETTING,X70_DRIVE_ISO_BKT_SETTING,
                                            X70_DRIVE_WB_BKT_SETTING};
/* Focalized UI artwork (X70 packet indices): the same packets as the stock sidebar and detail panel. The
 * action splits ADVANCED into two stops, one for each detail icon. */
unsigned int FM_Drive_modeArtwork(unsigned int mode)
{
    unsigned int i;
    if (mode == (15u << 16)) return FM_DRIVE_PACKETS[218].FM_DRIVE_PACKET_RESOURCE;
    if (mode == ((15u << 16) | 1u)) return FM_DRIVE_PACKETS[221].FM_DRIVE_PACKET_RESOURCE;
    for (i = 0; i < X70_DRIVE_STOCK_ROWS; ++i)
        if (categories[i].key == mode) return FM_DRIVE_PACKETS[categories[i].icons[0]].FM_DRIVE_PACKET_RESOURCE;
    return 0;
}

unsigned int FM_Drive_choiceArtwork(unsigned int mode, unsigned int key, unsigned int index)
{
    /* CH and CL are in display order. Bracket packets are paired by
     * setting key even when the menu lists those keys in reverse order. */
    if (mode == 1) return FM_DRIVE_PACKETS[index ? 160 : 158].FM_DRIVE_PACKET_RESOURCE;
    if (key >= 3) return 0;
    unsigned int base;
    switch (mode) {
    case 7: base = 167; break;
    case 8: base = 181; break;
    case 9: base = 197; break;
    default: return 0;
    }
    return FM_DRIVE_PACKETS[base + 1 + 2 * key].FM_DRIVE_PACKET_RESOURCE;
}

/* How far the drawn category's row sits below stock's place for it. */
static int dy;
static void packet(unsigned int index)
{
    fm_drive_packet copy=FM_DRIVE_PACKETS[index];copy.y+=dy;
    overlay_draw_canvas_packet((void *)&copy);
}
static void shifted(unsigned int index,int y)
{
    fm_drive_packet copy=FM_DRIVE_PACKETS[index];copy.y=y;
    overlay_draw_canvas_packet((void *)&copy);
}
/* Stock's row for its category j: the nine highlight band packets. */
static int stock_y(unsigned int j){return FM_DRIVE_PACKETS[FM_DRIVE_ROW_BAND+j].y;}
static void three(unsigned int base,unsigned int value)
{
    unsigned int i;
    packet(base);
    for(i=0;i<3;i++)packet(base+1+2*i+(value!=i));
    if(value<3)packet(base+7+value);
    packet(base+10);
    if(value<3)packet(base+11+value);
}
static void detail(unsigned int category)
{
    unsigned int value,i,base;
    for(i=0;i<9 && categories[i].key!=category;i++){}
    if(i==9)return;
    base=categories[i].packet;
    switch(categories[i].detail) {
    case DETAIL_PAIR:packet(base);packet(base+1);break;
    case DETAIL_DRIVE:
        value=(unsigned int)overlay_setting_value_with_overrides(X70_DRIVE_SETTING);packet(base);
        packet(value==18 ? base+1:base+2);packet(value==20 ? base+3:base+4);
        if(value==18 || value==20)packet(value==18 ? base+5:base+6);
        packet(base+7);
        if(value==18 || value==20)packet(value==18 ? base+8:base+9);
        break;
    case DETAIL_THREE:three(base,(unsigned int)overlay_setting_value_with_overrides(three_settings[categories[i].setting]));break;
    case DETAIL_ADV:
        value=(unsigned int)overlay_setting_value_with_overrides(X70_DRIVE_ADV_SETTING);packet(base);
        packet(ui_setting_availability(X70_DRIVE_ADV_SETTING,0)==2 ? base+1:value==0 ? base+2:base+3);
        packet(ui_setting_availability(X70_DRIVE_ADV_SETTING,1)==2 ? base+4:value==1 ? base+5:base+6);
        if(value<2)packet(base+7+value);
        packet(base+9);if(value<2)packet(base+10+value);
        break;
    }
}
static void virtual_detail(const struct x70_drive_mode *mode)
{
    unsigned int i,selected=x70_mod_setting_current(mode->setting)-mode->first_key,bank=ov48u_panel_font;
    struct ov48b_palette_config palette=ov48b_palette;
    struct ov48b_halfword_state halfwords=ov48b_halfwords;
    if(mode->plain) {
        overlay_reset_drawing_palette();
        overlay_select_panel_font(15);
        overlay_set_palette_components(0,255,0,0);
        packet(FM_DRIVE_PLAIN_BAND);
        x70_text_native_box_current(60,FM_DRIVE_PACKETS[FM_DRIVE_PLAIN_BAND].y+dy,580,mode->label,X70_TEXT_CENTER);
        ov48b_palette=palette;ov48b_halfwords=halfwords;
        return;
    }
    overlay_reset_drawing_palette();overlay_select_panel_font(1);
    overlay_set_palette_components(7,255,0,0);
    x70_text_native_small_fit_current(90,60,mode->label,24,490);
    for(i=0;i<mode->count;i++) {
        int x=90+(int)i*104;
        if(i==selected) {
            fm_drive_packet band=FM_DRIVE_PACKETS[FM_DRIVE_ROW_BAND];
            band.x=x;band.y=210;band.width=96;band.height=42;
            overlay_draw_canvas_packet((void *)&band);
        }
        overlay_set_palette_components(i==selected ? 0:7,255,0,0);
        x70_text_native_small_fit_current(x+4,220,mode->labels[i],20,88);
    }
    overlay_select_panel_font(bank);ov48b_palette=palette;ov48b_halfwords=halfwords;
}
void x70_drive_draw(void)
{
    unsigned int i,j,category,rows=X70_DRIVE_STOCK_ROWS+x70_drive_mode_count;
    int top,row=0;
    const struct x70_drive_mode *mode;
    if(!x70_drive_mode_count){ov48b_draw_descriptor_selection();return;}
    category=x70_drive_selected_category();
    overlay_set_dimensions(640,480);overlay_select_geometry_rotation(0);
    if(overlay_current_override_level()==0 && ov48b_runtime.overlay_enabled==1)packet(FM_DRIVE_OVERLAY);
    dy=0;packet(FM_DRIVE_PANEL);packet(FM_DRIVE_DIVIDER);
    /* The rows share the center of stock's nine, 40 px apart as stock's are,
     * and start at the top when they do not fit. */
    top=(stock_y(0)+stock_y(X70_DRIVE_STOCK_ROWS-1)-40*((int)rows-1))/2;
    if(top<0)top=0;
    for(i=0;i<rows;i++)if((unsigned int)x70_drive_children[i].key==category) {
        fm_drive_packet band=FM_DRIVE_PACKETS[FM_DRIVE_ROW_BAND];band.y=top+40*(int)i;
        overlay_draw_canvas_packet((void *)&band);row=top+40*(int)i;break;
    }
    for(i=0;i<rows;i++) {
        unsigned int key=x70_drive_children[i].key;
        mode=x70_drive_mode_for_key(key);
        if(mode) {
            fm_drive_packet icon=FM_DRIVE_PACKETS[category==key ? FM_DRIVE_VIRTUAL_ICON_SELECTED:FM_DRIVE_VIRTUAL_ICON_UNSELECTED];
            icon.FM_DRIVE_PACKET_RESOURCE=mode->icon;icon.x=12;icon.y=top+40*(int)i;
            icon.width=icon.height=36;overlay_draw_canvas_packet((void *)&icon);continue;
        }
        for(j=0;j<9;j++)if(categories[j].key==key)break;
        shifted(categories[j].icons[category==key ? 0:ui_setting_availability(X70_DRIVE_SETTING,key)==2 ? 1:2],
                top+40*(int)i);
    }
    mode=x70_drive_mode_for_key(category);
    for(j=0;j<9 && categories[j].key!=category;j++){}
    /* A plain mode's band is FILM SIMULATION BKT's on its row. */
    dy=mode ? (mode->plain ? row-FM_DRIVE_PACKETS[FM_DRIVE_PLAIN_BAND].y:0):j<9 ? row-stock_y(j):0;
    if(mode)virtual_detail(mode);else detail(category);
    dy=0;
    update_descriptor_pair_01a4456c(-18,0x53);
    update_descriptor_pair_01a54698(0x50,0x10e);
    ov48_draw_state_sprites_01a23be8(0xf,0x1e);
    update_descriptor_pair_01a281f8(0x6e,0);
    overlay_select_geometry_rotation(0);
}
/* The DRIVE menu scene moves between bodies (X70 0xef, X-E2 0xed, X-T1 0x17). */
FM_HOOK_WORD_AT(FM_EVENT_DRAW_SLOT_SOURCE(0xef), FM_EVENT_DRAW_SLOT(FUJIMOD_SCENE_DRVMENU),
                 (unsigned int)&x70_drive_draw, (unsigned int)&ov48b_draw_descriptor_selection,
                 FM_PHASE_OVERLAYS);
