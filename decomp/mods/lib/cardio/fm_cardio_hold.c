/* The SD card's close and the saves it waits for (include/fm_sd_card_hold.h). */
#include "include/fm_cardio_provider.h"

FM_NOTICE_EVENT_DEFINE(FM_SdCardClosing);

int FM_SdCardTicket_open(struct FM_SdCardTicket *ticket) { return FM_CardioProvider_openTicket(ticket); }
void FM_SdCardTicket_close(struct FM_SdCardTicket *ticket) { FM_CardioProvider_closeTicket(ticket); }
int FM_SdCardHold_active(void) { return FM_CardioProvider_holdsClose(); }
