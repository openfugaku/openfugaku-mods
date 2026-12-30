#ifndef FOCALIZED_XT20_RECEIVE_BY_SOUND_PAGE_H
#define FOCALIZED_XT20_RECEIVE_BY_SOUND_PAGE_H

#include "xt20_receive_by_sound.h"

extern unsigned char Focalized_xt20ReceiveOpened;
void Focalized_xt20ReceiveTick(void);

extern int (*const Focalized_xt20ReceiveOpenPage)(void);
/* Opens the page in a mode, or switches the open page to it. */
extern int (*const Focalized_xt20ReceiveOpenMode)(int mode);
extern void (*const Focalized_xt20ReceiveDrawPage)(void);
extern void (*const Focalized_xt20ReceiveClosePage)(void);
extern int (*const Focalized_xt20ReceivePageKey)(const struct Focal_Event *);

#endif
