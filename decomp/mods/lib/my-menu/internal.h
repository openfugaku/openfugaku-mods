#ifndef FM_MY_MENU_INTERNAL_H
#define FM_MY_MENU_INTERNAL_H

#include "fm_my_menu.h"

uint16_t FM_MyMenu_intern(struct FM_MyMenu *, const char *);
uint16_t FM_MyMenu_internTail(struct FM_MyMenu *, unsigned int end);
void FM_MyMenu_compact(struct FM_MyMenu *);


#endif
