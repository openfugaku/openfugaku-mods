/* The network task starts the driver in x70_network_initialize_lan_stage(1),
 * or in x70_network_restart_driver, and stops it in
 * x70_network_deinitialize_lan_stage(1). Sync, FUJIMOD SET-UP's downloads and
 * stock's own WIRELESS COMMUNICATION all come through these calls. */
#include "fm_hook.h"
#include "fm_lifetime_drain.h"
#include "../include/fm_wifi_heap.h"

extern int service_get_ready_status(int unused);
extern int service_run_global_cleanup(void);
extern void x70_network_initialize_lan_stage(unsigned int stage);
extern void x70_network_deinitialize_lan_stage(unsigned int stage);
extern void x70_network_restart_driver(void);
extern int dispatch_delay_ticks(unsigned int ticks);

enum { PAUSE_TICKS = 10, NOT_STARTED = -1 };

X70_SHARED struct FM_WifiHeapState FM_WifiHeap_state;

int FM_WifiHeap_pause(void)
{
    if (x70_lifetime_stopping()) return 0;
    (void)dispatch_delay_ticks(PAUSE_TICKS);
    return 1;
}

static int start_driver(int unused)
{
    int status = NOT_STARTED;
    x70_callback_issued();
    if (FM_WifiHeap_begin()) {
        status = service_get_ready_status(unused);
        /* Stock stops only a driver that started. */
        if (status) FM_WifiHeap_end();
    }
    x70_callback_returned();
    return status;
}
FM_HOOK_CALL(x70_network_initialize_lan_stage, service_get_ready_status, 1, start_driver);
FM_HOOK_CALL(x70_network_restart_driver, service_get_ready_status, 1, start_driver);

static int stop_driver(void)
{
    int status = service_run_global_cleanup();
    FM_WifiHeap_end();
    return status;
}
FM_HOOK_CALL(x70_network_deinitialize_lan_stage, service_run_global_cleanup, 1, stop_driver);
