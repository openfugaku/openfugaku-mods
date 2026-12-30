/* SEARCH AGAIN on CONNECT WI-FI. A failure that is not a network's own
 * shows under it. */
#include "setup_page_parts.h"

static void SetupSearchRow(const struct FM_MenuView *view)
{
    const struct FM_SetupState *s = FM_Setup_state();
    const int failed = FM_SetupPage_currentNetwork(s) < 0 &&
        s->wifi == FM_SETUP_WIFI_FAILED && s->wifi_error.text[0];
    FM_SetupPage_row(view, (struct Focal_GroupRowProps){
        .label = view->node->label.utf8, .detail = failed ? s->wifi_error.text : 0,
        .warning = (unsigned char)failed});
}
FM_MENU_VIEW(SetupSearchRow);
