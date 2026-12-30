/* When the display's task draws again. Pure policy: display.c supplies the
 * tasks, the output boundary, the clock and the posts.
 *
 * The display's task runs above the UI task while the display is shown, so
 * draws with no time between them keep the UI and USB tasks from running for
 * as long as they last. A draw therefore never posts the next one itself:
 * shown, the next waits for an output boundary; hidden, where no boundary
 * comes, for the UI task. Where a boundary follows a draw too closely to have
 * left the tasks below any time, the next draw goes through the UI task as
 * well, which starts a timer of FM_FRAME_GAP_MS for it and does not wait. Requests from other tasks post at
 * once: the asking task has just run. */
#ifndef FM_FRAME_SCHEDULE_H
#define FM_FRAME_SCHEDULE_H

/* The clock counts whole milliseconds: two counts apart is one at least. */
#define FM_FRAME_GAP_MS 2u

enum FM_FrameSource {
    FM_FRAME_FROM_TASK,    /* any task but the one drawing */
    FM_FRAME_FROM_DRAW,    /* the draw itself */
    FM_FRAME_FROM_BOUNDARY /* the output boundary's callbacks */
};
/* What a run of the display's task did. */
enum FM_FrameOutcome {
    FM_FRAME_WAITED, /* the view did not run: it waits for a buffer or a request */
    FM_FRAME_EMPTY,  /* the view ran and left nothing to flip */
    FM_FRAME_DREW
};
enum FM_FrameNext {
    FM_FRAME_REST,      /* nothing, or the next output boundary decides */
    FM_FRAME_POST,      /* post the display's task */
    FM_FRAME_ASK_UI     /* post the UI task, which posts the display's after the gap */
};
struct FM_FrameSchedule {
    volatile unsigned int requested;  /* a frame is wanted */
    volatile unsigned int rendering;  /* the display's task runs */
    volatile unsigned int after_render; /* another task asked meanwhile */
    volatile unsigned int follow_up;  /* the draw asked for another */
    volatile unsigned int boundary;   /* a boundary with work passed meanwhile */
    volatile unsigned int at_boundary;
    volatile unsigned int drawn, drawn_ms; /* a draw ended, and when */
};

enum FM_FrameNext FM_FrameSchedule_request(struct FM_FrameSchedule *schedule,
                                           enum FM_FrameSource source);
/* `work`: the display is continuous or has a presentation to report. */
enum FM_FrameNext FM_FrameSchedule_boundary(struct FM_FrameSchedule *schedule, int work,
                                            unsigned int now_ms);
/* The UI task, when the gap has passed. A boundary may have started another
 * draw meanwhile: FM_FRAME_ASK_UI is another gap. */
enum FM_FrameNext FM_FrameSchedule_due(const struct FM_FrameSchedule *schedule,
                                       unsigned int now_ms);
/* After `rendering` is taken; the end releases it. `unpaced`: finished frames
 * do not wait for a flip (a full-repaint or uncapped view). */
void FM_FrameSchedule_begin(struct FM_FrameSchedule *schedule);
enum FM_FrameNext FM_FrameSchedule_end(struct FM_FrameSchedule *schedule,
                                       enum FM_FrameOutcome outcome, int shown,
                                       int work, int unpaced, unsigned int now_ms);

#endif
