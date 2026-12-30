/* X70 fixed-lens and native UI adapter for the shared Snap state machine. */
#include "snap_stock.h"
#include "../../include/fm_focus_preset.h"
#include "stock_state.h"
#include "x70_osd_image.h"

X70_SHARED int snap_target = -26;           /* pulses (1 m), infinity-direction frame */
X70_SHARED int snap_tolerance = 2;
X70_SHARED int snap_min_position = -200;
X70_SHARED int snap_max_position = 1200;
X70_SHARED int snap_overshoot = 0;          /* pulses past the target; 0 = single move */
X70_SHARED int snap_approach = 1;           /* +1 finish toward near, -1 toward infinity */
/* The lens driver's backlash step, counted in the position after a reversal and
 * added to the target after the lens last moved toward near: 21 counts on the
 * X70 1.10; the X100T 1.11 driver ends a move toward near 16 counts past the
 * target (emulator: 0.3m 206 -> 222, 1m -26 -> -10). */
X70_SHARED int snap_reversal_offset = FM_SNAP_FOCUS_REVERSAL_OFFSET;
X70_SHARED unsigned int snap_hyperfocal, snap_hyperfocal_once;
X70_SHARED int snap_coc_um = 20;

/* The gate word stock ui_frame_set_field_e350 stores; the stock ring handler
 * branches away when it is 1. frame_policy +0xe350 on the X70 1.10 (0x9017a4),
 * +0xd1e4 on the X100T 1.11 (0x906354). */
#define SNAP_RING_GATE() (*(const volatile int *)((const char *)&frame_policy + FM_SNAP_FOCUS_RING_GATE))

int FM_FocusPreset_available(void) { return 1; }
int FM_FocusPreset_tracksPosition(void) { return 1; }
int FM_FocusPreset_request(int target) { (void)target; return 0; }
int FM_FocusPreset_hasHyperfocal(void) { return 1; }

unsigned int FM_FocusPreset_uiMode(void)
{
    return SNAP_UI_MODE();
}

unsigned int FM_FocusPreset_recState(void)
{
    return SNAP_REC_STATE();
}

/* 1 when the stock ring handler of idle REC would move (patch .Lmode_ok). */
int FM_FocusPreset_modeOk(void)
{
    return SNAP_FOCUS_MODE() == 0 && SNAP_RING_GATE() != 1
        && READ(ui_input_settings.record_mode) != 0x12;
}

/* Target in counter pulses for the current direction (patch .Laim). The lens
 * driver adds its backlash step on reversal and counts it in the position:
 * after the lens last moved toward near the counter must read
 * target + reversal_offset for the same focus. */
int FM_FocusPreset_aim(int target)
{
    if (READ(focus_state.direction) != 1)
        target += READ(snap_reversal_offset);
    return target;
}

/* Every snap move ends inside the configured window and the stock S1 focus
 * clamp captured on the X70 (lower..upper = -256..1146; the stock AF search
 * clamps its own targets to the same limits, see af/limits.c). The stock MF drive
 * applies the lens INF/MOD limits downstream, but that a single large RTMF
 * amount is clamped there is unverified, so a snap never aims beyond them.
 * A target beyond a limit moves to the limit, as a stock ring turn stops. */
#define SNAP_STOCK_LOWER_PULSES (-256)
#define SNAP_STOCK_UPPER_PULSES 1146
int snap_bound_position(int position)
{
    int low = READ(snap_min_position), high = READ(snap_max_position);

    if (low < SNAP_STOCK_LOWER_PULSES)
        low = SNAP_STOCK_LOWER_PULSES;
    if (high > SNAP_STOCK_UPPER_PULSES)
        high = SNAP_STOCK_UPPER_PULSES;
    if (position < low)
        return low;
    return position > high ? high : position;
}

/* Move by pulses through the stock ring path of this C_REC state (patch
 * .Lmove). Returns 1 and the handler result in *result when moved, 0 when
 * the stock permission refused. */
int FM_FocusPreset_move(int start, int destination, unsigned int state, int *result)
{
    int pulses;
    (void)state;
    if (!result || start <= -32768 || start > 32767 ||
        destination <= -32768 || destination > 32767 || FM_FocusPreset_position() != start)
        return 0;
    pulses = destination - start;
    if (pulses < -32768 || pulses > 32767) return 0;
    if (ui_update_record_release_eligibility(0) == 0 || FM_FocusPreset_position() != start) return 0;
    ui_frame_set_field_f758((unsigned short)pulses);
    ui_request_execution5f_with_policy_event_class(2);
    *result = ui_record_control_dispatch_candidate();
    return 1;
}

int FM_FocusPreset_recIdle(void)
{
    unsigned int state = FM_FocusPreset_recState();
    return FM_FocusPreset_uiMode() == 3 && !READ(menu_cursor.active_1368) && (state == 4 || state == 5);
}

int FM_FocusPreset_focusLocked(void)
{
    return FM_FocusPreset_uiMode() == 3 && FM_FocusPreset_recState() == 7;
}

/* Instant AF through AF-L's own handlers, independent of the button that
 * carries this action (the AE/AF-L handlers also inspect that key's
 * assignment). Each C_REC state takes the handler the stock C_REC table
 * (ui_machine_transitions[70]) gives AF-L press 0x47 / release 0x48 there:
 * press 4 -> 268, 5 -> 269, 7 (focus locked) -> 270; release 4 -> 271,
 * 5 -> 270, 6 (focusing) -> 272, 7 -> 270. No transition handler follows. */
int FM_FocusPreset_instantAf(int release, unsigned int key)
{
    (void)key;
    switch (FM_FocusPreset_recState()) {
    case 4:
        if (release) ui_machine_70_action_271();
        else ui_machine_70_action_268();
        break;
    case 5:
        if (release) ui_machine_70_action_270();
        else ui_u_route_record_focus_setting_state();
        break;
    case 6:
        if (!release) return 0;
        ui_machine_70_action_272();
        break;
    case 7:
        ui_machine_70_action_270();
        break;
    default:
        return 0;
    }
    ui_record_control_dispatch_candidate();
    return 1;
}

int FM_FocusPreset_position(void) { return (short)record_mode_read_position(); }
unsigned int FM_FocusPreset_measuredDirection(void) { return FM_FocusPreset_direction(); }
int FM_FocusPreset_positionMatches(int position) { return FM_FocusPreset_position() == position; }
int FM_FocusPreset_rawPosition(void) { return READ(focus_state.position); }
unsigned int FM_FocusPreset_direction(void) { return READ(focus_state.direction); }
int FM_FocusPreset_moving(void) { return READ(focus_state.motion) != 0; }

unsigned int FM_FocusPreset_context(void) { return 1; } /* permanently attached fixed lens */
unsigned int FM_FocusPreset_pressContext(void) { return FM_FocusPreset_context(); }

int FM_FocusPreset_savedTarget(int position, unsigned int direction, int *target)
{
    long long saved = position;
    if (!target) return 0;
    if (direction != 1) saved -= READ(snap_reversal_offset);
    /* This was the shared engine's pulse clamp. It belongs here because
     * other bodies store their target in a different representation. */
    if (saved < READ(snap_min_position)) saved = READ(snap_min_position);
    if (saved > READ(snap_max_position)) saved = READ(snap_max_position);
    *target = (int)saved;
    return 1;
}

void FM_FocusPreset_consumeInput(void)
{
    frame_policy.current_setting = 0;
    frame_policy.field_0004 = 0;
    frame_policy.sub_8 = 0;
}

void FM_FocusPreset_redraw(void) { playback_post_event_41e9(SNAP_REDRAW); }

void FM_FocusPreset_text(char *text, int column, int row, int clear)
{
    if (x70_osd_code_loaded(overlay_set_aux_text))
        overlay_set_aux_text(text, column, row, clear ? 0xff : 0, clear ? 0xff : 8);
}
