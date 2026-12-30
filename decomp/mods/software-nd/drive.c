/* SOFTWARE ND as a mode of the camera's DRIVE. */
#include "fm_drive_offer.h"
#include "fm_event.h"
#include "control.h"
#include "strength.h"
static const char *const names[]={"software_nd_auto","software_nd_nd2","software_nd_nd4","software_nd_nd8","software_nd_nd16"};
int software_nd_drive_status;
static int selected(void){return software_nd_control.selected!=0;}
static void stock_chosen(void){software_nd_control_context_changed(1);}
void software_nd_show_status(uint32_t icon);
static void initialize(void)
{
    static const struct FM_DriveOffer offer={.action="software_nd",.label="SOFTWARE ND",
        .labels=software_nd_choice_labels+1,.names=names,.count=SOFTWARE_ND_CHOICES-1,.selected=selected,.stock_chosen=stock_chosen,
        .leave=software_nd_control_leave};
    software_nd_drive_status=FM_DriveOffer_add(&offer);
    software_nd_show_status(FM_DriveOffer_icon());
}
FM_ON(FM_BootBackground, initialize);
