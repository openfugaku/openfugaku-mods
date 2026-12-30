#include "network_operation.h"
#include "focal_components.h"
#include "menu_observation.h"
#include "MenuStack.h"

void Focalized_networkOperationPanel(const struct Focalized_NetworkPanel *panel)
{
    const char *title = "WIRELESS COMMUNICATION";
    if (panel->kind == FOCALIZED_NETWORK_PC_SETUP) title = "SIMPLE SETUP";
    if (panel->kind == FOCALIZED_NETWORK_PC_MANUAL) title = "MANUAL SETUP";
    if (panel->kind == FOCALIZED_NETWORK_PC_BACKUP) title = "PC AUTO SAVE";
    if (panel->kind == FOCALIZED_NETWORK_INSTAX) title = "INSTAX PRINTER PRINT";
    const char *message = "Starting Wi-Fi";
    const char *alternate = 0, *detail_label = 0, *confirm = 0, *cancel = 0;
    const char *observed_value = panel->detail;
    const int transfer_choice = panel->page == FOCALIZED_NETWORK_TRANSFER_CONFIRM;
    const int photo = panel->page == FOCALIZED_NETWORK_INSTAX_SELECT ||
        (panel->page == FOCALIZED_NETWORK_TRANSFER_PHOTO &&
         panel->wireless_function <= FOCALIZED_WIRELESS_SEND_MULTIPLE);
    const int show_remaining = panel->wireless_function == FOCALIZED_WIRELESS_SEND_MULTIPLE &&
        (panel->page == FOCALIZED_NETWORK_TRANSFER_RUNNING || panel->page == FOCALIZED_NETWORK_TRANSFER_FINISHED);
    const int wireless_error = panel->page == FOCALIZED_NETWORK_TRANSFER_ERROR ||
        panel->page == FOCALIZED_NETWORK_INSTAX_ERROR;
    char remaining_text[6] = {0};
    char *remaining = remaining_text + sizeof(remaining_text) - 1;
    if (show_remaining) {
        unsigned int frames = panel->remaining;
        do {
            *--remaining = '0' + frames % 10;
            frames /= 10;
        } while (frames);
        observed_value = remaining;
    }
    switch (panel->wireless_function) {
    case FOCALIZED_WIRELESS_SEND_ONE: title = "SEND INDIVIDUAL IMAGE"; break;
    case FOCALIZED_WIRELESS_SEND_MULTIPLE: title = "SEND SELECTED IMAGES"; break;
    case FOCALIZED_WIRELESS_BROWSE: title = "BROWSE FROM PHONE"; break;
    case FOCALIZED_WIRELESS_LOCATION: title = "LOCATION INFO SEARCH"; break;
    default: break;
    }
    if (panel->page >= FOCALIZED_NETWORK_PC_SAVE_ERROR &&
        panel->page <= FOCALIZED_NETWORK_PC_SAVE_COMPLETE) title = "PC AUTO SAVE";
    if (panel->page >= FOCALIZED_NETWORK_WPS_CONFIRM) detail_label = "PC";
    static const char *const security[] = {"NONE", "WEP", "WPA/WPA2"};
    unsigned int choices = panel->destination_count;
    const int list = panel->page == FOCALIZED_NETWORK_PC_SAVE_DESTINATIONS ||
        panel->page == FOCALIZED_NETWORK_ROUTER;
    struct Focal_FooterHint hints[3] = {0};
    unsigned int count = 0;
    switch (panel->page) {
    case FOCALIZED_NETWORK_STARTING:
        break;
    case FOCALIZED_NETWORK_PHONE:
        message = "Open FUJIFILM Camera Remote and select a function.";
        alternate = "DOWN  HELP";
        detail_label = "CAMERA";
        break;
    case FOCALIZED_NETWORK_SAVED_PHONE:
        message = "Open FUJIFILM Camera Remote on the saved phone.";
        alternate = "DOWN  HELP";
        detail_label = "PHONE";
        hints[count++] = (struct Focal_FooterHint){.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "CHANGE PHONE"};
        break;
    case FOCALIZED_NETWORK_TIMEOUT:
        message = "No phone connected.";
        alternate = "DOWN  HELP";
        hints[count++] = (struct Focal_FooterHint){.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "RETRY"};
        break;
    case FOCALIZED_NETWORK_HELP:
        message = "Install FUJIFILM Camera Remote on your phone to connect.";
        hints[count++] = (struct Focal_FooterHint){.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "EXIT"};
        break;
    case FOCALIZED_NETWORK_CONFIRM_PHONE:
        message = "Connect to this phone?";
        detail_label = "PHONE";
        hints[count++] = (struct Focal_FooterHint){.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "CONNECT"};
        hints[count++] = (struct Focal_FooterHint){.glyph_role = FOCAL_FOOTER_GLYPH_CANCEL, .text = "CANCEL"};
        break;
    case FOCALIZED_NETWORK_LOST:
        message = "Connection lost.";
        break;
    case FOCALIZED_NETWORK_DISCONNECTED:
        message = "Disconnected";
        break;
    case FOCALIZED_NETWORK_TRANSFER_CONFIRM:
        message = "It may take a while.";
        observed_value = panel->transfer_accepted ? "OK" : "CANCEL";
        confirm = "SET";
        cancel = "BACK";
        break;
    case FOCALIZED_NETWORK_TRANSFER_PHOTO:
        message = photo ? "Select an image." : "Connecting to the phone.";
        if (photo) {
            alternate = "LEFT/RIGHT  SELECT IMAGE";
            confirm = "SEND";
        }
        cancel = "CANCEL";
        break;
    case FOCALIZED_NETWORK_TRANSFER_RUNNING:
        message = panel->wireless_function == FOCALIZED_WIRELESS_SEND_ONE ||
            panel->wireless_function == FOCALIZED_WIRELESS_SEND_MULTIPLE ? "Sending images." : "Connecting to the phone.";
        cancel = "CANCEL";
        break;
    case FOCALIZED_NETWORK_TRANSFER_FINISHED:
        message = 0;
        if (panel->wireless_function == FOCALIZED_WIRELESS_SEND_MULTIPLE)
            message = "Sending completed. Disconnected.";
        else if (panel->wireless_function == FOCALIZED_WIRELESS_LOCATION)
            message = "Location search completed.";
        break;
    case FOCALIZED_NETWORK_TRANSFER_ERROR:
        switch (panel->wireless_error) {
        case FOCALIZED_WIRELESS_APP_UNSUPPORTED: message = "Cannot communicate with this app."; break;
        case FOCALIZED_WIRELESS_APP_OUTDATED: message = "Update the app and try again."; break;
        case FOCALIZED_WIRELESS_LOCATION_UNAVAILABLE: message = "Cannot retrieve location information."; break;
        default: message = 0; break;
        }
        break;
    case FOCALIZED_NETWORK_WPS_BUTTON:
        message = "Press the WPS button on your Wi-Fi router.";
        alternate = "UP  CONNECT BY PIN CODE";
        break;
    case FOCALIZED_NETWORK_WPS_PIN:
        title = "WPS PIN CODE";
        message = "Enter this WPS PIN on your Wi-Fi router.";
        alternate = "UP  USE WPS BUTTON";
        detail_label = "PIN";
        break;
    case FOCALIZED_NETWORK_WPS_CANCELLED:
        message = "Setup cancelled";
        break;
    case FOCALIZED_NETWORK_WPS_FAILED:
        message = "Wi-Fi setup could not be completed.";
        hints[count++] = (struct Focal_FooterHint){.glyph_role = FOCAL_FOOTER_GLYPH_CANCEL, .text = "EXIT"};
        break;
    case FOCALIZED_NETWORK_WPS_CONNECT:
    case FOCALIZED_NETWORK_PC_SAVE_CONNECT:
        message = "Connecting to the Wi-Fi router.";
        cancel = "CANCEL";
        break;
    case FOCALIZED_NETWORK_WPS_SEARCH:
    case FOCALIZED_NETWORK_PC_SAVE_SEARCH:
        message = "Searching for the destination PC.";
        cancel = "CANCEL";
        break;
    case FOCALIZED_NETWORK_WPS_CONFIRM:
        message = "Register this destination?";
        if (panel->more_destinations) alternate = "DOWN  VIEW OTHER DESTINATIONS";
        confirm = "REGISTER";
        cancel = "CANCEL";
        break;
    case FOCALIZED_NETWORK_WPS_REGISTERING:
        message = "Registering this destination.";
        cancel = "CANCEL";
        break;
    case FOCALIZED_NETWORK_WPS_REGISTERED:
        message = "Registration completed.";
        confirm = "DONE";
        break;
    case FOCALIZED_NETWORK_PC_SAVE_DESTINATIONS:
        title = "SELECT DESTINATION PC";
        message = panel->destination_count ? 0 : "No destinations registered.";
        if (panel->destination_index < panel->destination_count) {
            observed_value = panel->destinations[panel->destination_index];
            confirm = "SELECT";
        }
        cancel = "CANCEL";
        break;
    case FOCALIZED_NETWORK_PC_SAVE_ERROR:
        switch (panel->error) {
        case 1: message = "Disconnected"; break;
        case 2: message = "Connection lost."; break;
        case 3: message = "Could not connect to the Wi-Fi router."; break;
        case 4: message = "Could not connect to the destination PC."; break;
        default: message = "PC Auto Save could not be completed."; break;
        }
        break;
    case FOCALIZED_NETWORK_PC_SAVE_CONFIRM:
        message = "Start PC Auto Save?";
        confirm = "START";
        cancel = "CANCEL";
        break;
    case FOCALIZED_NETWORK_PC_SAVE_CHECKING:
        message = "Checking files to be saved.";
        cancel = "CANCEL";
        break;
    case FOCALIZED_NETWORK_PC_SAVE_SAVING:
        message = "Saving files.";
        cancel = "CANCEL";
        break;
    case FOCALIZED_NETWORK_PC_SAVE_COMPLETE:
        message = "PC Auto Save completed.";
        break;
    case FOCALIZED_NETWORK_ROUTER:
        title = "SELECT FROM NETWORK LIST";
        message = panel->scanning ? "Searching for Wi-Fi networks." :
            choices ? 0 : "No Wi-Fi networks found.";
        if (panel->destination_index < choices) {
            observed_value = panel->destinations[panel->destination_index];
            confirm = "SELECT";
        }
        cancel = "CANCEL";
        break;
    case FOCALIZED_NETWORK_SECURITY:
        title = "SECURITY TYPE";
        message = 0;
        choices = sizeof(security) / sizeof(*security);
        if (panel->destination_index < choices) observed_value = security[panel->destination_index];
        confirm = "SELECT";
        cancel = "BACK";
        break;
    case FOCALIZED_NETWORK_SCAN:
        message = "Searching for Wi-Fi networks.";
        cancel = "CANCEL";
        break;
    case FOCALIZED_NETWORK_INSTAX_CONNECT:
        message = "Connecting to printer.";
        detail_label = "PRINTER";
        cancel = "CANCEL";
        break;
    case FOCALIZED_NETWORK_INSTAX_SELECT:
        message = "Select an image.";
        alternate = "LEFT/RIGHT  SELECT IMAGE";
        confirm = "PRINT";
        cancel = "CANCEL";
        break;
    case FOCALIZED_NETWORK_INSTAX_SEND:
        message = "Sending image to printer.";
        cancel = "CANCEL";
        break;
    case FOCALIZED_NETWORK_INSTAX_END:
        message = "Image sent to printer.";
        break;
    case FOCALIZED_NETWORK_INSTAX_CANCEL:
        message = "Printing canceled.";
        break;
    case FOCALIZED_NETWORK_INSTAX_ERROR:
        message = "Could not print the image.";
        break;
    case FOCALIZED_NETWORK_SSID:
    case FOCALIZED_NETWORK_PASSWORD:
        Focalized_MenuObservation_title(panel->page == FOCALIZED_NETWORK_PASSWORD ?
                                        "ENTER PASSWORD" : "ENTER SSID");
        MENU_MODAL(.accent = FOCAL_ACCENT_BLUE);
        return;
    }
    if (alternate)
        hints[count++] = (struct Focal_FooterHint){.glyph_role = FOCAL_FOOTER_GLYPH_INLINE, .text = alternate};
    if (confirm)
        hints[count++] = (struct Focal_FooterHint){.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = confirm};
    if (cancel || alternate)
        hints[count++] = (struct Focal_FooterHint){.glyph_role = FOCAL_FOOTER_GLYPH_CANCEL,
                                                  .text = cancel ? cancel : "CANCEL"};

    FOCAL_COMPONENT(MenuNetworkOperation) {
        const struct Focal_Theme *theme = Focal_theme();
        const Clay_ElementId screen = FOCAL_ID("network");
        struct Focal_Row header = {0};
        Focal_textSet(&header.label, title);
        CLAY(screen, {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
            .backgroundColor = photo ? (Clay_Color){0} : theme->group.page,
        }) {
            FOCAL_FULL_PAGE_TITLE(.title = &header, .appearance = photo ?
                FOCAL_TITLE_APPEARANCE_LIVE_FULL_PAGE : FOCAL_TITLE_APPEARANCE_FULL_PAGE);
            if (!photo && (message || show_remaining)) {
                FOCAL_GROUP("operation") {
                    if (message) FOCAL_GROUP_ROW("status", .detail = message, .warning = wireless_error);
                    if (detail_label && panel->detail[0])
                        FOCAL_GROUP_ROW("detail", .label = detail_label, .value = panel->detail);
                    if (panel->router_name[0])
                        FOCAL_GROUP_ROW("router", .label = "ROUTER", .value = panel->router_name);
                    if (panel->progress[0])
                        FOCAL_GROUP_ROW("progress", .label = "PROGRESS", .value = panel->progress);
                    if (show_remaining)
                        FOCAL_GROUP_ROW("remaining", .label = "REMAINING", .value = remaining);
                    if (panel->camera_name[0])
                        FOCAL_GROUP_ROW("camera", .label = "CAMERA", .value = panel->camera_name);
                }
            }
            if (transfer_choice) {
                FOCAL_GROUP("choices") {
                    FOCAL_GROUP_ROW("confirm", .label = "OK", .focused = panel->transfer_accepted);
                    FOCAL_GROUP_ROW("cancel", .label = "CANCEL", .focused = !panel->transfer_accepted);
                }
            }
            if ((list || panel->page == FOCALIZED_NETWORK_SECURITY) && choices) {
                FOCAL_GROUP("choices") {
                    for (unsigned int i = 0; i < choices; ++i) FOCAL_KEYED(i) {
                        FOCAL_GROUP_ROW("choice", .label = list ? panel->destinations[i] : security[i],
                                        .focused = i == panel->destination_index);
                    }
                }
            }
            if (count) FOCAL_KEY_ACTION_ROW(.hints = hints, .count = count,
                                          .placement = FOCAL_KEY_ACTION_BAR, .anchor = screen.id);
        }
    }
    Focalized_MenuObservation_title(title);
    Focalized_MenuObservation_focusedText(message, observed_value);
}
