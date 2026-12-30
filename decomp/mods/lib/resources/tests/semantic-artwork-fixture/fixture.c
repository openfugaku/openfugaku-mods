#include "x70mod.h"
#include "fm_event.h"
#include "x70_qfn_native.h"
extern struct x70_menu_node ui_shooting_menu_node;
X70_SHARED int artwork_value, artwork_status;
static const struct x70_setting_choice options[]={{"on",1},{"off",0},{0,0}};
X70_MENU_ITEM(artwork_setting, VALUE)={
    .parent=&ui_shooting_menu_node,.key=0x130,.label="ARTWORK",
    .choices=options,.value=&artwork_value,.q_assignable=1
};
X70_TEXT_RESOURCE(caption)={.magic=X70_TEXT_RESOURCE_MAGIC,.text="ARTWORK"};
X70_SHARED static struct x70_qfn_menu_binding binding;
X70_SHARED static struct x70_menu_record records[3];
static void init(void)
{
    artwork_status=X70_QFN_ACTION(SEMANTIC_ARTWORK,binding,artwork_setting,caption,
        records,3,X70_QFN_ASSIGN_BOTH);
    if (!artwork_status) artwork_status=x70_qfn_native_bind();
}
FM_ON(FM_BootSettings, init);
