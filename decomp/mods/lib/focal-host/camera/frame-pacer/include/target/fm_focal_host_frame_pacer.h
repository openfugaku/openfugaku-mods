#ifndef FM_FOCAL_HOST_FRAME_PACER_H
#define FM_FOCAL_HOST_FRAME_PACER_H

/* The output boundary a moving frame waits for, given by a timer when the
 * display does not bring one (frame_pacer.c). Everything here runs on the UI
 * task. */

/* The body, constant: how long a moving page goes without a boundary before
 * the pacer gives one (shorter than the body's own frames, it repeats layouts
 * whose pictures are never shown), and whether Focal owns the display. */
struct FM_FocalHostPacer {
    unsigned int period_ms;
    int (*shown)(void);
};

/* A frame step starts. */
void FM_FocalHostPacer_step(const struct FM_FocalHostPacer *body);
/* An output pass gave the host its boundary. */
void FM_FocalHostPacer_pass(const struct FM_FocalHostPacer *body);
/* The page is hidden or closed. */
void FM_FocalHostPacer_stop(void);

/* Arms (frame steps and output passes while shown), timer posts, kicks
 * (boundaries the pacer gave) and output passes, for reading on the camera. */
struct FM_FocalHostPacerRecord { unsigned int arms, posts, kicks, passes; };
extern volatile struct FM_FocalHostPacerRecord FM_FocalHostPacer_record;

#endif
