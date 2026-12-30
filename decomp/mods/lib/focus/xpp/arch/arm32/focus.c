/* X-Processor Pro focus backend (xt20-211), the counterpart of the EXR II
 * backend in ../../exr2. Evidence is in the xt20-211 ledger rows named
 * below and in snap-focus/xpp/readback.md (its stock-primitive harness
 * executes ui_set_mf_move_pulses, the permission routine and the relative
 * packet constructor; no lens movement is claimed there).
 *
 * Position is the lens service's cached signed position
 * (lens_cached_focus_position, cache +0x9a). That getter has no validity
 * or motion gate: callers that need freshness must also check
 * FM_Focus_isMoving, as snap-focus's accepted-reply readback does.
 *
 * A relative move follows the stock MF-ring caller (evidence: the
 * ui_set_mf_move_pulses target entry): set the signed move amount, ask
 * ui_update_record_release_eligibility(0), then
 * ui_request_record_focus_execution(2) and the record dispatcher
 * ui_record_control_dispatch_candidate. The amount setter
 * ui_set_mf_move_pulses stores the halfword at ui_info+0x9756.
 * The permission routine clears the amount when it refuses (non-MF), so
 * the amount is set before it, as in the stock caller.
 *
 * Infinity is the distance table's infinity scalar (65535) put through
 * lens_table_value_to_position in the canonical frame snap-focus uses
 * (profile 0, iris 0, context 25, direction 1). The table's positions
 * descend toward that scalar (snap-focus/xpp/distance.c table_ready), so
 * on XF lenses the cached position falls toward infinity. This is an
 * estimate in the cached frame, not a measured infinity stop: the
 * direction correction for the live frame is not applied. */
#include "x70mod.h"
#include "../../../include/fm_focus.h"

/* INPUTeFocusMode byte: 0 is manual focus (ledger input_focus_mode). */
extern volatile unsigned char input_focus_mode;
extern int lens_cached_focus_position(void);
extern unsigned int lens_focus_status(void);
extern unsigned int cfgstore_get8_wrapper(unsigned int key);
extern int lens_table_value_to_position(unsigned int value, int profile, int iris,
    unsigned int context, unsigned int direction, unsigned int option);
extern void ui_set_mf_move_pulses(int amount);
extern int ui_update_record_release_eligibility(int policy);
extern void ui_request_record_focus_execution(unsigned int policy);
extern int ui_record_control_dispatch_candidate(void);

/* osd_record_state points at a record whose +0x1da halfword is the
 * displayed F-number x100 (lib/hyperfocal/xpp/optics.c, from snap-focus's
 * hyperfocal-path.md). */
struct aperture_display {
    unsigned char reserved_000[0x1da];
    volatile unsigned short f_number;
};
extern volatile struct aperture_display *volatile osd_record_state;
extern volatile unsigned short lens_focal_length_raw;    /* 0.1 mm */

bool FM_Focus_isManual(void) { return input_focus_mode == 0; }

bool FM_Focus_position(int16_t *position) { return FM_Focus_reading(lens_cached_focus_position(), position); }

/* Far toward-infinity sentinel for when the lens gives no distance table
 * (configuration byte 0x1a0009 == 1, snap-focus's table_ready test) or the
 * lookup refuses: callers only need the direction and that the travel
 * left is large, and they stop on the lens not moving. */
#define INFINITY_FALLBACK (-30000)

int16_t FM_Focus_infinity(void)
{
    int position;
    if (cfgstore_get8_wrapper(0x1a0009) == 1) return INFINITY_FALLBACK;
    position = lens_table_value_to_position(65535u, 0, 0, 25, 1, 0);
    /* -1 is the lookup's refusal value with no lens/table (measured on
     * the graph board: synthetic lens, position cache 0). A real
     * infinity position of exactly -1 falls back to the sentinel, which
     * only overestimates the travel left; the series still stops on the
     * lens not moving or on FRAMES. */
    return position <= -32768 || position > 32767 || position == -1 ?
        INFINITY_FALLBACK : (int16_t)position;
}

void FM_Focus_startMove(int16_t change)
{
    ui_set_mf_move_pulses(change);
    if (!ui_update_record_release_eligibility(0)) return;
    ui_request_record_focus_execution(2);
    (void)ui_record_control_dispatch_candidate();
}

bool FM_Focus_isMoving(void) { return lens_focus_status() != 0; }

/* The stock MF path clears the request amount once it is used; a refused
 * move is cleared by the permission routine itself. */
void FM_Focus_endMove(void) { ui_set_mf_move_pulses(0); }

unsigned int FM_Focus_fNumber(void)
{
    volatile struct aperture_display *record = osd_record_state;
    return record ? record->f_number : 0;
}

/* The lens moves by f^2 / (u - f) from infinity for a subject at u, and the
 * depth of focus is 2 N c whatever the distance. So the depth of field in
 * focus units is twice the move from infinity to the hyperfocal distance
 * f^2 / (N c), scaled from the lens's own table at 2 m, where every table has
 * room. c is 5 um, stock's PIXEL BASIS depth-of-field scale, as stacked frames
 * are judged at full size. */
int FM_Focus_depthOfField(void)
{
    enum { TABLE_MM = 2000 };
    unsigned int focal = lens_focal_length_raw, n = FM_Focus_fNumber(), hyperfocal;
    int near, infinity;
    if (!focal || focal == 0xffff || !n || n == 0xffff || cfgstore_get8_wrapper(0x1a0009) == 1) return 0;
    near = lens_table_value_to_position(TABLE_MM, 0, 0, 25, 1, 0);
    infinity = lens_table_value_to_position(65535u, 0, 0, 25, 1, 0);
    if (near <= -32768 || near > 32767 || infinity <= -32768 || infinity > 32767 || near <= infinity) return 0;
    hyperfocal = focal * focal / n * 200;       /* mm, from tenths of a mm and 100 N */
    return hyperfocal ? (int)(2u * TABLE_MM * (unsigned int)(near - infinity) / hyperfocal) : 0;
}

/* Ring-turn notification (FM_Focus_turned) has no XPP hook yet: stock
 * posts nothing to its UI while the ring turns, and the record-task
 * store hook the EXR II backend uses has no located XPP counterpart. */
