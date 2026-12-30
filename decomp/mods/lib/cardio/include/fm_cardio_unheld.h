/* The answers of a camera that closes the SD card at once (fm_sd_card_hold.h): a save is not waited for. */
#ifndef FM_CARDIO_UNHELD_H
#define FM_CARDIO_UNHELD_H

static inline int FM_CardioProvider_openTicket(struct FM_SdCardTicket *ticket) { ticket->open = 1; return 1; }
static inline void FM_CardioProvider_closeTicket(struct FM_SdCardTicket *ticket) { ticket->open = 0; }
static inline int FM_CardioProvider_holdsClose(void) { return 0; }
/* 1: the caller sends one stock request, then leaves. 0: stock's close has been sent; send nothing. */
static inline int FM_CardioProvider_enterGate(void) { return 1; }
static inline void FM_CardioProvider_leaveGate(void) {}

#endif
