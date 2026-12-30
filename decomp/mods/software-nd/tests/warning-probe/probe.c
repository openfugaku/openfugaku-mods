#include "fm_event.h"
#include "x70mod.h"
#include "../../control.h"
#include "../../capture.h"
/* Explicit harness inputs, executed as ARM stores to the feature's RAM. */
__attribute__((noinline))
void software_nd_warning_probe_selection(unsigned int selected,unsigned int effective)
{
    software_nd_control.selected=selected;
    software_nd_user_selected=effective;
    extern unsigned int software_nd_user_strength;
    software_nd_user_strength=4;
}
static void initialize(void){software_nd_warning_probe_selection(0,0);}
FM_ON(FM_BootSettings, initialize);
