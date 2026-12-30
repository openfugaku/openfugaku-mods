/* DOWNLOAD as a button that says how much there is to download:
 * "DOWNLOAD 2.9 MiB". */
#include "setup_page_parts.h"

static void SetupDownload(const struct FM_MenuView *view)
{
    struct FM_SetupPage_Line size = {0};
    FM_SetupPage_putMib(&size, FM_SetupPage_bytesToDownload(FM_Setup_state(), 0));
    FM_SetupPage_put(&size, " MiB");
    FM_SetupPage_button(view, size.text);
}
FM_MENU_VIEW(SetupDownload);
