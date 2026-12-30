/* The previous connection information, read from Fuji's network records. */
#include "fm_menu_declare.h"
#include "focal_components.h"
#include "focal_ui.h"
#include "target_facts.generated.h"

static void back_tapped(void *context)
{
    struct Focal_Event event = {.kind = FOCAL_BACK, .time_ms = Focal_nowMs()};
    (void)context;
    (void)Focal_dispatchCurrent(&event);
}

#ifdef FOCALIZED_NETWORK_PARAMETERS_POINTER
static void mac_address(char out[18], const unsigned char *mac)
{
    static const char hex[] = "0123456789ABCDEF";
    unsigned int i;
    for (i = 0; i < 6; ++i) {
        unsigned int byte = mac[i];
        out[i * 3] = hex[byte >> 4];
        out[i * 3 + 1] = hex[byte & 15u];
        out[i * 3 + 2] = ':';
    }
    out[17] = '\0';
}

static void ip_address(char out[16], const unsigned char *ip)
{
    unsigned int i;
    for (i = 0; i < 4; ++i) {
        unsigned int byte = ip[3 - i];
        out[i * 4] = '0' + byte / 100u;
        out[i * 4 + 1] = '0' + byte / 10u % 10u;
        out[i * 4 + 2] = '0' + byte % 10u;
        out[i * 4 + 3] = '.';
    }
    out[15] = '\0';
}
#endif

static void MenuNetworkDetails(const struct FM_MenuView *view)
{
    FOCAL_COMPONENT(MenuNetworkDetails) {
        const struct Focal_Theme *theme = Focal_theme();
        struct Focal_Row title = {0};
        char mac[18] = "-";
        char ip[16] = "---.---.---.---";
        char ssid[33] = {0};
#ifdef FOCALIZED_NETWORK_PARAMETERS_POINTER
        const unsigned char *parameters = *(const unsigned char *const volatile *)
            FOCALIZED_NETWORK_PARAMETERS_POINTER;
        const unsigned char *identity = *(const unsigned char *const volatile *)
            FOCALIZED_NETWORK_IDENTITY_POINTER;
        if (identity) mac_address(mac, identity + FOCALIZED_NETWORK_MAC_OFFSET);
        if (parameters) {
            const unsigned char *network = parameters + FOCALIZED_NETWORK_SSID_OFFSET;
            if (network[0]) {
                unsigned int i;
                for (i = 0; i < sizeof(ssid) - 1 && network[i]; ++i) ssid[i] = network[i];
                ip_address(ip, network + sizeof(ssid) - 1);
            }
        }
#endif
        Focal_textSet(&title.label, FM_MenuNode_title(view->node));
        CLAY(FOCAL_ID("page"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
            .backgroundColor = theme->group.page,
        }) {
            FOCAL_FULL_PAGE_TITLE(.title = &title,
                                 .appearance = FOCAL_TITLE_APPEARANCE_FULL_PAGE);
            FOCAL_BACK_BUTTON(.on_back = back_tapped);
            FOCAL_GROUP("connection") {
                FOCAL_GROUP_ROW("mac", .label = "MAC ADDRESS", .value = mac);
                FOCAL_GROUP_ROW("ip", .label = "IP ADDRESS", .value = ip);
                FOCAL_GROUP_ROW("ssid", .label = "SSID", .detail = ssid[0] ? ssid : "-");
            }
        }
    }
}
FM_MENU_VIEW(MenuNetworkDetails);
