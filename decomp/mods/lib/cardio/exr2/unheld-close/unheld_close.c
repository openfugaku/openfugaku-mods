/* Bodies whose close request is not located: stock closes the SD card at once, no save is waited for. */
#include "../../include/fm_cardio_provider.h"

int FM_CardioProvider_openTicket(struct FM_SdCardTicket *ticket) { ticket->open = 1; return 1; }
void FM_CardioProvider_closeTicket(struct FM_SdCardTicket *ticket) { ticket->open = 0; }
int FM_CardioProvider_holdsClose(void) { return 0; }
int FM_CardioProvider_enterGate(void) { return 1; }
void FM_CardioProvider_leaveGate(void) {}
int FM_CardioExr2_admits(void) { return 1; }
void FM_CardioExr2_progress(void) {}
