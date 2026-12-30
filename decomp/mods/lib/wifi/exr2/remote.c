#include "fm_hook.h"
#include "../include/fm_wifi_remote.h"
#include "ui/record/record_playback_transition_state.h"
#define X70_DISCOVERY_EXTERNAL_VIEW
#include "connectivity/wifi/management/network_discovery_state.h"

enum {
    CLIENT_REMOTE = 5,
    PC_AUTO_SAVE = 0,
    REMOTE_OPERATION = 4,
    AWAIT_UI = 2,
    WLAN_STATUS = 0x884,
    REMOTE_STATUS = 6,
    WIFI_MODE = 7,
    WIFI_DISPATCH = 6,
    WAIT_FOR_START = 1,
    ACCEPTED = 2,
};

FM_EVENT_DEFINE(FM_WifiRemoteRequest);

extern void route_network_catalog_property(unsigned, const unsigned char *, unsigned);
extern void route_network_primary_property(unsigned, const void *, unsigned);

static int selected(unsigned mode)
{
    unsigned select = 0;
    FM_WifiRemoteRequest_emit(&(struct FM_WifiRemoteRequest){mode, &select});
    return select != 0;
}

static int station_remote(void)
{
    return x70_discovery.interface_selection && x70_discovery.active_operation == REMOTE_OPERATION &&
           selected(CLIENT_REMOTE);
}

/* The ordinary catalog setter acknowledges DF01 without queuing a change.
 * The stock wireless mode selector owns the request and its completion. */
static void FM_WifiRemote_write(unsigned property, const unsigned char *data, unsigned length)
{
    if (property == 0xdf01 && length == 2 && x70_discovery.interface_selection &&
        x70_discovery.active_operation == PC_AUTO_SAVE && selected(data[0] | (data[1] << 8))) {
        route_network_primary_property(property, data, length);
        return;
    }
    FM_STOCK(route_network_catalog_property)(property, data, length);
}
FM_HOOK_ENTRY(route_network_catalog_property, FM_WifiRemote_write);

extern int ui_top_default_state4(void);
extern int ui_machine_55_event_dispatch(void);
extern int ui_machine_76_event_dispatch(void);
extern void ui_frame_set_field_ce08(int);
extern void ui_request_execution_229_with_value(int);

/* PC Auto Save stays in playback. Handle the stock WLAN status notification
 * here so execution 229 runs on the UI task. Switch dispatchers only after
 * the wireless controller has accepted the request. */
static int FM_WifiRemote_playback(void)
{
    /* Use the network task's pending operation. Cancellation or completion
     * retires it, so no private request flag can outlive the connection. */
    if (record_transition_ui.execution_command != WLAN_STATUS ||
        playback_mode_status.field_00578 != REMOTE_STATUS ||
        x70_discovery.command_phase != AWAIT_UI || !station_remote())
        return ui_machine_55_event_dispatch();
    ui_request_execution_229_with_value(1);
    int result = ui_machine_76_event_dispatch();
    if (result == ACCEPTED) {
        ui_frame_set_field_ce08(WIFI_MODE);
        record_transition_state.value = WIFI_DISPATCH;
        record_transition_state.playback_setting_step = WAIT_FOR_START;
    }
    return result;
}
FM_HOOK_CALL(ui_top_default_state4, ui_machine_55_event_dispatch, 1, FM_WifiRemote_playback);

extern const unsigned char *x70_network_get_lan_peer(unsigned);
extern void x70_event_process_open(void);
extern void x70_image_process_open(void);

/* On a station network the LAN peer is the AP, while the two new TCP
 * connections come from the importer. Both stock acceptors still compare
 * all six bytes of the incoming hardware address before accepting data. */
static const unsigned char *FM_WifiRemote_peer(unsigned connection)
{
    const struct X70SocketStateView *command = &x70_socket_state_views[0];
    if (command->socket >= 0 && command->connection == connection &&
        command->peer_address.address && station_remote())
        return command->hardware_address;
    return x70_network_get_lan_peer(connection);
}
FM_HOOK_CALL(x70_event_process_open, x70_network_get_lan_peer, 1, FM_WifiRemote_peer);
FM_HOOK_CALL(x70_image_process_open, x70_network_get_lan_peer, 1, FM_WifiRemote_peer);
