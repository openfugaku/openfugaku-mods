/* Isolated registry/snapshot callers, with six explicit named owners. */
#include "fm_event.h"
#include "x70mod.h"
#include "x70_mod_settings.h"
#include "x70_stock_choices.h"
X70_SHARED unsigned int capacity_values[6]={6,6,6,6,6,6};
X70_SHARED unsigned int capacity_status[6];
X70_SHARED x70_stock_choice_snapshot capacity_snapshot;
static unsigned int current(void *context) { return *(unsigned int *)context; }
static void apply(void *context,unsigned int key) { *(unsigned int *)context=key; }
static void clear(void *context,unsigned int key) { (void)key; *(unsigned int *)context=X70_MOD_VALUE_NONE; }
static const char *const names[]={"extended","alternate"};
#define OWNER(name,index,setting,key) X70_STOCK_CHOICE(name,setting,6,key,names, \
    .context=&capacity_values[index],.current=current,.apply=apply,.clear=clear)
OWNER(capacity_first,0,0x19a,"film_simulation");
OWNER(capacity_second,1,0x19d,"film_bracket_1");
OWNER(capacity_third,2,0x19e,"film_bracket_2");
OWNER(capacity_fourth,3,0x19f,"film_bracket_3");
OWNER(capacity_fifth,4,0x190,"image_quality");
OWNER(capacity_sixth,5,0x1cc,"photometry");
static void initialize(void)
{
    capacity_snapshot.values.n=0;
    capacity_status[0]=capacity_first_register();
    capacity_status[1]=capacity_second_register();
    capacity_status[2]=capacity_third_register();
    capacity_status[3]=capacity_fourth_register();
    capacity_status[4]=capacity_fifth_register();
    capacity_status[5]=capacity_sixth_register();
}
FM_ON(FM_BootSettings, initialize);
