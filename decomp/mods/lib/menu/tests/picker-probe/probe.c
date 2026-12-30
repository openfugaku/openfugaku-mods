#include "api.h"
#include "x70_menu.h"
#include "x70_picker.h"
#include "ui/record/ui_input_settings.h"
extern struct x70_menu_node ui_shooting_menu_node;
X70_SHARED unsigned int picker_events[3], picker_last[3], picker_close_activate;
X70_SHARED unsigned int picker_preview[4]; /* before, key, after, REC API result */
X70_SHARED unsigned int picker_takeover_claim_calls, picker_takeover_claim_event, picker_takeover_claim_enabled;
static int picker_scene_claims(unsigned int event)
{
    ++picker_takeover_claim_calls;
    picker_takeover_claim_event = event;
    return picker_takeover_claim_enabled && event == 0xe3;
}
static void changed(const struct x70_picker *p,unsigned int n) { (void)p; ++picker_events[0]; picker_last[0]=n; }
static void activate(const struct x70_picker *p,unsigned int n) { ++picker_events[1]; picker_last[1]=n; if(picker_close_activate)x70_picker_close(p); }
static void back(const struct x70_picker *p,unsigned int n) { (void)p; ++picker_events[2]; picker_last[2]=n; }
static const struct x70_picker_entry three_entries[]={
    {X70_STOCK_BITMAP(0x42a),"ONE","FIRST ENTRY"},
    {X70_STOCK_BITMAP(0x42c),"TWO","SECOND ENTRY"},
    {X70_STOCK_BITMAP(0x422),"THREE","THIRD ENTRY"},
};
#define ENTRY(n) {X70_STOCK_BITMAP(0x42a),"ENTRY " #n,"A STOCK DRAWN DESCRIPTION " #n}
static const struct x70_picker_entry twenty_four_entries[]={
    ENTRY(00),ENTRY(01),ENTRY(02),ENTRY(03),ENTRY(04),ENTRY(05),ENTRY(06),ENTRY(07),
    ENTRY(08),ENTRY(09),ENTRY(10),ENTRY(11),ENTRY(12),ENTRY(13),ENTRY(14),ENTRY(15),
    ENTRY(16),ENTRY(17),ENTRY(18),ENTRY(19),ENTRY(20),ENTRY(21),ENTRY(22),ENTRY(23),
};
X70_PICKER_STORAGE(three_storage,three_entries);
X70_PICKER_STORAGE(twenty_four_storage,twenty_four_entries);
const struct x70_picker three={three_entries,3,&three_storage,changed,activate,back,0};
const struct x70_picker twenty_four={twenty_four_entries,24,&twenty_four_storage,changed,activate,back,0};
static int open_row(const struct x70_menu_item *item,int event)
{ (void)item;(void)event;return x70_picker_open(&three,0) ? 1 : X70_MENU_KEY_TO_STOCK(9); }
X70_MENU_ITEM(picker_action, COMMAND)={.parent=&ui_shooting_menu_node,.key=0x190,.label="PICKER",.activate=open_row};
static void nothing(const struct x70_menu_item *item) { (void)item; }
static const struct x70_menu_item hide_info={.draw=nothing};
__attribute__((section(".text.x70mod_runtime"))) int picker_probe(unsigned int operation)
{
    if (operation==0) return x70_picker_open(&three,0);
    if (operation==1) return x70_picker_open(&twenty_four,0);
    if (operation==2) return x70_picker_close(x70_picker_active());
    if (operation==3) return x70_menu_overlay_open_flags(&hide_info,X70_MENU_OVERLAY_HIDE_INFO);
    if (operation==4) { picker_close_activate=1; return 0; }
    if (operation==5) { x70_menu_overlay_close(); return 0; }
    if (operation==6) {
        /* Exactly the editor's preview sequence, in one UI/scanner call.
         * Pick a different native PROVIA/VELVIA key to avoid a no-op apply. */
        picker_preview[0]=ui_input_settings.fsim_word;
        picker_preview[1]=picker_preview[0]==1 ? 0 : 1;
        ui_apply_setting(0x19a,picker_preview[1]);
        picker_preview[3]=ui_apply_record_params_after_avout();
        picker_preview[2]=ui_input_settings.fsim_word;
        return 0;
    }
    if (operation==7) return x70_menu_takeover_register(picker_scene_claims);
    return x70_picker_index();
}
