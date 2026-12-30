/* A network on CONNECT WI-FI: its name, whether it needs a password, its
 * signal, and what is happening to it when it is the current one. */
#include "setup_page_parts.h"

#include "fm_id.h"
#include "x70_icons.h"

static uint32_t SetupNetwork_signalIcon(int bars)
{
    return bars >= 3 ? X70_ICON_WIFI : bars == 2 ? X70_ICON_WIFI_2 : X70_ICON_WIFI_1;
}

static void SetupNetwork(const struct FM_MenuView *view)
{
    const struct FM_SetupState *s = FM_Setup_state();
    /* A network's handle is its place in the list, from 1. */
    const unsigned int index = FM_Id_item(view->id) - 1u;
    if (index >= s->network_count) return;
    const struct FM_SetupNetwork *network = &s->networks[index];
    const int current = FM_SetupPage_currentNetwork(s) == (int)index;
    const int failed = current && s->wifi == FM_SETUP_WIFI_FAILED;
    FM_SetupPage_row(view, (struct Focal_GroupRowProps){
        .label = network->ssid,
        .checked = (unsigned char)(current && s->wifi == FM_SETUP_WIFI_CONNECTED),
        .icons = {network->secured ? X70_ICON_LOCK : 0u,
                  SetupNetwork_signalIcon(network->signal)},
        .detail = !current ? 0 : s->wifi == FM_SETUP_WIFI_JOINING ? "Joining" :
                  failed ? s->wifi_error.text : 0,
        .warning = (unsigned char)failed});
}
FM_MENU_VIEW(SetupNetwork);
