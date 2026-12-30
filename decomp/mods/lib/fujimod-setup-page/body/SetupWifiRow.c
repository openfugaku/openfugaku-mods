/* CONNECT WI-FI on CHECK FOR UPDATES: CONNECTED once it is, above where the
 * connection details are kept. */
#include "setup_page_parts.h"

static const char SetupWifiRow_NOTE[] = "Saved networks are kept on the SD card.";

static void SetupWifiRow(const struct FM_MenuView *view)
{
    FM_SetupPage_row(view, (struct Focal_GroupRowProps){
        .label = view->node->label.utf8,
        .value = view->node->value.utf8[0] ? view->node->value.utf8 : 0,
        .detail = SetupWifiRow_NOTE, .opens = 1});
}
FM_MENU_VIEW(SetupWifiRow);
