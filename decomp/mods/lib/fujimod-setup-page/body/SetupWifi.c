/* CONNECT WI-FI, as a phone lists networks: the current one, the saved
 * ones, then the others the search found, and SEARCH AGAIN in a group of
 * its own once the search is over. The page's first rows are the networks,
 * in the search's order. */
#include "setup_page_parts.h"

/* The Wi-Fi password keyboard (lib/text-entry) while it waits for the join. */
extern int FM_TextEntry_waiting(void) __attribute__((weak));
extern void FM_TextEntry_close(void) __attribute__((weak));
extern void FM_TextEntry_refuse(const char *alert) __attribute__((weak));

/* The keyboard waits over this page while its network joins. Joined, it
 * closes; refused, it returns under an alert saying why. */
static void SetupWifi_followJoin(const struct FM_SetupState *s)
{
    if (!FM_TextEntry_waiting || !FM_TextEntry_waiting()) return;
    if (s->wifi == FM_SETUP_WIFI_CONNECTED) {
        FM_TextEntry_close();
    } else if (s->wifi == FM_SETUP_WIFI_FAILED && !s->wifi_password_refused) {
        FM_TextEntry_refuse(s->wifi_error.text[0] ? s->wifi_error.text : "Could not join.");
    } else if (s->wifi == FM_SETUP_WIFI_FAILED) {
        struct FM_SetupPage_Line alert = {0};
        FM_SetupPage_put(&alert, "Incorrect password for \"");
        FM_SetupPage_put(&alert, s->ssid);
        FM_SetupPage_put(&alert, "\".");
        FM_TextEntry_refuse(alert.text);
    }
}

static void SetupWifi(const struct FM_MenuView *view)
{
    const struct FM_SetupState *s = FM_Setup_state();
    SetupWifi_followJoin(s);
    const int networks = s->network_count < view->node->child_count ?
        s->network_count : view->node->child_count;
    const int current = FM_SetupPage_currentNetwork(s);
    const int searching = s->wifi == FM_SETUP_WIFI_SCANNING;
    int saved = 0, others = 0, index;
    for (index = 0; index < networks; ++index) {
        if (index == current) continue;
        if (s->networks[index].saved) ++saved;
        else ++others;
    }
    SETUP_PAGE("wifi") {
        if (current >= 0 && current < networks) FOCAL_GROUP("current") {
            FM_Menu_slot(FM_Menu_getChildId(view->id, current));
        }
        if (saved) {
            FOCAL_SECTION("saved", .title = "My Networks");
            FOCAL_GROUP("saved") {
                for (index = 0; index < networks; ++index)
                    if (index != current && s->networks[index].saved)
                        FM_Menu_slot(FM_Menu_getChildId(view->id, index));
            }
        }
        if (others || searching)
            FOCAL_SECTION("other", .title = searching ? "Searching" : "Other Networks");
        if (others) FOCAL_GROUP("other") {
            for (index = 0; index < networks; ++index)
                if (index != current && !s->networks[index].saved)
                    FM_Menu_slot(FM_Menu_getChildId(view->id, index));
        }
        for (index = networks; index < view->node->child_count; ++index)
            FM_SetupPage_slotGroup(FM_Menu_getChildId(view->id, index));
    }
}
FM_MENU_VIEW(SetupWifi);
