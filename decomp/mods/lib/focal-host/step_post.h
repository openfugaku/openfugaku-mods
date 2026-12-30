/* The frame step's post. Pure policy: the runtime supplies the clock, posts
 * the step and latches the errors.
 *
 * One step is queued or running at a time and it is posted once, never
 * again while it waits (kit 151: copies posted for steps a slow layout only
 * delayed piled up and hung Q). A post the UI queue refuses
 * (FM_FOCAL_ERROR_STEP_POST) and a posted step that has not started by
 * FM_FOCAL_STEP_RUN_MS (FM_FOCAL_ERROR_STEP_NOT_RUN) are errors.
 *
 * The deadline runs from a clock read taken after the post: a stamp read
 * before it would count the time the poster was preempted between its read
 * and the post (tests/interleave/step_post_interleave_check.c, seed 2). */
#ifndef FM_FOCAL_STEP_POST_H
#define FM_FOCAL_STEP_POST_H

/* Longer than any camera layout ahead of the step (about 600 ms). */
#define FM_FOCAL_STEP_RUN_MS 3000u

/* state: 0 when free; else bits 3..31 hold the post's ticket until it is
 * stamped, then the stamp in ms (mod 2^29), with stamped (4), queued (2) and
 * started (1). One word, so a reader never pairs this post's flags with
 * another post's time. */
struct FM_FocalStepPost {
    volatile unsigned int state, tickets;
};

/* Work was requested: the post's ticket (nonzero) when the caller posts the
 * step, 0 while one is queued or running. */
unsigned int FM_FocalStepPost_request(struct FM_FocalStepPost *post);
/* The UI queue took post `ticket`; `now` is read after the post. A ticket
 * whose step already started or finished stamps nothing, so a poster that
 * resumes late never stamps a later post with its older read. */
void FM_FocalStepPost_posted(struct FM_FocalStepPost *post, unsigned int ticket, unsigned int now);
/* The UI queue refused the requested post. */
void FM_FocalStepPost_unposted(struct FM_FocalStepPost *post);
/* 1 when the posted step has not started by its deadline at `now`;
 * *waited_ms is how long it has waited. A step stamped after the caller
 * read `now` has waited 0 ms (kit 152). */
int FM_FocalStepPost_overdue(const struct FM_FocalStepPost *post, unsigned int now,
                           unsigned int *waited_ms);
void FM_FocalStepPost_start(struct FM_FocalStepPost *post);
void FM_FocalStepPost_finish(struct FM_FocalStepPost *post);

#endif
