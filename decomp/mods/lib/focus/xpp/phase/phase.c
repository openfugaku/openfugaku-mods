/* Stock's light gate, lens gate, aperture limit and phase loop read their
 * limits from the configuration store, one key per AF class. Those calls ask
 * the feature about the value stock read. The zone step turns the points of a request
 * into one position, which it stores over the first record: the points are
 * read before it runs, and the feature's answer is stored after. */
/* Runs in stock's own tasks, inside a hook: no VFP or NEON. */
#if defined(A7_CARD_TARGET) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#pragma GCC optimize("no-tree-loop-distribute-patterns")
#endif
#include "x70mod.h"
#include "../../include/fm_focus_phase_limits.h"

enum {
    CONTINUOUS_POINTS = 4,                      /* request type */
    MAX_POINTS = 50, RECORDS = 0xc, RECORD = 0x7c,
    RECORD_STATUS = 4, RECORD_POSITION = 0x14,  /* status 0 and 1: a good result */
    REQUEST_TYPE = 0, REQUEST_POINTS = 1,
    OWNER_AREAS = -10,                          /* the request lies 12 bytes into its owner; byte 2: areas */
    CLASS_SINGLE_CONTINUOUS = 1,
    COPY_CLASS = 0, COPY_LENS_POSITION = 0xc, COPY_LENS = 0x14,
    CONTROL_TYPE = 0x74, TYPE_SINGLE = 0,       /* 0 single AF, 2 movie, 6 half press in continuous AF */
};

extern unsigned int cfgstore_get8_wrapper(unsigned int key);
extern int af_config_signed_byte(unsigned int key);
extern int af_defocus_to_position(int position, unsigned int lens, int amount);
extern void af_zone_result(void *const *arguments);
extern const volatile unsigned char af_request[];
extern const volatile unsigned char af_phase_control[];

extern const char af_light_single_call[], af_light_zone_call[], af_light_half_call[], af_zone_result_call[];
extern const char af_reading_limit_call[], af_last_window_call[], af_last_window_other_call[];
extern const char af_lens_limit_c7_call[], af_lens_limit_c9_call[], af_lens_limit_cb_call[], af_lens_limit_cd_call[],
    af_lens_limit_cf_call[], af_lens_limit_d1_call[], af_lens_limit_d3_call[];
extern const char af_stop_limit_c7_call[], af_stop_limit_c9_call[], af_stop_limit_cb_call[], af_stop_limit_cd_call[],
    af_stop_limit_cf_call[], af_stop_limit_d1_call[], af_stop_limit_d3_call[];

static const struct FM_FocusPhase *volatile current;

void FM_Focus_setPhase(const struct FM_FocusPhase *phase)
{
    current = phase;
}

int FM_Focus_phaseDefocus(int amount)
{
    return (short)af_defocus_to_position(*(const volatile short *)(af_request + COPY_LENS_POSITION),
                                         af_request[COPY_LENS], amount);
}

static int limited(enum FM_FocusPhaseLimit limit, int stock)
{
    const struct FM_FocusPhase *phase = current;
    return phase && phase->limit ? phase->limit(limit, stock) : stock;
}

__attribute__((used)) static unsigned int aperture(unsigned int key)
{
    return (unsigned int)limited(FM_FOCUS_PHASE_APERTURE, (int)cfgstore_get8_wrapper(key));
}

__attribute__((used)) static int light(unsigned int key)
{
    return limited(FM_FOCUS_PHASE_CONTINUOUS_LIGHT, af_config_signed_byte(key));
}

__attribute__((used)) static int halfPressLight(unsigned int key)
{
    return limited(FM_FOCUS_PHASE_HALF_PRESS_LIGHT, af_config_signed_byte(key));
}

__attribute__((used)) static unsigned int readings(unsigned int key)
{
    return (unsigned int)limited(FM_FOCUS_PHASE_READINGS, (int)cfgstore_get8_wrapper(key));
}

/* Movies share these keys with single AF. */
__attribute__((used)) static unsigned int lastWindow(unsigned int key)
{
    const unsigned int stock = cfgstore_get8_wrapper(key);
    if (af_phase_control[CONTROL_TYPE] != TYPE_SINGLE) return stock;
    return (unsigned int)limited(FM_FOCUS_PHASE_LAST_WINDOW, (int)stock);
}

static void store(unsigned char *results, int position)
{
    *(unsigned int *)results = 0;
    *(short *)(results + 4) = (short)position;
    *(unsigned int *)(results + RECORDS + RECORD_STATUS) = 0;
    *(short *)(results + RECORDS + RECORD_POSITION) = (short)position;
}

/* arguments[0]: the request; arguments[1]: its results. */
__attribute__((used)) static void zoneResult(void *const *arguments)
{
    const struct FM_FocusPhase *phase = current;
    const unsigned char *request = arguments[0];
    unsigned char *results = arguments[1];
    const int points = request[REQUEST_POINTS];
    short positions[MAX_POINTS];
    int count = 0, i, position;
    if (phase && phase->choose && request[REQUEST_TYPE] == CONTINUOUS_POINTS && points <= MAX_POINTS)
        for (i = 0; i < points; ++i) {
            const unsigned char *record = results + RECORDS + i * RECORD;
            if (*(const unsigned int *)(record + RECORD_STATUS) < 2)
                positions[count++] = *(const short *)(record + RECORD_POSITION);
        }
    af_zone_result(arguments);
    if (count && phase->choose(&(struct FM_FocusPhasePoints){
                                   positions, count, points,
                                   af_request[COPY_CLASS] == CLASS_SINGLE_CONTINUOUS && request[OWNER_AREAS] == 1},
                               &position))
        store(results, position);
}

/* Some of these stock callers leave the stack four bytes off. */
FM_ALIGNED_CALLBACK(FM_FocusPhaseXpp_aperture, aperture)
FM_ALIGNED_CALLBACK(FM_FocusPhaseXpp_light, light)
FM_ALIGNED_CALLBACK(FM_FocusPhaseXpp_halfPressLight, halfPressLight)
FM_ALIGNED_CALLBACK(FM_FocusPhaseXpp_readings, readings)
FM_ALIGNED_CALLBACK(FM_FocusPhaseXpp_lastWindow, lastWindow)
FM_ALIGNED_CALLBACK(FM_FocusPhaseXpp_zoneResult, zoneResult)

FM_HOOK_BL(af_light_single_call, FM_FocusPhaseXpp_light);
FM_HOOK_BL(af_light_zone_call, FM_FocusPhaseXpp_light);
FM_HOOK_BL(af_light_half_call, FM_FocusPhaseXpp_halfPressLight);
FM_HOOK_BL(af_reading_limit_call, FM_FocusPhaseXpp_readings);
FM_HOOK_BL(af_last_window_call, FM_FocusPhaseXpp_lastWindow);
FM_HOOK_BL(af_last_window_other_call, FM_FocusPhaseXpp_lastWindow);
FM_HOOK_BL(af_lens_limit_c7_call, FM_FocusPhaseXpp_aperture);
FM_HOOK_BL(af_lens_limit_c9_call, FM_FocusPhaseXpp_aperture);
FM_HOOK_BL(af_lens_limit_cb_call, FM_FocusPhaseXpp_aperture);
FM_HOOK_BL(af_lens_limit_cd_call, FM_FocusPhaseXpp_aperture);
FM_HOOK_BL(af_lens_limit_cf_call, FM_FocusPhaseXpp_aperture);
FM_HOOK_BL(af_lens_limit_d1_call, FM_FocusPhaseXpp_aperture);
FM_HOOK_BL(af_lens_limit_d3_call, FM_FocusPhaseXpp_aperture);
FM_HOOK_BL(af_stop_limit_c7_call, FM_FocusPhaseXpp_aperture);
FM_HOOK_BL(af_stop_limit_c9_call, FM_FocusPhaseXpp_aperture);
FM_HOOK_BL(af_stop_limit_cb_call, FM_FocusPhaseXpp_aperture);
FM_HOOK_BL(af_stop_limit_cd_call, FM_FocusPhaseXpp_aperture);
FM_HOOK_BL(af_stop_limit_cf_call, FM_FocusPhaseXpp_aperture);
FM_HOOK_BL(af_stop_limit_d1_call, FM_FocusPhaseXpp_aperture);
FM_HOOK_BL(af_stop_limit_d3_call, FM_FocusPhaseXpp_aperture);
FM_HOOK_BL(af_zone_result_call, FM_FocusPhaseXpp_zoneResult);
