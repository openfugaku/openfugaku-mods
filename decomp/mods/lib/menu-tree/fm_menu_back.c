#include "fm_menu_back.h"

FM_NOTICE_EVENT_DEFINE(FM_MenuBack)

void FM_Menu_back(void)
{
    FM_MenuBack_emit();
}
