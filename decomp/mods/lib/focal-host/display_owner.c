/* The display owner: stock's output, standby and a latched failure become one
 * published owner. Taking the display back always lays out and draws afresh. */
#include "target/fm_focal_host_compile.h"
#include "include/target/fm_focal_host_provider.h"
#include "display_hold.h"
#include "fm_elapsed.h"

volatile struct FM_FocalDisplayStatus FM_FocalDisplayStatus = {.magic = FM_FOCAL_DISPLAY_STATUS_MAGIC};

enum FM_FocalDisplayOwner FM_FocalDisplay_owner(void)
{
    return (enum FM_FocalDisplayOwner)FM_FocalDisplayStatus.owner;
}

enum FM_FocalDisplayReason FM_FocalDisplay_reason(void)
{
    return (enum FM_FocalDisplayReason)FM_FocalDisplayStatus.reason;
}

uint32_t FM_FocalDisplay_generation(void) { return FM_FocalDisplayStatus.generation; }

int FM_FocalDisplay_outputDrawn(void)
{
    enum FM_FocalDisplayReason reason = FM_FOCAL_DISPLAY_REASON_NONE;
    uint32_t facts;
    return FM_FocalHostProvider_output(&reason, &facts) != FM_FOCAL_DISPLAY_STOCK;
}

static FM_FOCAL_SHARED struct FM_FocalDisplayHoldWord hold;

void FM_FocalDisplay_hold(enum FM_FocalDisplayHold next)
{
    unsigned int ticket;
    if (next == FM_FOCAL_DISPLAY_FREE) {
        FM_FocalDisplayHold_free(&hold);
        FM_FocalHost_schedule();
        return;
    }
    /* Until Focal first owns the display no frame step draws, and none could end
     * the hold: stock turns the panel off and on as it powers on, about two
     * seconds before the first step. */
    if (!FM_FocalDisplay_generation()) return;
    ticket = FM_FocalDisplayHold_take(&hold, next);
    if (ticket) FM_FocalDisplayHold_stamp(&hold, ticket, FM_FocalHost_timestampMs());
    /* The frame step that ends an unanswered hold. */
    (void)FM_FocalHostProvider_wakeAfter(FM_FOCAL_DISPLAY_OUTPUT_CHANGE_MS, FM_FocalHost_schedule);
}

enum FM_FocalDisplayHold FM_FocalDisplay_held(void) { return FM_FocalDisplayHold_kind(&hold); }

void FM_FocalDisplay__stockFrame(void)
{
    if (FM_FocalDisplayHold_stockFrame(&hold)) FM_FocalHost_schedule();
}

/* Any task: stock's output no longer matches the published owner. */
int FM_FocalDisplay__changed(void)
{
    enum FM_FocalDisplayReason reason = FM_FOCAL_DISPLAY_REASON_NONE;
    uint32_t facts;
    const volatile struct FM_FocalDisplayStatus *status = &FM_FocalDisplayStatus;
    const int stuck_due = status->waiting == FM_FOCAL_DISPLAY_WAIT_OUTPUT_CHANGE &&
        status->reason != FM_FOCAL_DISPLAY_REASON_OUTPUT_STUCK &&
        FM_Elapsed_reached(FM_FocalHost_timestampMs(), status->wait_deadline_ms);
    return (stuck_due || FM_FocalHostProvider_output(&reason, &facts) != FM_FocalDisplay_owner()) &&
        !FM_FocalHost_failed() && FM_FocalHost_contextUsable();
}

void FM_FocalDisplay__follow(void)
{
    volatile struct FM_FocalDisplayStatus *status = &FM_FocalDisplayStatus;
    enum FM_FocalDisplayReason reason = FM_FOCAL_DISPLAY_REASON_NONE;
    uint32_t facts = 0;
    enum FM_FocalDisplayOwner owner = FM_FocalHostProvider_output(&reason, &facts);

    if (!FM_FocalHost_contextUsable()) {
        owner = FM_FOCAL_DISPLAY_STOCK;
        reason = FM_FOCAL_DISPLAY_REASON_STANDBY;
    }
    if (FM_FocalHost_failed()) {
        owner = FM_FOCAL_DISPLAY_STOCK;
        reason = FM_FOCAL_DISPLAY_REASON_FAILED;
    }
    status->stock_output = facts;
    if (FM_FocalDisplay_held() != FM_FOCAL_DISPLAY_FREE) {
        const unsigned int now = FM_FocalHost_timestampMs();
        const unsigned int held = FM_FocalDisplayHold_waited(&hold, now);
        status->waiting = FM_FOCAL_DISPLAY_WAIT_OUTPUT_HELD;
        status->wait_deadline_ms = FM_Elapsed_deadline(now, FM_Elapsed_remainder(
            held, FM_FOCAL_DISPLAY_OUTPUT_CHANGE_MS));
        if (held >= FM_FOCAL_DISPLAY_OUTPUT_CHANGE_MS) {
            FM_FocalDisplay__failed(FM_FOCAL_ERROR_OUTPUT_HOLD);
            FM_FocalHostProvider_text("Focal display hold ended", FM_FocalDisplay_held() | facts << 8);
            FM_FocalDisplay_hold(FM_FOCAL_DISPLAY_FREE);
            status->waiting = FM_FOCAL_DISPLAY_WAIT_NONE;
        }
    } else if (reason != FM_FOCAL_DISPLAY_REASON_OUTPUT_CHANGE) {
        status->waiting = FM_FOCAL_DISPLAY_WAIT_NONE;
    } else if (status->waiting != FM_FOCAL_DISPLAY_WAIT_OUTPUT_CHANGE) {
        status->waiting = FM_FOCAL_DISPLAY_WAIT_OUTPUT_CHANGE;
        status->wait_deadline_ms = FM_Elapsed_deadline(FM_FocalHost_timestampMs(),
                                                       FM_FOCAL_DISPLAY_OUTPUT_CHANGE_MS);
    } else if (FM_Elapsed_reached(FM_FocalHost_timestampMs(), status->wait_deadline_ms)) {
        reason = FM_FOCAL_DISPLAY_REASON_OUTPUT_STUCK;
    }
    if (owner == status->owner && reason == status->reason) return;
    status->owner = (uint8_t)owner;
    status->reason = (uint8_t)reason;
    status->generation = status->generation + 1u;
    FM_FocalHostProvider_text("Focal display owner", (unsigned int)owner | (unsigned int)reason << 8);
    if (owner != FM_FOCAL_DISPLAY_STOCK) FM_FocalHost_redraw();
}

void FM_FocalDisplay__drawn(unsigned int sequence)
{
    FM_FocalDisplayStatus.drawn_sequence = sequence;
    FM_FocalDisplayStatus.drawn_ms = FM_FocalHost_timestampMs();
}

void FM_FocalDisplay__failed(int error)
{
    FM_FocalDisplayStatus.failure = error;
    FM_FocalDisplayStatus.failure_ms = FM_FocalHost_timestampMs();
}
