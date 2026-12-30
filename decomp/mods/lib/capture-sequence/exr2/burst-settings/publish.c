#include "x70mod.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "imaging/pipeline/image_service_packets.h"
#include "../../include/fm_burst_settings.h"

#define SETTINGS_REQUEST 0x20du     /* a token's kind */
#define ENDED 0x816u                /* the completions of a settings request */
#define ENDED_IN_MENU 0x829u

extern unsigned int dispatch_current_task(void);
extern int ui_apply_record_params_after_avout(void);
extern int image_service_send_020c(const struct image_service_copy_request *);

FM_EVENT_DEFINE(FM_SettingsPublishRequested);
FM_EVENT_DEFINE(FM_SettingsPublished);

X70_SHARED static unsigned int publishing, publishing_task;
X70_SHARED static void (*previous_observer)(unsigned int, unsigned int, unsigned int);
static int observing = -115;

int FM_BurstSettings_send(const struct image_service_copy_request *request)
{
    const int status = image_service_send_020c(request);
    if (publishing && publishing_task == dispatch_current_task()) {
        const struct FM_SettingsPublishRequested requested = {request->first, status};
        FM_SettingsPublishRequested_emit(&requested);
    }
    return status;
}
FM_HOOK_CALL(ui_apply_record_params_after_avout, image_service_send_020c, 1, FM_BurstSettings_send);

int FM_BurstSettings_publish(void)
{
    int status;
    if (publishing) return -16;
    publishing_task = dispatch_current_task();
    publishing = 1;
    status = ui_apply_record_params_after_avout();
    publishing = 0;
    return status;
}

static void observe(unsigned int code, unsigned int token, unsigned int phase)
{
    if ((code == ENDED || code == ENDED_IN_MENU) && token >> 16 == SETTINGS_REQUEST) {
        const struct FM_SettingsPublished published = {token};
        FM_SettingsPublished_emit(&published);
    }
    if (previous_observer) previous_observer(code, token, phase);
}
int FM_BurstSettings_ready(void)
{
    if (observing == -115) {
        previous_observer = x70_menu_input_observer;
        observing = x70_stock_store(&x70_menu_input_observer, (unsigned int)observe);
    }
    return observing;
}
unsigned int FM_BurstSettings_changes(void) { return x70_settings_generation(); }
int FM_BurstSettings_observeChanges(void (*changed)(unsigned int count))
{ return x70_settings_generation_observe(changed); }
