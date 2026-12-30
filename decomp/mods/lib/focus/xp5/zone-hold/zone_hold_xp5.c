/* X-Processor 5 subject hold for zone AF-C.
 *
 * For each AF record stock scores all squares anew and af_result_update hands the winner to af_result_candidate_target, which makes the
 * record's candidate distance of it. The first hook hands it the square lib/subject-hold chose instead. The second, on af_result_finalize,
 * the last step of the record, takes back stock's guess of the subject's movement when the hold saw none. The third lights the squares of
 * the subject. RAM only; no configuration is written. */
#include <stdint.h>

#include "x70mod.h"
#include "../../include/fm_focus_zone_hold.h"
#include "fm_block_write.h"
#include "fm_payload_hooks.h"
#include "subject_hold.h"
#include "zone_hold_layout.h"

#define FOCUS_MODE_AFC_ZONE 7u
#define RECORD_MODE_AFC 4u
#define LAST_MEASURED_KIND 6u
#define KIND_BETWEEN_PRESSES 1u
#define DEFAULT_SCALE 4
#define NO_MOVEMENT_GUESS 4u
#define GYRO_STILL 0x8000
#define IBIS_RUNNING 2u
#define SPREAD_PITCH (2000u | 2000u << 16) /* the squares fill the box: two half cells from one to the next */

_Static_assert(FM_AF_RECORD_AREAS == FM_SUBJECT_HOLD_SQUARES + 1u, "the squares and the whole area");
_Static_assert((uint32_t)FM_FOCUS_ZONE_HOLD_OFF == (uint32_t)FM_SUBJECT_HOLD_OFF &&
               (uint32_t)FM_FOCUS_ZONE_HOLD_STICKY == (uint32_t)FM_SUBJECT_HOLD_STICKY &&
               (uint32_t)FM_FOCUS_ZONE_HOLD_VERY_STICKY == (uint32_t)FM_SUBJECT_HOLD_VERY_STICKY, "same modes");

/* Stock: names in the firmware's ledger. */
extern const char af_result_candidate_site;
extern const char af_result_finalize_site;
extern const char af_request_area_list_site;
extern void af_result_candidate_target(struct FM_AfRecord *record, const struct FM_AfRecord *previous, uint32_t area, uint32_t phase);
extern void af_result_finalize(struct FM_AfRecord *record, const struct FM_AfRecord *previous);
extern void af_area_list_from_input_block(const void *input, struct FM_AfLitSquares *lit);
extern uint16_t af_target_to_distance_code(int16_t target, const uint8_t *record_plus_4);
extern uint32_t branch_3_paths_01403b88(void); /* not 0: the stabilizer's processor is not up */
extern volatile struct FM_AfRecordRing af_result_ring;
extern volatile struct FM_AfPhaseFrame af_phase_frame;
extern const volatile struct FM_AfAreaListEntry af_area_list[FM_AF_RECORD_AREAS];
extern const volatile uint32_t af_area_flags[FM_AF_RECORD_AREAS];
extern const volatile uint32_t focus_mode;
extern const volatile uint32_t af_lens_target_mode; /* 0 and 7: the lens goes to the frame's target, else to the record's */
extern const volatile uint16_t lens_focal_length_x100;
extern const volatile uint32_t ibis_gyro_rates[3];
extern const volatile uint32_t ibis_task_state;

/* Every mod that uses lib/focus links these hooks, so they leave stock alone until a feature starts them. */
static volatile uint32_t started, mode;
static uint32_t seen;                   /* a record that fits came by */
static struct FM_SubjectHold hold;
static struct FM_SubjectHoldFrame frame;

static int in_zone(void) { return focus_mode == FOCUS_MODE_AFC_ZONE; }

static int32_t scale_of(const struct FM_AfRecord *record)
{
    return record->step_scale >= 1u && record->step_scale <= 64u ? record->step_scale : DEFAULT_SCALE;
}

/* The turn rates, from the memory of the stabilizer's own processor. Read only, and only while its program runs. */
static int read_gyro(int32_t turn[2])
{
    static uint32_t mapped;             /* 1 yes, 2 no */
    if (!mapped)
        mapped = fm_block_writable((uintptr_t)ibis_gyro_rates, sizeof ibis_gyro_rates) &&
                 fm_block_writable((uintptr_t)&ibis_task_state, sizeof ibis_task_state) ? 1u : 2u;
    if (mapped != 1u || branch_3_paths_01403b88() || (ibis_task_state & 0xffu) != IBIS_RUNNING)
        return 0;
    for (uint32_t axis = 0; axis < 2u; ++axis)
        turn[axis] = (int32_t)(ibis_gyro_rates[axis] & 0xffffu) - GYRO_STILL;
    return 1;
}

static void read_square(uint32_t a)
{
    const volatile struct FM_AfPhaseArea *const phase = &af_phase_frame.area[a];
    const uint32_t best = phase->best_cluster;
    frame.strength[a] = best < FM_AF_SAMPLES ? phase->cluster_size[best] : 0u;
    frame.sampled[a] = phase->target;
    for (uint32_t strip = 0; strip < 8u; ++strip)
        frame.part_count[a][strip] = 0;
    for (uint32_t i = 0; i < FM_AF_SAMPLES; ++i) {
        const uint32_t strip = phase->sample[i].strip;
        const int16_t target = phase->sample[i].target;
        if (strip < 8u && target != FM_AF_SAMPLE_NONE && frame.part_count[a][strip] < 6u)
            frame.part[a][strip][frame.part_count[a][strip]++] = target;
    }
}

static void read_frame(const struct FM_AfRecord *record, uint32_t area)
{
    frame.active = (uint32_t)in_zone();
    frame.fits = record->mode == RECORD_MODE_AFC && record->source_kind <= LAST_MEASURED_KIND && record->count >= 1u &&
                 record->count <= FM_SUBJECT_HOLD_SQUARES && record->subject_kind <= 1u;
    frame.mode = mode;
    frame.time = record->time;
    frame.count = record->count;
    frame.cols = record->cols ? record->cols : 1u;
    frame.rows = record->rows;
    frame.stock = area;
    frame.focal = lens_focal_length_x100;
    frame.place = 0;
    frame.pitch[0] = frame.pitch[1] = SPREAD_PITCH;
    frame.reach = 0;
    frame.lens = record->lens;
    frame.scale = scale_of(record);
    frame.seq = record->sequence;
    frame.turn_known = frame.active && read_gyro(frame.turn);
    if (!frame.active || !frame.fits)
        return;
    for (uint32_t i = 0; i < FM_AF_RECORD_AREAS; ++i) {
        frame.order[i] = af_area_list[i].area;
        frame.usable[i] = i < FM_SUBJECT_HOLD_SQUARES && (af_area_flags[i] & FM_AF_AREA_FLAGS_MEASURED) && record->area[i].type <= 1u;
        frame.distance[i] = record->area[i].target;
    }
    for (uint32_t a = 0; a < record->count; ++a)
        read_square(a);
}

static void make_candidate(struct FM_AfRecord *record, const struct FM_AfRecord *previous, uint32_t area, uint32_t phase)
{
    struct FM_SubjectHoldChoice choice;
    read_frame(record, area);
    if (!FM_SubjectHold_choose(&hold, &frame, &choice)) {
        af_result_candidate_target(record, previous, area, phase);
        return;
    }
    seen = 1u;
    if (choice.carries && choice.square < FM_AF_RECORD_AREAS) { /* stock takes the held distance for this square's own */
        struct FM_AfRecordArea *const own = &record->area[choice.square];
        const int16_t target = own->target;
        const uint16_t code = own->code;
        own->target = (int16_t)choice.distance;
        own->code = af_target_to_distance_code((int16_t)choice.distance, &record->source_kind);
        af_result_candidate_target(record, previous, choice.square, phase);
        own->target = target;
        own->code = code;
    } else {
        af_result_candidate_target(record, previous, choice.square, phase);
    }
    if (frame.mode && frame.count > 1u)
        af_result_ring.tracking_sensitivity = 0; /* else stock waits before it takes another distance */
    const int32_t got = record->candidate;
    if (FM_SubjectHold_learn(&hold, &frame, got, record->candidate_rejected <= 1u)) {
        const uint32_t to = af_lens_target_mode;
        if ((to == 0u || to == 7u) && af_phase_frame.kind < 2u)
            af_phase_frame.target = (int16_t)got;
    }
}

static void finish_record(struct FM_AfRecord *record, const struct FM_AfRecord *previous)
{
    if (in_zone() && record->target_source >= 1u && record->target_source <= 3u && record->candidate_rejected <= 1u &&
        FM_SubjectHold_refusesGuess(&hold, mode, record->time, record->target - record->candidate, scale_of(record))) {
        record->target_source = NO_MOVEMENT_GUESS;
        record->movement = 0;
        record->movement_state = 0;
        record->target = record->candidate;
    }
    af_result_finalize(record, previous);
}

static void light_squares(const void *input, struct FM_AfLitSquares *lit)
{
    uint32_t squares[FM_SUBJECT_HOLD_LIT][2];
    af_area_list_from_input_block(input, lit);
    const uint32_t count = in_zone() && lit->count ? FM_SubjectHold_lit(&hold, mode, lit->at, squares) : 0u;
    if (!count)
        return;
    for (uint32_t i = 0; i < count; ++i) {
        lit->square[i][0] = squares[i][0];
        lit->square[i][1] = squares[i][1];
    }
    lit->at[0] = squares[0][0];
    lit->at[1] = squares[0][1];
    lit->count = (uint8_t)count;
}

/* All three calls come here and are told apart by where they return to: a payload's hooks share a veneer only if they share a function, and
 * the island has room for four. The arguments are the replaced call's own; the two calls with two arguments leave the rest unused. */
void FM_FocusZoneHoldXp5_call(void *first, void *second, uint32_t area, uint32_t phase);
__attribute__((noinline)) void FM_FocusZoneHoldXp5_call(void *first, void *second, uint32_t area, uint32_t phase)
{
    const uintptr_t site = (uintptr_t)__builtin_return_address(0) - 4u;
    if (site == (uintptr_t)&af_result_candidate_site) {
        if (started)
            make_candidate(first, second, area, phase);
        else
            af_result_candidate_target(first, second, area, phase);
    } else if (site == (uintptr_t)&af_result_finalize_site) {
        if (started)
            finish_record(first, second);
        else
            af_result_finalize(first, second);
    } else {
        if (started)
            light_squares(first, second);
        else
            af_area_list_from_input_block(first, second);
    }
}

FM_HOOK_BL((uintptr_t)&af_result_candidate_site, FM_FocusZoneHoldXp5_call);
FM_HOOK_BL((uintptr_t)&af_result_finalize_site, FM_FocusZoneHoldXp5_call);
FM_HOOK_BL((uintptr_t)&af_request_area_list_site, FM_FocusZoneHoldXp5_call);

int FM_FocusZoneHold_start(uint32_t to)
{
    if (!FM_FocusZoneHold_setMode(to))
        return -1;
    started = 1u;
    (void)FM_PayloadHooks_install(); /* fm_payload_hooks_result holds the outcome */
    return 0;
}

int FM_FocusZoneHold_setMode(uint32_t to)
{
    if (to > FM_FOCUS_ZONE_HOLD_VERY_STICKY)
        return 0;
    mode = to;
    return 1;
}

uint32_t FM_FocusZoneHold_mode(void)
{
    return mode;
}

void FM_FocusZoneHold_idle(void)
{
    int32_t turn[2];
    const uint32_t id = af_result_ring.newest_id;
    if (!started || !seen || !in_zone() || !id || !read_gyro(turn))
        return;
    if (af_result_ring.record[(id - 1u) % FM_AF_RECORD_RING].source_kind == KIND_BETWEEN_PRESSES)
        FM_SubjectHold_rest(&hold, turn);
}
