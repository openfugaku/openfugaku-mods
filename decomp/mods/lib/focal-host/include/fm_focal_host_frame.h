#ifndef FM_FOCAL_HOST_FRAME_H
#define FM_FOCAL_HOST_FRAME_H

/* Frames of the Focal host: their progress, the pipeline's stages, what
 * observers follow, and the contract between the host and the frames provider
 * that draws them (the GL renderer, stock's pictures, a browser's page). */
#include "fm_focal_host.h"
#include "fm_gl_display.h"

struct Focal_FramePass;
struct Focal_LayerLayoutHooks;
struct Focal_LayerTree;

/* ---- Progress ------------------------------------------------------------ */

/* Names a frame revision. */
typedef unsigned int FM_FocalMark;
/* The frame the latest change asked for. */
FM_FocalMark FM_FocalHost_requestedMark(void);
/* The latest frame laid out; 0 until the open display's first layout. */
FM_FocalMark FM_FocalHost_laidOutMark(void);
/* The latest applied input, for FM_FocalHost_inputSince. */
FM_FocalMark FM_FocalHost_inputMark(void);
/* 1 once the frame at mark, or a later one, reached the screen. */
int FM_FocalHost_presentedSince(FM_FocalMark mark);
/* 1 once a frame later than mark reached the screen. */
int FM_FocalHost_presentedAfter(FM_FocalMark mark);
/* 1 once an input was applied after FM_FocalHost_inputMark returned mark. */
int FM_FocalHost_inputSince(FM_FocalMark mark);
/* 1 while the latest requested frame is laid out. */
int FM_FocalHost_layoutCurrent(void);
/* The newest requested revision whose frame was drawn, 0 before the first. A
 * change made while the requested mark reads R is on the frame queued once
 * this reaches R. */
unsigned int FM_FocalHost_drawnRevision(void);

/* What tools read by name: a settled frame has laid_out == requested ==
 * presented. */
struct FM_FocalHostStatus {
    unsigned int laid_out, requested, presented, last_input;
};
extern volatile struct FM_FocalHostStatus FM_FocalHostStatus;
/* Why the latest layout ran: bit 0 a page or warm step, 1 a new frame request,
 * 2 a touch, 3 pending UI signals or work, 4 assets arrived; bits 8..10 what
 * asked since the layout before: a key, a setting, a stock frame. */
extern volatile unsigned int FM_FocalHost_layoutCause;
/* Motion is under way or waits for its time: the screen may still change on
 * its own. */
extern volatile unsigned int FM_FocalHost_animationRunning;
/* A frame is wanted at every refresh. A motion waiting for its time (a hold,
 * a blink's plateau) is running without stepping. */
extern volatile unsigned int FM_FocalHost_animationStepping;
/* Milliseconds until a waiting motion wants its frame, 0 when it is due, <0
 * when none waits. A platform whose idle display gives no boundaries gives one
 * then. */
int FM_FocalHost_animationWaitMs(void);
/* Something moves on the screen, as of the last step: the toolkit's motion or
 * one the page paces itself. The drawing task may ask. */
int FM_FocalHost_motionActive(void);

/* ---- Pipeline ------------------------------------------------------------ */

/* A frame's stages in the order they run. The step runs input, work, layout, placement and commit; the draw
 * runs animate, damage and build from the last commit. A stage with nothing to
 * do is not entered. */
enum FM_FocalStage {
    FM_FOCAL_STAGE_INPUT, FM_FOCAL_STAGE_WORK, FM_FOCAL_STAGE_LAYOUT, FM_FOCAL_STAGE_PLACEMENT,
    FM_FOCAL_STAGE_COMMIT, FM_FOCAL_STAGE_ANIMATE, FM_FOCAL_STAGE_DAMAGE, FM_FOCAL_STAGE_BUILD,
    FM_FOCAL_STAGES
};
#define FM_FOCAL_FIRST_DRAW_STAGE FM_FOCAL_STAGE_ANIMATE

/* The stages the latest step and the latest draw entered, in order, and how
 * often each stage was entered. The host's task writes the step's half and the
 * draw the draw's; tools read both. */
struct FM_FocalStageTrace {
    uint32_t steps, draws;
    uint8_t step_count, draw_count;
    uint8_t step[FM_FOCAL_FIRST_DRAW_STAGE];
    uint8_t draw[FM_FOCAL_STAGES - FM_FOCAL_FIRST_DRAW_STAGE];
    uint32_t entered[FM_FOCAL_STAGES];
};
extern struct FM_FocalStageTrace FM_FocalHostStages;
/* The draw that holds FM_FocalHost_claimDraw enters `stage` (damage, then
 * build). */
void FM_FocalHost_drawStage(enum FM_FocalStage stage);

/* ---- Observers ----------------------------------------------------------- */

/* What an open page shows, telemetry and tracing. Every member is optional. */
struct FM_FocalObserver {
    void (*prepare)(void);
    /* Capture tool requests before content and summary observers run. */
    void (*observing)(void);
    /* The step dispatched its input and laid out: describe what the page
     * shows (tools and debug checks read it). */
    void (*updated)(void);
    void (*layout_end)(int retained, unsigned int cells, unsigned int window_rows);
    void (*transition)(void);
    void (*model)(void);
    void (*vector_rasterized)(void);
    void (*draw_begin)(void);
    void (*draw_end)(void);
    void (*build_start)(void);
    void (*build_end)(void);
    void (*workload)(void);
    void (*built)(void);
    void (*presented)(void);
    void (*gl_event)(void *context, enum FM_GLFrameEvent event);
    void (*touch_sample)(unsigned int source_ms, unsigned int x, unsigned int y,
                         unsigned int phase);
};

/* ---- Drawing ------------------------------------------------------------- */

/* What the step last laid out, for drawing. */
struct FM_FocalLayout {
    struct Focal_UI *ui;
    struct Focal_LayerTree *tree;
    /* The toolkit's frame pass, captured at the commit (Focal_captureFrame). */
    const struct Focal_FramePass *pass;
    unsigned int revision; /* the revision laid out */
    unsigned int opening;  /* lifetime of the root in this tree */
    int app;               /* a page or an overlay is open */
};

/* The frames provider's side of the step: drawing the tree and preparing the
 * assets layout measures. The host owns the toolkit, the layer tree and
 * layout; the provider reads the tree only under the draw claim. */
struct FM_FocalFrames {
    /* What every callback is given. */
    void *context;
    /* The display lifecycle. These three, requestFrame, storage, open, drawn,
     * reset, assets_arrived, layout_begin and layout_end are required; the
     * others may be null. */
    enum FM_FocalDisplayState (*state)(void *context);
    int (*hidden)(void *context);
    int (*released)(void *context);
    /* A display that is no GL layer of the host's: take it (0, or a negative
     * error), give it back (its state answers hidden at once), end its session.
     * On the host's task; they must not block, so a provider that can change
     * the screen only at another moment records the request. Null where the
     * generation shows its GL layer itself. */
    int (*show)(void *context);
    void (*hide)(void *context);
    void (*close)(void *context);
    /* The time a frame laid out now is shown at, on the clock of the keys'
     * event times. Null for a display with no clock: every frame is then
     * laid out at time 0, and nothing that waits for time ends. */
    unsigned int (*presentationTime)(void *context, unsigned int periods_ahead);
    /* Show the retained frame while taking the display. */
    void (*present)(void *context);
    void (*requestFrame)(void *context);
    int (*error)(void *context);
    /* Step: the renderer's storage. 0 with the screen's size and layout's
     * hooks (text measurement and display-list collection over the glyph
     * atlas), 1 not yet, <0. */
    int (*storage)(void *context, unsigned int *width, unsigned int *height,
                   struct Focal_LayerLayoutHooks *hooks);
    /* Open hidden (needs stock's fonts). 0 open or opening, 1 not yet, <0. */
    int (*open)(void *context);
    /* Any context: repaint the retained backing on the next frame. */
    void (*invalidate)(void *context);
    /* The newest revision whose frame was drawn. */
    unsigned int (*drawn)(void *context);
    /* Under the step's claim: a new page opened with an empty tree. */
    void (*reset)(void *context);
    /* Any context: glyphs arrived since the last layout. */
    int (*assets_arrived)(void *context);
    /* Under the step's claim, before layout: 1 to invalidate estimated
     * measurements, 2 to lay out all layers afresh, 0, or <0 on failure. */
    int (*layout_begin)(void *context);
    /* Under the step's claim, after layout: request what it found missing and
     * use the laid-out tree. 0 or <0. */
    int (*layout_end)(void *context, const struct FM_FocalLayout *layout);
    /* Asset preparation continues: keep stepping frames. */
    int (*animating)(void *context);
    /* The screen changed size (the same page on the EVF's 4:3 panel): the
     * renderer's layout and view size follow from the next pass. */
    void (*setScreenSize)(void *context, unsigned int width, unsigned int height);
    /* The display was released for closing: dispose view-only GL resources. */
    void (*closing)(void *context);
    /* Step, after GL and toolkit records are released: dispose CPU storage.
     * Return 1 while renderer work is queued or running, 0 when disposed. */
    int (*release_storage)(void *context);
    /* Nonzero for a display that draws a frame when something changed and
     * has no steady output to move with: the toolkit is told that its
     * frames are still (Focal_setStillFrames), so a scroll that is asked
     * for lands at once. Time still passes for it (presentationTime). */
    int still_frames;
};

/* Draw: claim the tree to build a frame; 0 while the step or a key holds it.
 * Release before any call that can block. */
const struct FM_FocalLayout *FM_FocalHost_claimDraw(void);
void FM_FocalHost_releaseDraw(void);
/* A frames provider that draws in its layout_end, under the claim that layout
 * holds: the draw's start, as FM_FocalHost_claimDraw's. Nothing to release. */
const struct FM_FocalLayout *FM_FocalHost_drawFromLayoutEnd(void);
/* Whether a flight of the animation table moves, waits to start or has ended
 * unreported: a host that draws only at the end of a layout keeps laying out
 * while it does. */
int FM_FocalHost_animating(void);
/* Draw: the captured toolkit pass was drawn, or its frame presented. A later
 * presentation uses the sequence the toolkit retains, also after newer
 * layout. */
void FM_FocalHost_frameDrawn(unsigned int sequence);
void FM_FocalHost_framePresented(unsigned int now_ms);
/* Output interrupt: the clock for touch and motion; flags and a post. */
void FM_FocalHost_outputBoundary(void);
/* The GPU completed work the renderer waits on, or the frame was empty
 * (interrupt-safe); or a frame reached the screen. */
void FM_FocalHost_gpuProgress(void);
void FM_FocalHost_presented(void);

#endif
