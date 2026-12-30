/* The updates extension's exports table and lifetime hooks. The resident
 * ota-update/updates.c calls these functions through
 * struct FM_UpdatesExtension; fm_extension_fini leaves nothing running in
 * the image before the loader releases it. */
#include "fm_setup_updates.h"
#include "ota_update_platform.h"
#include "fm_net_platform.h"
#ifdef XPP_TARGET
#include "fm_net_worker.h"
#endif

int FM_SetupUpdates__scan(void);
int FM_SetupUpdates__join(const char *ssid, const char *password);
int FM_SetupUpdates__askPassword(const char *ssid);
int FM_SetupUpdates__check(void);
int FM_SetupUpdates__download(void);
int FM_SetupUpdates__cancel(void);
int FM_SetupUpdates__restart(void);
void FM_SetupUpdates__refresh_clock(struct FM_SetupState *state);
void FM_SetupUpdates__read_calendar(void);
int FM_SetupUpdates__job_active(void);
int FM_SetupUpdates__stop_wifi(void);
int FM_SetupUpdates__stop_delay(void);

const struct FM_UpdatesExtension fm_extension_exports = {
    FM_SetupUpdates__scan,
    FM_SetupUpdates__join,
    FM_SetupUpdates__askPassword,
    FM_SetupUpdates__check,
    FM_SetupUpdates__download,
    FM_SetupUpdates__cancel,
    FM_SetupUpdates__restart,
    FM_SetupUpdates__refresh_clock,
};

int fm_extension_init(void)
{
    FM_SetupUpdates__read_calendar();
    return 0;
}

int fm_extension_fini(void)
{
    static int stopping;
    int busy = 0;

    if (!stopping) {
        stopping = 1;
        (void)FM_SetupUpdates__cancel();
    }
    if (FM_SetupUpdates__job_active())
        busy = 1;
    if (FM_SetupUpdates__stop_wifi())
        busy = 1;
    if (FM_SetupUpdates__stop_delay())
        busy = 1;
    /* The NTP daemon's NuttX task parks between entries and its code is in
     * this image: without this the image never unloads after a check, and
     * the next session's jobs wait for it. */
#ifdef XPP_TARGET
    /* XPP runs those tasks on the network worker: stop it first. */
    if (!busy && (fm_net_worker_stop() || fm_nuttx_net_stop_tasks()))
        busy = 1;
#else
    if (fm_nuttx_net_stop_tasks())
        busy = 1;
#endif
    if (!busy)
        x70_ota_update_power_release();
    return busy ? FM_EXTENSION_BUSY : 0;
}
