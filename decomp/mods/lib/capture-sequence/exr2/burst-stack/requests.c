/* The half-press and the shooting display's requests on the X70 1.10. Native
 * S1 can be replayed from the record history without passing the queued-key
 * reader, so the half-press is told at its single native action. */
#include "x70mod.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "x70_record_half_press.h"
#include "ui/record/frame_policy.h"
#include "ui/record/ui_input_settings.h"
#include "../../include/fm_shooting_requests.h"

#define MODE_REC 3
#define MODE_PLAYBACK 4
#define RECORD_MODE_MOVIE 0x2c
#define FIRST_REQUEST 0x20bu     /* the token kinds of FM_ShootingState_HALF_PRESS to CAPTURE */
#define DRIVE_SCREEN 0xef       /* ov48u_override_category of stock's DRIVE screen */

extern int ui_send_event(unsigned int event, int argument);
extern int ui_category_code_bit_is_set(unsigned int code);
extern void ui_submit_record_event(unsigned int event);
extern int ui_rec_s1_candidate(void), ui_rec_s1off_candidate(void);
extern int ui_machine_26_action_2(void), ui_machine_27_action_2(void), ui_machine_27_action_5(void);
extern const short ov48u_override_category;

FM_NOTICE_EVENT_DEFINE(FM_HalfPressStarting);
FM_EVENT_DEFINE(FM_HalfPressReleasing);
FM_EVENT_DEFINE(FM_HalfPressReleased);
FM_EVENT_DEFINE(FM_HalfPressRequested);
FM_EVENT_DEFINE(FM_HalfPressCompleted);

static int observing = -115;

unsigned int FM_ShootingRequests_state(void)
{
    const unsigned int mode = (unsigned int)READ(frame_policy.field_ce08);
    unsigned int state = 0, i;
    for (i = 0; i < 5; ++i)
        if (ui_category_code_bit_is_set((FIRST_REQUEST + i) << 16)) state |= FM_ShootingState_HALF_PRESS << i;
    /* Pending and running page changes of the UI. */
    if (READ(frame_policy.sm_state) || READ(frame_policy.field_edc8)) state |= FM_ShootingState_CHANGING;
    if (READ(menu_cursor.active_1368)) state |= FM_ShootingState_MENU;
    if (x70_menu_presenter_open && x70_menu_presenter_open()) state |= FM_ShootingState_MOD_MENU;
    if (mode != MODE_REC) state |= FM_ShootingState_NOT_SHOOTING;
    if (mode == MODE_PLAYBACK) state |= FM_ShootingState_PLAYBACK;
    if (ui_input_settings.record_mode == RECORD_MODE_MOVIE) state |= FM_ShootingState_MOVIE;
    if ((unsigned short)READ(ov48u_override_category) == DRIVE_SCREEN) state |= FM_ShootingState_DRIVE;
    return state;
}

int FM_ShootingRequests_ready(void)
{
    const int native = x70_record_half_press_ready();
    return native ? native : observing;
}
int FM_ShootingRequests_post(void (*work)(void)) { return x70_menu_post(work); }

_Static_assert(sizeof(struct FM_ShootingTimer) == sizeof(struct x70_timer), "a lifetime timer");
static struct x70_timer *native(struct FM_ShootingTimer *timer) { return (struct x70_timer *)timer; }
int FM_ShootingRequests_repeat(struct FM_ShootingTimer *timer, unsigned int ms, void (*work)(void))
{ return x70_timer_start(native(timer), X70_TIMER_PERIODIC, ms, work); }
int FM_ShootingRequests_after(struct FM_ShootingTimer *timer, unsigned int ms, void (*work)(void))
{ return x70_timer_start(native(timer), X70_TIMER_ONESHOT, ms, work); }
void FM_ShootingRequests_stop(struct FM_ShootingTimer *timer) { (void)x70_timer_stop(native(timer)); }
int FM_ShootingRequests_hold(int (*busy)(void *unused)) { return x70_lifetime_hold(busy, 0); }
void FM_ShootingRequests_unhold(int handle) { x70_lifetime_release(handle); }

int FM_ShootingRequests_send(unsigned int event) { return ui_send_event(event, 0); }
void FM_ShootingRequests_closeMenu(void) { (void)x70_menu_close(); }
/* The stock UI owner consumes this deferred display request after its current
 * callback. Parameter publication alone leaves the old REC page and its input
 * snapshot visible. */
void FM_ShootingRequests_redraw(void) { ui_submit_record_event(0x509); }

static void half_press(const struct x70_record_half_press_event *event)
{
    if (event->kind == X70_RECORD_HALF_PRESS_REQUEST) {
        const struct FM_HalfPressRequested requested = {event->token, event->status};
        FM_HalfPressRequested_emit(&requested);
    } else if (event->kind == X70_RECORD_HALF_PRESS_COMPLETE) {
        const struct FM_HalfPressCompleted completed = {event->token};
        FM_HalfPressCompleted_emit(&completed);
    }
}
static void observe(void) { observing = x70_record_half_press_observe(half_press); }
FM_ON(FM_BootScreenOn, observe);

int FM_ShootingRequests_halfPress(void)
{
    FM_HalfPressStarting_emit();
    return ui_rec_s1_candidate();
}
FM_HOOK_CALL(ui_machine_26_action_2, ui_rec_s1_candidate, 1, FM_ShootingRequests_halfPress);

static int releasing(void)
{
    int keep = 0;
    const struct FM_HalfPressReleasing asked = {&keep};
    struct FM_HalfPressReleased released;
    FM_HalfPressReleasing_emit(&asked);
    if (keep) return 0;
    released.status = ui_rec_s1off_candidate();
    FM_HalfPressReleased_emit(&released);
    return released.status;
}
FM_HOOK_CALL(ui_machine_27_action_2, ui_rec_s1off_candidate, 1, releasing);
FM_HOOK_CALL(ui_machine_27_action_5, ui_rec_s1off_candidate, 1, releasing);
