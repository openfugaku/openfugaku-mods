/* What the shooting display says while ND is selected. */
#include "fm_burst_settings.h"
#include "fm_burst_stack.h"
#include "fm_decimal.h"
#include "fm_stock_display_sequence.h"
#include "arming.h"
#include "auto.h"
#include "capture.h"
#include "control.h"
#include "sequence.h"
extern struct software_nd_sequence software_nd_sequence;
extern struct software_nd_arming software_nd_arming;
extern unsigned int software_nd_user_resolved;
static bool shown(void) { return software_nd_control.selected && software_nd_user_selected; }
static bool refused(void) { return software_nd_user_capability()!=0; }
static void read_status(struct FM_StockDisplaySequence *out)
{
    static const char strengths[][5]={"ND1","ND2","ND4","ND8","ND16"};
    static const char automatic[]="AUTO";
    unsigned int phase=software_nd_sequence.phase,stops=software_nd_control.strength,i;
    const char *strength=automatic;
    char *end;
    if(stops<5 && stops)strength=strengths[stops];
    else if((software_nd_arming.phase==ND_ARM_READY || software_nd_arming.phase==ND_ARM_CAPTURE ||
             (software_nd_auto.phase==ND_AUTO_READY && software_nd_auto.generation==FM_BurstSettings_changes()+1)) &&
            software_nd_user_resolved<5)
        strength=strengths[software_nd_user_resolved];
    for(i=0;strength[i];i++)out->value[i]=strength[i];
    out->value[i]=0;
    out->frames=software_nd_sequence.frames;
    out->progress[0]=0;
    if(phase==ND_SEQUENCE_CAPTURE || phase==ND_SEQUENCE_REVIEW || phase==ND_SEQUENCE_VIEW ||
       phase==ND_SEQUENCE_SHOOTING || phase==ND_SEQUENCE_SAVE || phase==ND_SEQUENCE_FINISHING) {
        end=FM_putDecimal(out->progress,FM_BurstStack_elapsedMs()/1000);*end++='/';
        end=FM_putDecimal(end,software_nd_sequence.target/1000);*end++='s';*end=0;
    }
}
void software_nd_show_status(uint32_t icon) { FM_StockDisplay_showSequence(icon,shown,refused,read_status); }
