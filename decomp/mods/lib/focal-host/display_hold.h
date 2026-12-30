/* The display owner's hold on stock's output switch (FM_FocalDisplay_hold), as
 * one word. Pure policy: display_owner.c supplies the clock and acts on it.
 *
 * The hold's kind and its start share the word, so a hold taken again as
 * stock's frame ends the previous one starts afresh: with them in two words,
 * the new hold could keep the freed hold's start and be ended at once as
 * FM_FOCAL_ERROR_OUTPUT_HOLD (tests/interleave/display_hold_interleave_check.c).
 * The start is stamped with a clock read taken after the take, so a task
 * preempted between the two never starts the hold's deadline early. */
#ifndef FM_FOCAL_DISPLAY_HOLD_H
#define FM_FOCAL_DISPLAY_HOLD_H

#include "include/fm_focal_host_display.h"

/* state: 0 when free; else the kind (bits 0..1), stamped (4) and bits 3..31:
 * the take's ticket until stamped, then the start in ms (mod 2^29). */
struct FM_FocalDisplayHoldWord {
    volatile unsigned int state, tickets;
};

/* Hold as `next` (HELD or HELD_TO_FRAME). A hold that was free begins:
 * the ticket to stamp it with; a hold already in force keeps its start: 0. */
unsigned int FM_FocalDisplayHold_take(struct FM_FocalDisplayHoldWord *hold, enum FM_FocalDisplayHold next);
/* The hold begun with `ticket` started at `now`, read after the take. */
void FM_FocalDisplayHold_stamp(struct FM_FocalDisplayHoldWord *hold, unsigned int ticket, unsigned int now);
void FM_FocalDisplayHold_free(struct FM_FocalDisplayHoldWord *hold);
/* Stock drew a frame: 1 when that ended a hold to the next frame. */
int FM_FocalDisplayHold_stockFrame(struct FM_FocalDisplayHoldWord *hold);
enum FM_FocalDisplayHold FM_FocalDisplayHold_kind(const struct FM_FocalDisplayHoldWord *hold);
/* How long the hold has been in force at `now`: 0 when free or not yet
 * stamped, and for a start newer than `now`. */
unsigned int FM_FocalDisplayHold_waited(const struct FM_FocalDisplayHoldWord *hold, unsigned int now);

#endif
