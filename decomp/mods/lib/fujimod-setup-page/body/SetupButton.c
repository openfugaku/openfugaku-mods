/* A command as a full-width accent button. */
#include "setup_page_parts.h"

static void SetupButton(const struct FM_MenuView *view)
{
    FM_SetupPage_button(view, 0);
}
FM_MENU_VIEW(SetupButton);
