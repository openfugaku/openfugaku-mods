/* X-E2 4.11 / X-T1 5.52 helper adaptation, isolated to initial S1 recovery.
 * Sources and exact instruction identities: af-firmware-survey/xt1-pdaf.md.
 * Stock group math owns conversion/calibration; donor validity never becomes
 * an AF lock. Normal and subsequent measurements keep the stock helper ABI.
 */
#include "api.h"
#include "x70mod.h"
#include "x70_af_stock.h"
#include "phase.h"
#include "fm_event.h"
#include "../../include/fm_focus_phase.h"
#include "af_math.h"
#include <string.h>

/* Verified symbol bindings; private-area types are not exported by api.h. */
extern void *af_donor_active_group __asm__("paf_active_group");
extern int af_donor_stock_group(const struct af_pd_correlation *, unsigned int)
    __asm__("paf_correlate_group");
extern void af_donor_stock_minimum(const unsigned int *, int, int, void *)
    __asm__("paf_interpolate_curve_minimum");
extern int af_donor_stock_quality(const void *, int *, const unsigned int *,
                                 const unsigned int *, int, int, void *)
    __asm__("paf_validate_line_quality");

/* Group input/strides: PafCorrelationWork and operation_engine_buffers.
 * Byte arrays are word-aligned and preserve exact existing stock storage. */
static X70_SHARED struct {
    unsigned int eligible, bank, origin, direction;
    const unsigned char *areas;
    int category, mode;
    unsigned int area_count;
    unsigned int captured, running;
    struct {
        unsigned int parameters[0x1d4 / 4], completion[10];
        unsigned int group[PD_GROUP_BYTES / 4];
        unsigned short position, padding;
    } inputs[2];
} donor;
static void *starting;
static const struct af_pd_correlation *reading;

static unsigned int donor_physical(const void *pointer)
{
    return (unsigned int)pointer & ~0x40000000U;
}

void FM_FocusExr2_keepBegin(void *buffers)
{
    donor.eligible = 0;
    donor.captured = 0;
    starting = buffers;
}

void FM_FocusExr2_keepReading(const struct af_pd_correlation *request)
{
    reading = request;
}

int FM_FocusPhase_keep(void)
{
    if (!af_pd_request.areas || !s54_s1_hybrid_state.paf_work ||
        donor_physical(starting) != donor_physical(s54_s1_hybrid_state.paf_work) + 0x60)
        return 0;
    donor.bank = donor_physical(starting);
    donor.areas = af_pd_request.areas;
    donor.category = *(const int *)donor.areas;
    donor.mode = *(const int *)(donor.areas + 4);
    donor.area_count = donor.areas[8];
    donor.origin = s54_s1_hybrid_state.measurement_command_target_pulses;
    donor.direction = s54_s1_hybrid_state.measurement_command_direction;
    donor.eligible = 1;
    return 1;
}

unsigned int FM_FocusPhase_keepGroup(void)
{
    const struct af_pd_correlation *request = reading;
    unsigned int group, pass, line;
    unsigned char *destination;
    if (!donor.eligible || s54_s1_hybrid_state.pdaf_sample_count != 0 || !request ||
        !request->area || !request->completion || request->completion[3] != 41 ||
        request->completion[0] == 0 || request->completion[2] == 0 ||
        request->completion[0] > 0x7fffffffU / request->completion[2])
        return 0;
    for (group = 0; group < 2; ++group)
        if (donor_physical(request->group) == donor.bank + 0x2310 + group * 0xc00) break;
    if (group == 2 || donor.captured & (1U << group)) return 0;
    memcpy(donor.inputs[group].parameters, request->area, sizeof donor.inputs[group].parameters);
    memcpy(donor.inputs[group].completion, request->completion, sizeof donor.inputs[group].completion);
    donor.inputs[group].position = request->position;
    destination = (unsigned char *)donor.inputs[group].group;
    memset(destination, 0, sizeof donor.inputs[group].group);
    /* Output minima/flags must start clean, just as a fresh stock group.
     * Copy only actual first-frame hardware costs and its eight metrics. */
    for (pass = 0; pass < 2; ++pass)
        for (line = 0; line < 4; ++line)
            memcpy(destination + 0x24 + pass * 0x3e8 + line * 200,
                   request->group + 0x24 + pass * 0x3e8 + line * 200, 41 * 4);
    for (line = 0; line < 4; ++line)
        memcpy(destination + 0x860 + line * 0x94,
               request->group + 0x860 + line * 0x94, 32);
    __sync_synchronize();
    donor.captured |= 1U << group;
    return donor.captured;
}

static int donor_output(const void *output, unsigned int size)
{
    unsigned int address = donor_physical(output);
    unsigned int base = donor_physical(donor.inputs[donor.running - 1].group);
    return address >= base + 0x860 && address + size <= base + 0xb54;
}

/* The X-E2 4.11 / X-T1 5.52 tuning bytes, read from this body's
 * configuration bank in struct af_math_pd_tuning's order. e838 is not read:
 * the declared donor value 20 replaces it. */
int configuration_read_byte(unsigned int key);
static const unsigned short donor_tuning_keys[] = {
    0xe0ad, 0xe0ae, 0xe827, 0xe828, 0xe829, 0xe82a, 0xe82b, 0xe82c, 0xe82d,
    0xe82e, 0xe830, 0xe831, 0xe832, 0xe833, 0xe834, 0xe835, 0xe836, 0xe837
};
typedef char donor_tuning_size[sizeof donor_tuning_keys / sizeof donor_tuning_keys[0] + 1 ==
                               sizeof(struct af_math_pd_tuning) ? 1 : -1];

static void donor_tuning(struct af_math_pd_tuning *tuning)
{
    unsigned char *bytes = (unsigned char *)tuning;
    unsigned int index;
    for (index = 0; index < sizeof donor_tuning_keys / sizeof donor_tuning_keys[0]; ++index)
        bytes[index] = (unsigned char)configuration_read_byte(donor_tuning_keys[index]);
    tuning->single_valley_center_tenths = 20;
}

/* Stock's helper ABI: the hooks below and the donor math tests call these. */
void af_donor_minimum(const unsigned int *curve, unsigned int count, int prefer_central_valley, void *output)
{
    struct af_math_pd_tuning tuning;
    donor_tuning(&tuning);
    af_math_pd_minimum(curve, count, prefer_central_valley, &tuning, output);
}

int af_donor_quality(const void *parameters, int *unused_shift, const unsigned int *first,
                     const unsigned int *second, int mode, int count, void *summary)
{
    struct af_math_pd_tuning tuning;
    (void)unused_shift;
    donor_tuning(&tuning);
    return af_math_pd_quality(parameters, first, second, mode, count, &tuning, summary);
}

void af_donor_minimum_hook(const unsigned int *curve, int count, int prefer, void *output)
{
    if (donor.running && count == 41 && donor_output(output, 20))
        af_donor_minimum(curve, count, prefer, output);
    else af_donor_stock_minimum(curve, count, prefer, output);
}

int af_donor_quality_hook(const void *parameters, int *shift, const unsigned int *first,
                          const unsigned int *second, int mode, int count, void *summary)
{
    if (donor.running && count == 41 && donor_output(summary, 148))
        return af_donor_quality(parameters, shift, first, second, mode, count, summary);
    return af_donor_stock_quality(parameters, shift, first, second, mode, count, summary);
}

int FM_FocusPhase_useKept(void)
{
    if (!donor.eligible || !s54_s1_hybrid_state.paf_work ||
        (unsigned int)af_pd_request.complete != (unsigned int)&s54_capture_s1_pdaf_result ||
        donor.bank != donor_physical(af_pd_request.buffers) ||
        donor.areas != af_pd_request.areas ||
        *(const int *)donor.areas != donor.category ||
        *(const int *)(donor.areas + 4) != donor.mode ||
        donor.areas[8] != donor.area_count ||
        donor.bank != donor_physical(s54_s1_hybrid_state.paf_work) + 0x60 ||
        (int)donor.origin != s54_s1_hybrid_state.measurement_command_target_pulses ||
        donor.direction != (unsigned int)s54_s1_hybrid_state.measurement_command_direction)
        return 0;
    donor.eligible = 0; /* A captured first result is evaluated at most once. */
    return 1;
}

int FM_FocusPhase_evaluateKept(unsigned int group, struct FM_FocusPhaseGroup *result)
{
    struct af_pd_correlation request;
    void *saved_group;
    int saved_error;
    int *error_cell;
    if (!(donor.captured & (1U << group))) return 0;
    request.area = donor.inputs[group].parameters;
    request.completion = donor.inputs[group].completion;
    request.position = donor.inputs[group].position;
    request.padding = 0;
    request.group = (unsigned char *)donor.inputs[group].group;
    saved_group = af_donor_active_group;
    /* Stock sqrt calibration's exceptional path writes the first word
     * of the current reentrancy object. Restore it after private work. */
    error_cell = runtime_get_reentrancy();
    saved_error = *error_cell;
    donor.running = group + 1;
    __sync_synchronize();
    af_donor_stock_group(&request, sizeof request);
    __sync_synchronize();
    donor.running = 0;
    af_donor_active_group = saved_group;
    *error_cell = saved_error;
    FM_FocusExr2_groupResult(request.group, result);
    return 1;
}

/* Only these reviewed callers consume the donor packed count/index ABI.
 * All ordinary group calls forward to the original stock bodies. */
FM_HOOK_BL((unsigned int)&paf_correlate_group + 0x2a4, af_donor_minimum_hook);
FM_HOOK_BL((unsigned int)&paf_correlate_group + 0x2c0, af_donor_minimum_hook);
FM_HOOK_BL((unsigned int)&paf_correlate_group + 0x524, af_donor_minimum_hook);
FM_HOOK_BL((unsigned int)&paf_correlate_group + 0x53c, af_donor_minimum_hook);
FM_HOOK_BL((unsigned int)&paf_correlate_group + 0x31c, af_donor_quality_hook);
FM_HOOK_BL((unsigned int)&paf_correlate_group + 0x678, af_donor_quality_hook);
