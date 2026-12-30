/* QUICK START.
 *
 * When POWER turns off, stock decides "sleep or power off" from one number,
 * ui_calculate_mode_dependent_delay_value (0x008fa6bc): the sleep window in
 * seconds, 0 for a full power-off. HIGH PERFORMANCE reaches it only through
 * setting 0xe5. Its only callers are four direct calls, all wrapped here:
 *   ui_update_event_state (POWER OFF event 0x11)            0x008faadc
 *   ui_sys_dsc_sleep (the delay loaded into the wake timer)  0x0103b6c8
 *   ui_alarm81_remaining_time_... (interval alarm check)     0x010537b4
 *   ui_select_next_operation_state (case 0x10)               0x01066ed0
 * The wrapper returns the QUICK START window instead, so the camera sleeps
 * with RAM in self-refresh (FujiMod stays resident) while HIGH PERFORMANCE,
 * and the eco timer, LCD rate and AF paths that read it, stay as the user set
 * them. Setting 0xe5 is never written. Wrapping the calls keeps stock's own
 * body, so QUICK START OFF is stock to the instruction.
 *
 * Precedence: QUICK START OFF leaves stock untouched, its HIGH PERFORMANCE
 * window included. Any other value is the window, even when stock would
 * return its own HIGH PERFORMANCE window. Interval shooting (setting 0x182)
 * keeps the stock value, and the exclusions in the deciders (USB, JIG/UPDATE,
 * ce38 bits 0x17/0x18/0x1b, 11ba0 states 2/3, USB mode 0xae) still force a
 * full power-off after this returns. A wake while POWER is still OFF (the
 * timer expiring, a card or USB event) powers off, as in stock.
 *
 * One hardware sleep at most: the wake timer clamps at 0xfffffffe ticks
 * (1431 s), and stock's longest window is 1428 s. */
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_menu_setup.h"
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "fm_cardio_events.h"

#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define QUICK_START_CAP_S 1428
#define INTERVAL_STATUS_SETTING 0x182

extern int ui_setting_get_current_profile_value_forward(int setting, int index);
extern int quick_start_stock_delay(void) __asm__("ui_calculate_mode_dependent_delay_value");
/* Metadata-only references for the call-site records (af/policy.c). */
extern const unsigned char quick_start_delay_callee __asm__("ui_calculate_mode_dependent_delay_value");
extern const unsigned char quick_start_event_state __asm__("ui_update_event_state");
extern const unsigned char quick_start_dsc_sleep __asm__("ui_sys_dsc_sleep");
extern const unsigned char quick_start_alarm_check __asm__("ui_alarm81_remaining_time_exceeds_debug168_plus_query");
extern const unsigned char quick_start_next_state __asm__("ui_select_next_operation_state");

int quick_start_delay(void)
{
    int window = READ(x70_quick_start_seconds);
    if (window > 0 && ui_setting_get_current_profile_value_forward(INTERVAL_STATUS_SETTING, 0) != 1)
        return window < QUICK_START_CAP_S ? window : QUICK_START_CAP_S;
    return quick_start_stock_delay();
}
FM_HOOK_CALL(quick_start_event_state, quick_start_delay_callee, 1, quick_start_delay);
FM_HOOK_CALL(quick_start_dsc_sleep, quick_start_delay_callee, 1, quick_start_delay);
FM_HOOK_CALL(quick_start_alarm_check, quick_start_delay_callee, 1, quick_start_delay);
FM_HOOK_CALL(quick_start_next_state, quick_start_delay_callee, 1, quick_start_delay);

static const struct FM_ActionChoiceDeclaration choices[] = {
    {"OFF", 0}, {"10 MIN", X70_QUICK_START_10_MIN}, {"23 MIN", X70_QUICK_START_23_MIN},
};
FM_ACTION(quick_start, .label = "QUICK START", .value = &x70_quick_start_seconds,
          .description = "HIGH PERFORMANCE uses more battery.",
          FM_CHOICES(choices), .settings = &x70_menu_settings);
FM_MENU(quick_start, VALUE(quick_start));
/* POWER MANAGEMENT is a stock page: the row follows its stock rows. */
FM_MENU_ATTACH(quick_start, IN(power_management));
