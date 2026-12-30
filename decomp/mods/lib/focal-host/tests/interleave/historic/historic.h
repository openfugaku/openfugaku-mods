/* Earlier versions of Focal's cross-task timing, kept so the interleaving
 * checks show they find each bug the camera found. Test code only: nothing
 * here is linked into a mod. */
#ifndef FOCAL_INTERLEAVE_HISTORIC_H
#define FOCAL_INTERLEAVE_HISTORIC_H

#include "glyph_wait.h"

/* A frame step post policy, as FM_FocalHost_schedule and step() call it. */
struct Historic_StepPost {
    const char *name;
    void (*reset)(void);
    /* 1 when the posted step is overdue at `now`; null for a policy with no
     * deadline. */
    int (*overdue)(unsigned int now, unsigned int *waited_ms);
    /* Nonzero when the caller posts a step. `now` is the caller's earlier
     * clock read; *lost_ms > 0 when a queued step was counted lost. */
    unsigned int (*request)(unsigned int now, unsigned int *lost_ms);
    /* The post of `ticket` was taken at `now`; null for a policy stamped at
     * the request. */
    void (*posted)(unsigned int ticket, unsigned int now);
    void (*unposted)(void);
    /* 1 when the step that runs does the work. */
    int (*start)(void);
    void (*finish)(void);
    /* Checks the deadline only after a refused request, as before 96a60f2283a. */
    int overdue_after_request;
};

extern const struct Historic_StepPost historic_step_post_reposting;
extern const struct Historic_StepPost historic_step_post_separate_words;
extern const struct Historic_StepPost historic_step_post_stamped_at_request;

/* The glyph job's post and the frame build's decision, as the renderer
 * makes them. */
struct Historic_GlyphPost {
    const char *name;
    void (*reset)(void);
    /* The poster's steps around FM_FocalHostProvider_postGlyphJob: arm
     * before the post, stamp with a clock read taken before the post
     * (stamp_before_post) or after it. */
    unsigned int (*arm)(void);
    void (*stamp)(unsigned int ticket, unsigned int now);
    int stamp_before_post;
    /* UILIB starts the job. */
    void (*start)(void);
    /* The frame build loads the post, then decides with its clock read;
     * *left is the held frame's wake (ms). */
    void (*load)(void);
    enum FM_FocalGlyphWaitAction (*decide)(struct FM_FocalGlyphWait *wait, unsigned int now,
                                         unsigned int revision, unsigned int opening,
                                         unsigned int *left);
    /* The loaded post was waiting. */
    int (*loaded_waiting)(void);
};

/* Before 86a57a0ce7e (kit 152b): the job's wait as a raw `now - posted_ms`. */
extern const struct Historic_GlyphPost historic_glyph_post_unsigned;
/* Before the interleaving checks (origin/main at 8db75f9f400): the stamp read
 * before the post. */
extern const struct Historic_GlyphPost historic_glyph_post_stamped_before;

#endif
