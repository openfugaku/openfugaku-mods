/* XPP and XP4 CLARITY pass. XP4 uses the stock heap for per-shot workspace;
 * XPP reserves the shared effect arena while CLARITY is enabled. */
#if defined(__arm__) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif
#include "../include/fm_still_clarity.h"
#include "../../../include/fm_mod_declarations.h"
#include "xpp_clarity.h"
#include "xpp_still.h"
#include "xpp_still_binding.h"

#if defined(XPP_TARGET) && !defined(XP4_TARGET)
#include "xpp_shuffle.h"
#endif

#if defined(XPP_STILL_RAW_CONVERSION) && defined(XPP_MAKERNOTE_NATIVE_ABI)
#include "xpp_still_request.h"
#include "xpp_still_conversion.h"
#include "x70_makernote.h"
#endif


volatile unsigned int clarity_shots, clarity_last_status, clarity_last_value;
volatile unsigned int clarity_last_shift, clarity_alloc_failed;

enum { SHOT, ANALYSIS, ANALYSIS_ROWS = 16 };

typedef struct {
    int value;
    unsigned int rows;
    bool began, failed;
} ClarityRun;

static FM_StillClarityValue value_for_origin;

#if defined(XPP_TARGET) && !defined(XP4_TARGET) && \
    !(defined(XPP_STILL_RAW_CONVERSION) && defined(XPP_MAKERNOTE_NATIVE_ABI))
int FM_ClarityCaptureValue(FM_StillOrigin origin, int current, int raw)
{
    (void)origin;
    (void)raw;
    return xpp_shuffle_active() ? xpp_effects_shuffle.clarity : current;
}
#endif

#if defined(XPP_STILL_RAW_CONVERSION) && defined(XPP_MAKERNOTE_NATIVE_ABI)
X70_SHARED volatile int clarity_raw;

static int clarity_tag_value(const void *source)
{
    unsigned int values;
    if (!FM_Xt20Raw_captureMaker(source, &values))
        return -1;
    unsigned int value = FM_Xt20Raw_field(values, FM_RAW_CLARITY);
    return value == 5u ? -1 : (int)value;
}

static struct x70_makernote_tag clarity_maker_tag = {
    .tag = 0x1f03,
    .type = X70_MAKERNOTE_SHORT,
    .capture_value = clarity_tag_value,
};

int FM_ClarityNativeValue(int current, int raw)
{
    (void)raw;
    return current;
}

int FM_ClarityCaptureValue(FM_StillOrigin origin, int current, int raw)
{
    unsigned int values;
    (void)raw;
    if (origin == FM_STILL_RAW_CONVERSION)
        return (int)FM_XppStill_conversionValue(FM_RAW_CLARITY) - 5;
    if (!xpp_shuffle_enabled() &&
        FM_Xt20Raw_captureRequest(FM_XppStill_recRequest(), &values))
        return (int)FM_Xt20Raw_field(values, FM_RAW_CLARITY) - 5;
    return xpp_shuffle_active() ? xpp_effects_shuffle.clarity : current;
}

unsigned int FM_Xt20Clarity_capture(void)
{
    if (!value_for_origin || xpp_shuffle_enabled())
        return 5u;
    return (unsigned int)(FM_ClarityCaptureValue(FM_STILL_CAPTURE,
                                                 value_for_origin(FM_STILL_CAPTURE), 0) + 5);
}

int FM_ClarityRawCurrent(void)
{
    return (int)FM_Xt20Raw_current(FM_RAW_CLARITY) - 5;
}

void FM_ClarityRawApply(int value, int persist)
{
    (void)persist;
    FM_Xt20Raw_apply(FM_RAW_CLARITY, (unsigned int)(value + 5));
}

static void register_maker_note(uint32_t owner)
{
    clarity_maker_tag.feature = owner;
    (void)x70_makernote_add_feature(&clarity_maker_tag, owner);
}
#endif

static int strength(const FM_StillShot *shot)
{
    return shot->settings ? *(const int *)shot->settings : 0;
}

static bool active(void *self, const FM_StillShot *shot)
{
    (void)self;
    int value = strength(shot);
    return shot->drive == FM_STILL_SINGLE && value &&
           value >= X70_CLARITY_MIN && value <= X70_CLARITY_MAX;
}

static bool prepare(void *self, const FM_StillShot *shot, const FM_StillDescription *description,
                    void *state, size_t *scratch_bytes)
{
    (void)self;
    (void)description;
    (void)scratch_bytes;
    ClarityRun *run = state;
    run->value = strength(shot);
    return true;
}

/* Ascending 16-row steps from row 0, the frontier XPP and XP4 have always used. */
static void observe(void *self, void *state, const FM_StillReadView *view, uint32_t height,
                    FM_StillScratch scratch)
{
    (void)self;
    ClarityRun *run = state;
    struct x70_clarity_shot *shot = scratch.slots[SHOT];
    if (!run->began) {
        run->began = true;
        ++clarity_shots;
        clarity_last_value = (unsigned int)run->value;
        run->failed = xpp_clarity_analyze_begin(view->pixels, view->rect.width, height,
                                                (unsigned int)view->stride, shot) != 0;
        if (!run->failed)
            clarity_last_shift = shot->shift;
    }
    while (!run->failed && run->rows < view->rect.height) {
        unsigned int end = height - run->rows < ANALYSIS_ROWS ? height : run->rows + ANALYSIS_ROWS;
        if (end > view->rect.height)
            break;
        xpp_clarity_analyze_rows(view->pixels, (unsigned int)view->stride, run->rows, end, shot,
                                 scratch.slots[ANALYSIS]);
        run->rows = end;
    }
}

static FM_StillSettle settle(void *self, void *state, const FM_StillReadView *view,
                             FM_StillScratch scratch)
{
    (void)self;
    ClarityRun *run = state;
    struct x70_clarity_shot *shot = scratch.slots[SHOT];
    if (run->failed) {
        clarity_last_status = 5;
        return FM_STILL_SKIP;
    }
    x70_clarity_base(view->pixels, (unsigned int)view->stride, shot, scratch.slots[ANALYSIS]);
    (void)x70_clarity_prepare(run->value, shot);
    return FM_STILL_APPLY;
}

static void rows(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self;
    (void)state;
    x70_clarity_rows(scratch.slots[SHOT], view->pixels, view->rect.height,
                     (unsigned int)view->stride, view->rect.y);
}

static void cleanup(void *self, void *state, FM_StillOutcome outcome)
{
    (void)self;
    const ClarityRun *run = state;
    if (outcome == FM_STILL_COMPLETED)
        clarity_last_status = 0;
    else if (outcome == FM_STILL_DECLINED && !run->began) {
        ++clarity_alloc_failed;
        clarity_last_status = 7;
    }
}

static const FM_StillScratchSpec scratch[] = {
    [SHOT] = {sizeof(struct x70_clarity_shot), 64, {FM_STILL_SETTLE, 0}, {FM_STILL_CHANGE, 0}, false},
    [ANALYSIS] = {sizeof(struct x70_clarity_scratch), 64, {FM_STILL_SETTLE, 0}, {FM_STILL_SETTLE, 0}, false},
};

static const FM_StillStage stages[] = {
    {.kind = FM_STILL_ROW_LOCAL, .run.rows = rows},
};

const FM_StillPass FM_StillClarityPass = {
    .state_bytes = sizeof(ClarityRun), .state_alignment = __alignof__(ClarityRun),
    .scratch = scratch, .scratch_count = sizeof(scratch) / sizeof(scratch[0]),
    .stages = stages, .stage_count = sizeof(stages) / sizeof(stages[0]),
    .active = active, .prepare = prepare, .observe = observe, .settle = settle, .cleanup = cleanup,
};

const void *FM_StillClarityLatch(const FM_StillShot *shot)
{
    static int value;
    value = value_for_origin ? value_for_origin(shot->origin) : 0;
    return value ? &value : NULL;
}

/* The settings travel with the conversion's own record (FM_RAW_CLARITY). */
const void *FM_StillClaritySubmitted(void)
{
    return NULL;
}

int FM_StillClarityWanted(void)
{
    return value_for_origin &&
           (value_for_origin(FM_STILL_CAPTURE) || value_for_origin(FM_STILL_RAW_CONVERSION));
}

void FM_StillClarityUse(uint32_t owner, FM_StillClarityValue value)
{
    (void)owner;
    value_for_origin = value;
#if defined(XPP_STILL_RAW_CONVERSION) && defined(XPP_MAKERNOTE_NATIVE_ABI)
    register_maker_note(owner);
#endif
}

void FM_StillClarityChanged(void)
{
#if defined(XPP_TARGET) && XPP_TARGET
    xpp_still_arena_changed();
#endif
}
