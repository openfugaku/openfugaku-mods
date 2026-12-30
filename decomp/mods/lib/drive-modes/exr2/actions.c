/* Extend the composite DRIVE action without changing any native key. */
#include "internal.h"
#include "x70_drive_choices.h"
#include "fujimod_actions.h"
#include "x70_stock_actions.h"
#include "x70_action_resources.h"
#include "string.h"
static int added(unsigned int value,struct x70_drive_choice *choice)
{return x70_drive_choice_for_key(x70_drive_modes,x70_drive_mode_count,value,choice);}
static unsigned int setting_key(const struct x70_drive_choice *choice)
{return choice->mode->first_key+choice->index;}
static unsigned int count(const struct fujimod_action *a)
{return x70_stock_action_native_ops.count(a)+x70_drive_choice_count(x70_drive_modes,x70_drive_mode_count);}
static unsigned int key(const struct fujimod_action *a,unsigned int index)
{
    unsigned int native=x70_stock_action_native_ops.count(a);
    struct x70_drive_choice choice;
    if(index<native)return x70_stock_action_native_ops.key(a,index);
    return x70_drive_choice_at(x70_drive_modes,x70_drive_mode_count,index-native,&choice) ?
        x70_drive_choice_key(&choice):ACTION_VALUE_NONE;
}
static unsigned int current(const struct fujimod_action *a)
{
    const struct x70_drive_mode *selected=x70_drive_selected_mode();
    /* A mode this list leaves out shows the stock mode it runs on. */
    return selected && x70_drive_mode_offered(selected) ?
        x70_drive_virtual_key(selected)<<16|x70_mod_setting_current(selected->setting):
        x70_stock_action_native_ops.current(a);
}
static int allowed(const struct fujimod_action *a,unsigned int value)
{
    struct x70_drive_choice choice;
    return added(value,&choice) ? x70_mod_setting_availability(choice.mode->setting,setting_key(&choice))<2:
        x70_stock_action_native_ops.allowed(a,value);
}
/* The mode that hands DRIVE back to stock: the selected one, else an offered
 * one, which may still be releasing the camera. */
static const struct x70_drive_mode *owner(void)
{
    const struct x70_drive_mode *selected=x70_drive_selected_mode();
    struct x70_drive_choice choice;
    if(selected)return selected;
    return x70_drive_choice_at(x70_drive_modes,x70_drive_mode_count,0,&choice) ? choice.mode:0;
}
static void apply(const struct fujimod_action *a,unsigned int value)
{
    struct x70_drive_choice choice;
    unsigned int i;
    if(added(value,&choice)) {
        for(i=0;i<x70_drive_mode_count;i++)
            if(x70_drive_modes[i]!=choice.mode && x70_drive_modes[i]->selected())
                x70_drive_modes[i]->stock_selected();
        x70_mod_setting_apply(choice.mode->setting,setting_key(&choice));
    } else if(x70_stock_action_native_ops.allowed(a,value)) {
        const struct x70_drive_mode *mode=owner();
        if(mode && mode->request_stock)mode->request_stock(a,value);
        else x70_stock_action_native_ops.apply(a,value);
    }
}
static void append(char *out,unsigned int capacity,unsigned int *used,const char *text)
{
    while(*text && *used+1<capacity)out[(*used)++]=*text++;
    if(capacity)out[*used]=0;
}
static void caption(const struct fujimod_action *a,unsigned int value,char *out,unsigned int capacity)
{
    struct x70_drive_choice choice;unsigned int used=0;
    if(!added(value,&choice)){x70_stock_action_native_ops.caption(a,value,out,capacity);return;}
    if(!out || !capacity)return;
    append(out,capacity,&used,choice.mode->label);append(out,capacity,&used," ");
    append(out,capacity,&used,choice.mode->labels[choice.index]);
}
static unsigned int artwork(const struct fujimod_action *a,unsigned int value)
{
    struct x70_drive_choice choice;
    return added(value,&choice) ? x70_action_resource_artwork(choice.mode->icon):
        x70_stock_action_native_ops.artwork(a,value);
}
static const char *name(const struct fujimod_action *a,unsigned int value)
{
    struct x70_drive_choice choice;
    return added(value,&choice) ? choice.mode->value_names[choice.index]:x70_stock_action_native_ops.name(a,value);
}
static unsigned int named(const struct fujimod_action *a,const char *value)
{
    struct x70_drive_choice choice;
    unsigned int i;
    if(!value)return ACTION_VALUE_NONE;
    for(i=0;x70_drive_choice_at(x70_drive_modes,x70_drive_mode_count,i,&choice);i++)
        if(!strcmp(value,choice.mode->value_names[choice.index]))return x70_drive_choice_key(&choice);
    return x70_stock_action_native_ops.named(a,value);
}
static const char *label(const struct fujimod_action *a){return x70_stock_action_native_ops.label(a);}
static unsigned int column_resource(unsigned int value)
{
    struct x70_drive_choice choice;
    return added(value,&choice) ? x70_mod_setting_value_resource(choice.mode->setting,setting_key(&choice)):0;
}
static void tile_value(unsigned int value,struct x70_menu_qtile_value *tile)
{
    struct x70_drive_choice choice;
    if(added(value,&choice))choice.mode->tile_value(choice.index,tile);
}
static const struct fujimod_action_ops ops={count,key,current,allowed,apply,caption,artwork,name,named,label};
X70_SHARED static struct x70_stock_action_override override={.setting=X70_DRIVE_SETTING,.ops=&ops,.column_resource=column_resource,.tile_value=tile_value};
/* One override serves every offered mode, whichever registers first. */
int x70_drive_actions_register(void)
{
    X70_SHARED static unsigned int registered;
    int status=registered ? 0:x70_stock_action_override_register(&override);
    if(!status)registered=1;
    return status;
}
