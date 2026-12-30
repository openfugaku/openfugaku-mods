/* When single autofocus (stock's S1 state machine) ends, it loads the lens
 * drive block with the result's target, classifies the target and sends the
 * drive. The hook takes the classification call: the target is loaded and
 * nothing has used it yet.
 *
 * A contrast search without a peak publishes the same result as one with a
 * poor peak ("missed", then a target). The two differ only in the target:
 * without a peak it is the evaluator's default position.
 * The X-S10 3.11 addresses and their words: targets/xs10-311.json symbol_evidence. */
#include <stddef.h>
#include <stdint.h>

#include "../../include/fm_focus_miss.h"
#include "x70mod.h"

enum {
    RESULT_MISSED = 2,          /* 0 and 1 are focused; 5 is a phase-only miss, which ends at the start position */
    SEARCH_FROM_SUBJECT = 3,    /* the default is the distance estimated from a detected subject */
    APERTURE_AS_IS = 0x80,      /* the target is already a position for the aperture in use */
};

struct af_s1_drive {
    uint32_t item;
    uint8_t gap_4[2];
    int16_t target;             /* +6 */
    uint8_t gap_8[2];
    uint8_t aperture;           /* +0xa: the aperture the target was measured at */
};
_Static_assert(offsetof(struct af_s1_drive, target) == 6, "drive target");
_Static_assert(offsetof(struct af_s1_drive, aperture) == 0xa, "drive aperture");

struct af_s1_start {
    uint8_t gap_0[2];
    int16_t position;           /* +2 */
};

extern volatile struct af_s1_drive af_s1_focus_drive;
extern const volatile struct af_s1_start af_s1_start_record;
extern const volatile uint8_t af_contrast_search_kind;
extern const volatile int16_t af_contrast_default_position;
extern const volatile int16_t af_contrast_low_limit;
extern const volatile int16_t af_contrast_high_limit;
extern const uint32_t af_s1_classify_call;
void af_s1_classify_target(void);
unsigned int af_item_result_class(uint32_t item);

FM_EVENT_DEFINE(FM_FocusMissed);

static void missed(void)
{
    int stock = af_contrast_default_position, target = stock, frame = 0, answered = 0;

    if (af_s1_focus_drive.target == stock && af_contrast_search_kind != SEARCH_FROM_SUBJECT &&
        af_item_result_class(af_s1_focus_drive.item) == RESULT_MISSED) {
        FM_FocusMissed_emit(&(struct FM_FocusMissed){af_s1_start_record.position, &target, &frame, &answered});
        if (!answered) target = stock;
        if (target > af_contrast_high_limit) target = af_contrast_high_limit;
        if (target < af_contrast_low_limit) target = af_contrast_low_limit;
        if (target != stock) {
            af_s1_focus_drive.target = (int16_t)target;
            af_s1_focus_drive.aperture = APERTURE_AS_IS;
        }
    }
    af_s1_classify_target();
}
FM_HOOK_BL(&af_s1_classify_call, missed);
