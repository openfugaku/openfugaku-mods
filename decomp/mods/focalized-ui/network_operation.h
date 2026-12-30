#ifndef FOCALIZED_NETWORK_OPERATION_H
#define FOCALIZED_NETWORK_OPERATION_H

#include "direct_actions.h"
#include "focal_ui.h"
#include "fm_id.h"

enum Focalized_NetworkPage {
    FOCALIZED_NETWORK_STARTING,
    FOCALIZED_NETWORK_PHONE,
    FOCALIZED_NETWORK_SAVED_PHONE,
    FOCALIZED_NETWORK_TIMEOUT,
    FOCALIZED_NETWORK_HELP,
    FOCALIZED_NETWORK_CONFIRM_PHONE,
    FOCALIZED_NETWORK_LOST,
    FOCALIZED_NETWORK_DISCONNECTED,
    FOCALIZED_NETWORK_TRANSFER_CONFIRM,
    FOCALIZED_NETWORK_TRANSFER_PHOTO,
    FOCALIZED_NETWORK_TRANSFER_RUNNING,
    FOCALIZED_NETWORK_TRANSFER_FINISHED,
    FOCALIZED_NETWORK_TRANSFER_ERROR,
    FOCALIZED_NETWORK_WPS_BUTTON,
    FOCALIZED_NETWORK_WPS_PIN,
    FOCALIZED_NETWORK_WPS_CANCELLED,
    FOCALIZED_NETWORK_WPS_FAILED,
    FOCALIZED_NETWORK_WPS_SEARCH,
    FOCALIZED_NETWORK_WPS_CONNECT,
    FOCALIZED_NETWORK_WPS_CONFIRM,
    FOCALIZED_NETWORK_WPS_REGISTERING,
    FOCALIZED_NETWORK_WPS_REGISTERED,
    FOCALIZED_NETWORK_PC_SAVE_DESTINATIONS,
    FOCALIZED_NETWORK_PC_SAVE_ERROR,
    FOCALIZED_NETWORK_PC_SAVE_CONNECT,
    FOCALIZED_NETWORK_PC_SAVE_SEARCH,
    FOCALIZED_NETWORK_PC_SAVE_CONFIRM,
    FOCALIZED_NETWORK_PC_SAVE_CHECKING,
    FOCALIZED_NETWORK_PC_SAVE_SAVING,
    FOCALIZED_NETWORK_PC_SAVE_COMPLETE,
    FOCALIZED_NETWORK_ROUTER,
    FOCALIZED_NETWORK_SSID,
    FOCALIZED_NETWORK_SECURITY,
    FOCALIZED_NETWORK_PASSWORD,
    FOCALIZED_NETWORK_SCAN,
    FOCALIZED_NETWORK_INSTAX_CONNECT,
    FOCALIZED_NETWORK_INSTAX_SELECT,
    FOCALIZED_NETWORK_INSTAX_SEND,
    FOCALIZED_NETWORK_INSTAX_END,
    FOCALIZED_NETWORK_INSTAX_CANCEL,
    FOCALIZED_NETWORK_INSTAX_ERROR,
};

enum Focalized_WirelessFunction {
    FOCALIZED_WIRELESS_NO_FUNCTION,
    FOCALIZED_WIRELESS_SEND_ONE,
    FOCALIZED_WIRELESS_SEND_MULTIPLE,
    FOCALIZED_WIRELESS_BROWSE,
    FOCALIZED_WIRELESS_LOCATION,
};

enum Focalized_WirelessError {
    FOCALIZED_WIRELESS_NO_ERROR,
    FOCALIZED_WIRELESS_APP_UNSUPPORTED,
    FOCALIZED_WIRELESS_APP_OUTDATED,
    FOCALIZED_WIRELESS_LOCATION_UNAVAILABLE,
};

enum Focalized_NetworkKind {
    FOCALIZED_NETWORK_WIRELESS,
    FOCALIZED_NETWORK_PC_SETUP,
    FOCALIZED_NETWORK_PC_MANUAL,
    FOCALIZED_NETWORK_PC_BACKUP,
    FOCALIZED_NETWORK_INSTAX,
};

enum { FOCALIZED_PC_DESTINATION_COUNT = 6 };

struct Focalized_NetworkPanel {
    FM_MenuId parent;
    enum Focalized_NetworkPage page;
    enum Focalized_NetworkKind kind;
    enum Focalized_WirelessFunction wireless_function;
    enum Focalized_WirelessError wireless_error;
    unsigned short remaining;
    unsigned char more_destinations, error, transfer_accepted;
    unsigned char destination_count, destination_index;
    char detail[33], camera_name[33], router_name[33], progress[33];
    unsigned char scanning;
    char destinations[FOCALIZED_PC_DESTINATION_COUNT][33];
};

int Focalized_networkOperationBegin(enum Focalized_DirectOpening opening) __attribute__((weak));
const struct Focalized_NetworkPanel *Focalized_networkOperationView(void) __attribute__((weak));
int Focalized_networkOperationNativeKey(const struct Focal_Event *event) __attribute__((weak));
void Focalized_networkOperationTick(void) __attribute__((weak));
void Focalized_networkOperationPanel(const struct Focalized_NetworkPanel *panel) __attribute__((weak));

static inline int Focalized_networkEditing(enum Focalized_NetworkPage page)
{
    return page == FOCALIZED_NETWORK_SSID || page == FOCALIZED_NETWORK_PASSWORD;
}

static inline int Focalized_networkOperationActive(void)
{
    return Focalized_networkOperationView && Focalized_networkOperationView();
}

#endif
