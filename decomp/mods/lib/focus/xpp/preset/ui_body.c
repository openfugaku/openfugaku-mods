/* XPP UI ownership and native AF-L routes for the shared gesture engine. */
#include "../../include/fm_focus_preset.h"
#include "ui_state.h"

extern volatile unsigned char ui_mode;
extern volatile unsigned char input_focus_mode, input_record_mode, record_exposure_status;
extern int x70_menu_rec_without_active_menu(void);
extern volatile unsigned short ui_c_rec_state;
extern char ui_info[];
extern unsigned int dispatch_current_task(void);
extern int ui_c_rec_action_415(void), ui_c_rec_action_422(void);
extern int ui_c_rec_action_423(void), ui_c_rec_action_424(void);
extern int ui_c_rec_action_425(void), ui_c_rec_action_427(void);
extern int ui_c_rec_action_428(void);
#ifdef XPP_SNAP_AF_LOCK_KEY
extern int ui_fn_has_lock_action(unsigned int conversion, unsigned int key);
#endif
#if defined(XPP_SNAP_AF_LOCK_KEY) || defined(XPP_SNAP_INSTANT_AF_EVENT)
extern void ui_queue_priority_event(unsigned int code, unsigned int argument, unsigned short flags);
#endif

static int snap_ui_owner(void)
{
    return ui_mode == 3 && dispatch_current_task() == 1;
}

unsigned int FM_FocusPreset_uiMode(void) { return ui_mode; }
unsigned int FM_FocusPreset_recState(void)
{
    return snap_ui_owner() ? ui_c_rec_state : 0;
}

/* Still-photo Snap policy; stock permission remains mandatory before a move.
 * XPP mode0x12 is Fireworks, while Motion JPEG is0x2c. These are snapshots,
 * never calls to permission helpers that can clear native request fields. */
int FM_FocusPreset_modeOk(void)
{
    return snap_ui_owner() && input_focus_mode == 0 &&
        record_exposure_status != 1 && input_record_mode != 0x2c;
}

int FM_FocusPreset_recIdle(void)
{
    unsigned int state;
    if (!snap_ui_owner() || !x70_menu_rec_without_active_menu()) return 0;
    state = ui_c_rec_state;
    return snap_rec_is_idle(state);
}

int FM_FocusPreset_focusLocked(void)
{
    /* Native AF-L's release-only state has no new Snap request. */
    return snap_ui_owner() && ui_c_rec_state == XPP_SNAP_REC_AF_LOCKED;
}

void FM_FocusPreset_consumeInput(void)
{
    volatile unsigned int *event = (volatile unsigned int *)ui_info;
    if (!snap_ui_owner()) return;
    /* Match the native UI loop's consumed-event clear, including its full
     * third word. The payload starts at +12; it must remain untouched. */
    event[0] = event[1] = event[2] = 0;
}

int FM_FocusPreset_instantAf(int release, unsigned int key)
{
    if (!snap_ui_owner()) return 0;
#ifdef XPP_SNAP_INSTANT_AF_EVENT
    unsigned int state = ui_c_rec_state;
    (void)key;
    if (state < XPP_SNAP_REC_IDLE_FIRST || state > XPP_SNAP_REC_AF_LOCKED ||
        (!release && state == XPP_SNAP_REC_AF_LOCKED)) return 0;
    /* X-E3 stock Fn-to-lock queues this separate MF event, which has its
     * own C_REC rows for press and release and no remappable scanner key. */
    ui_queue_priority_event(XPP_SNAP_INSTANT_AF_EVENT, 0, release ? 0x800u : 0);
#else
#ifdef XPP_SNAP_AF_LOCK_KEY
    /* AF-L's lock route uses the live native assignment and lock mode.
     * The UI task drains priority events before its next filtered event. */
    if (key == XPP_SNAP_AF_LOCK_KEY && ui_fn_has_lock_action(XPP_SNAP_FN_CONVERSION, key)) {
        ui_queue_priority_event(key, 0, release ? 0x800 : 0);
        return 1;
    }
#else
    (void)key;
#endif
    /* Exact C_REC AF-L rows 0x5c/0x5d, not the X70 row numbers. These
     * handlers retain native permission, setting and release cleanup. The
     * pending batch becomes a synthetic event on the next UI iteration;
     * routes that need a current-command dispatch already perform it. */
    switch (ui_c_rec_state) {
    case 4:
        if (release) ui_c_rec_action_427();
        else ui_c_rec_action_423();
        break;
    case 5:
        if (release) ui_c_rec_action_425();
        else ui_c_rec_action_424();
        break;
    case 6:
        if (release) ui_c_rec_action_428();
        else ui_c_rec_action_415();
        break;
    case 7:
        if (!release) return 0; /* native press action is null */
        ui_c_rec_action_422();
        break;
    default:
        return 0;
    }
#endif
    return 1; /* routed to stock; stock still decides whether AF is allowed */
}
