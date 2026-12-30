/* The movie shutter. Stock finishes each automatic exposure row in
 * adjustment_apply_profile_selection_policy, which holds the shutter speed and
 * the sensor gain and trades one for the other within the row's gain limit.
 * This wraps its calls and repeats that trade toward the range asked for. */
#include "x70mod.h"
#include "fm_shutter_range.h"
#include "../include/fm_exposure.h"
#include "ui/record/ui_input_settings.h"

#define MOVIE_RECORDING 0x2c
#define RECORD_APERTURE 35
#define SETTING_MOVIE_ISO 0x1dd
#define ISO_AUTO 0
/* MOVIE ISO AUTO's gain limit in every recording measured; live view has no
 * movie row to read it from. */
#define MOVIE_GAIN_LIMIT 300
/* Live view's light value (Tv - gain - corrections + Av), plus this, is the
 * one a recording settles on: within 0.16 EV at all five frame rates in the
 * emulator and on an X-E2S. */
#define LIVE_TO_MOVIE 91

struct ProfileKeyPair { unsigned int first, second; };
extern void adjustment_copy_auxiliary_profile_keys(struct ProfileKeyPair *keys, int profile, int selector);
extern unsigned int configuration_read_byte_wrapper(unsigned int key);
extern int ui_setting_get_current_profile_value_forward(int setting, int profile);
extern void s54_initialize_continuous_exposure_info(void), s54_initialize_auxiliary_exposure_info(void),
    s54_initialize_fixed_exposure_info(void), s54_refresh_auxiliary_exposure_records(void),
    adjustment_dispatch_output_banks(void), s54_apply_display_selection_record_updates(void),
    s54_publish_selection_exposure(void);
extern void profile_set_shared_signed_word2a0(int handle, int value);
/* The f number stock shows, x 100; 0 without a lens that reports one. */
extern struct { unsigned char before[0x136]; unsigned short f_number; } *ov48u_record_state;

/* tv and gain are 100 x log2 of 1/seconds and of the sensor gain. The X-E2S
 * routine (0x12d732c) has 22 arguments: the X70's without offset and
 * reference, and with remaining by value. */
extern int adjustment_apply_profile_selection_policy(int profile, unsigned int item, int level, unsigned int upper,
    short *tv, short *gain, int remaining, int compensation, unsigned int kind, int option, int force_policy,
    int forced, int mode, int final_selector, int override, int policy, int alternate, int initial_selector,
    int state, int tail, unsigned short *code, unsigned char *selected);

/* By ui_input_settings.movie_fps_word. */
static const unsigned char frame_rates[] = {0, 24, 25, 30, 50, 60};

FM_EVENT_DEFINE(FM_MovieShutterQuery);
FM_EVENT_DEFINE(FM_MovieShutterMissed);

/* The gain the solver's last hold in a recording could not give; 0 outside
 * one. Core 1 stores it (solver_shutter), CPU0 clears and reads it: uncached,
 * and each store is one whole word. */
X70_SHARED static volatile int frame_unmet;

bool FM_Exposure_movieSensitivityFixed(void)
{
    return ui_setting_get_current_profile_value_forward(SETTING_MOVIE_ISO, 0) != ISO_AUTO;
}

static int frame_rate(void)
{
    unsigned int fps = ui_input_settings.movie_fps_word;
    return fps < sizeof frame_rates ? frame_rates[fps] : 0;
}

/* The range every subscriber together holds. */
static void combined(int rate, struct FM_ShutterRange *range)
{
    const struct FM_MovieShutterQuery query = {rate, range};
    FM_MovieShutterQuery_emit(&query);
}

#define POLICY_PARAMETERS int profile, unsigned int item, int level, unsigned int upper, \
    short *tv, short *gain, int remaining, int compensation, unsigned int kind, int option, int force_policy, \
    int forced, int mode, int final_selector, int override, int policy, int alternate, int initial_selector, \
    int state, int tail, unsigned short *code, unsigned char *selected
#define POLICY_ARGUMENTS profile, item, level, upper, tv, gain, remaining, compensation, kind, option, \
    force_policy, forced, mode, final_selector, override, policy, alternate, initial_selector, state, tail, code, \
    selected

/* Stock's choice, then the hold. *unmet is the gain the hold could not give;
 * false outside a recording with automatic sensitivity, where nothing is held. */
static inline __attribute__((always_inline)) bool decide(POLICY_PARAMETERS, int *result, int *unmet)
{
    int rate = frame_rate();
    struct FM_ShutterRange range = FM_SHUTTER_ANY;
    struct ProfileKeyPair keys;
    *result = adjustment_apply_profile_selection_policy(POLICY_ARGUMENTS);
    if (ui_input_settings.record_mode != MOVIE_RECORDING || ui_input_settings.iso != ISO_AUTO || !rate) return false;
    combined(rate, &range);
    adjustment_copy_auxiliary_profile_keys(&keys, profile, *selected);
    *unmet = FM_Exposure_holdShutter(&range, (int)configuration_read_byte_wrapper(keys.second) * 10, tv, gain);
    return true;
}

/* The solver's round, on core 1 (decomp/mods/core1-stock-sites.json; core 1
 * only in every X-E2S recording probed). It starts from stock's own choice, so
 * what its hold owes is the frame's miss, and it alone stores it. Everything
 * it reaches is integer code over stock's memory, read-only data and
 * X70_SHARED words, which the build checks from this record. */
static int solver_shutter(POLICY_PARAMETERS)
{
    int result, unmet = 0;
    decide(POLICY_ARGUMENTS, &result, &unmet);
    frame_unmet = unmet;
    return result;
}
FM_CORE1_CODE(solver_shutter);
/* It emits FM_MovieShutterQuery there. The build follows the subscriber range
 * the emitter passes, so every limit is checked as core-1 code. */
FM_CORE1_DISPATCH(FM_Event_dispatch);
FM_HOOK_CALL(adjustment_dispatch_output_banks, adjustment_apply_profile_selection_policy, 1, solver_shutter);

/* Every exposure setup and the per-frame refresh, on CPU0. Leaving one out
 * puts the stock shutter back: the auxiliary setup runs again for autofocus
 * about 0.3 s into a recording. The refresh holds rows the solver already
 * held, so its hold owes 0 while the frame misses (0 against the solver's 18
 * in a dark 60p recording, and the readout stayed white): these only clear
 * the miss when a decision runs outside a recording. */
static int movie_shutter(POLICY_PARAMETERS)
{
    int result, unmet;
    if (!decide(POLICY_ARGUMENTS, &result, &unmet)) frame_unmet = 0;
    return result;
}
FM_HOOK_CALL(s54_initialize_continuous_exposure_info, adjustment_apply_profile_selection_policy, 1, movie_shutter);
FM_HOOK_CALL(s54_initialize_auxiliary_exposure_info, adjustment_apply_profile_selection_policy, 1, movie_shutter);
FM_HOOK_CALL(s54_initialize_auxiliary_exposure_info, adjustment_apply_profile_selection_policy, 2, movie_shutter);
FM_HOOK_CALL(s54_initialize_fixed_exposure_info, adjustment_apply_profile_selection_policy, 1, movie_shutter);
FM_HOOK_CALL(s54_refresh_auxiliary_exposure_records, adjustment_apply_profile_selection_policy, 1, movie_shutter);
FM_HOOK_CALL(s54_refresh_auxiliary_exposure_records, adjustment_apply_profile_selection_policy, 2, movie_shutter);

/* In live view the miss of a recording started now, from the light; during one
 * the frame's. The solver starts from the exposure used and corrects about
 * half of the error at a gain limit (78 of 148 and 100 of 221 centi-EV), so
 * the frame's unmet gain is doubled. */
static int miss(int light, const struct FM_ShutterRange *range)
{
    int mode = ui_input_settings.record_mode;
    if (mode == MOVIE_RECORDING) return ui_input_settings.iso == ISO_AUTO ? 2 * frame_unmet : 0;
    /* In S and M live view shows the exposure set, not the scene's. In P the
     * movie chooses its own aperture. */
    if (mode != RECORD_APERTURE || FM_Exposure_movieSensitivityFixed() || !ov48u_record_state) return 0;
    /* Live view holds the lens open; the movie uses the aperture set. */
    return FM_Exposure_shutterMiss(range, MOVIE_GAIN_LIMIT,
        light + LIVE_TO_MOVIE - FM_Exposure_apertureValue(ov48u_record_state->f_number));
}

/* After each published light value. */
static void published(int handle, int light)
{
    int rate = frame_rate();
    struct FM_ShutterRange range = FM_SHUTTER_ANY;
    struct FM_MovieShutterMissed missed;
    profile_set_shared_signed_word2a0(handle, light);
    if (!rate) return;
    /* The range every limit together holds, as during a recording. */
    combined(rate, &range);
    missed.miss = miss((short)light, &range);
    FM_MovieShutterMissed_emit(&missed);
}
FM_HOOK_CALL(s54_apply_display_selection_record_updates, profile_set_shared_signed_word2a0, 1, published);
FM_HOOK_CALL(s54_publish_selection_exposure, profile_set_shared_signed_word2a0, 1, published);
