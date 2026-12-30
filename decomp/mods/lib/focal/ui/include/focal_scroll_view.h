#ifndef FOCAL_SCROLL_VIEW_H
#define FOCAL_SCROLL_VIEW_H

/* Scroll view: a clipping
 * layer and a content layer whose bounds.origin is the scroll offset along
 * the view's axis, with UIScrollView's physics (drag, rubber band, momentum,
 * bounce, scroll indicator; the constants measured from iOS live in
 * Focal_ScrollPhysics). Its recognizers: a pan along its axis that delays
 * its content's touches, and, for vertical views, a long press on the
 * indicator's strip that scrubs. Scrolling sets layer properties only. The
 * content's length is the content layer's laid-out extent along the axis
 * (Clay fits it to its children); content components read the window to
 * decide what to lay out.
 *
 * Focus stays in view: when focus moves to a member of a focus group in its
 * content, the view scrolls the least distance that shows the member, what
 * lies between it and the group's members on either side (a heading above
 * it, the top of the content above the first), and the style's focus
 * margin, as tvOS's focus engine scrolls a focused cell into view. A member focused before it is laid out, or during a pass, is
 * shown when the view is next placed; on the view's first placement it is
 * shown at once. A layer that takes focus as itself (a lazy list) keeps its
 * own rows in view. */

#include "focal_ui.h"
#include "focal_scroll_physics.h"

struct Focal_ScrollView;

struct Focal_ScrollViewStyle {
    /* Indicator: width, inset from the trailing edge and from the ends,
     * minimum length, color. */
    float indicator_width, indicator_inset, indicator_min_length;
    Clay_Color indicator_color;
    /* Keep an overflowing list's indicator visible while it is at rest. */
    unsigned char indicator_persistent;
    /* Scroll along x: the content stacks left to right at the viewport's
     * height and the pan takes horizontal starts. Horizontal views draw no
     * indicator. */
    unsigned char horizontal;
    /* How much content around a focused member stays in view. */
    float focus_margin;
    /* Keep programmatic scrolling and the indicator, with no finger gestures. */
    unsigned char key_only;
    /* Called after applying the current content offset. Context must outlive the view. */
    void (*did_scroll)(struct Focal_LayerTree *, const struct Focal_ScrollView *, const void *);
    const void *scroll_context;
};

/* pan_pending: a finger moved the view since a scroll last did, or a key
 * followed the finger while the view may still coast. */
#define FOCAL_PAN_FINGER 1u
#define FOCAL_PAN_KEY 2u

/* The scroll view's FOCAL_STATE record. */
struct Focal_ScrollView {
    struct Focal_ScrollPhysics physics;
    /* Element ids: the clipping layer (the declaration's id), the content
     * layer, the indicator (hosted on the clipping layer), and the content
     * component placed again when the window moves (a lazy list), or 0. */
    uint32_t clip_id, content_id, indicator_id, observer_id;
    /* Extents along the axis, and the viewport's extent across it. */
    float viewport_length, content_length, breadth;
    /* The offset the observer was last placed for. */
    float placed_offset;
    struct Focal_ScrollViewStyle style;
    uint8_t started, placed;
    uint8_t placed_phase;
    /* Show the focused member when next placed. */
    uint8_t reveal_focus;
    /* FOCAL_PAN_*, or 0. */
    uint8_t pan_pending;
    /* The indicator's fade has its flight: the one held from `faded_from`. */
    uint8_t fading;
    /* Its finger pan, for elements floating over it that share it. */
    uint16_t pan;
    double faded_from;
    struct Focal_ScrollView *next; /* in the toolkit's list of scroll views */
};

/* Public geometry of a placed scroll view, in screen coordinates. */
struct Focal_ScrollMetrics {
    Clay_BoundingBox viewport, indicator;
    float offset;
    float rest_offset; /* where the motion under way ends */
    enum Focal_ScrollPhase phase;
};
/* Returns 0 until the view has been placed; zeroes `metrics` when absent. */
int Focal_ScrollView_metrics(uint32_t id,
                                struct Focal_ScrollMetrics *metrics);
/* Scroll by element id, without retaining the view's state record. */
int Focal_ScrollView_scrollToID(uint32_t id,
                                    float offset, int immediate, uint32_t now_ms);
/* Advance the pending scroll target by delta. Returns its clamped offset. */
float Focal_ScrollView_scrollByID(uint32_t id, float delta, uint32_t now_ms);
/* Focal_ScrollView_reveal by element id. */
int Focal_ScrollView_revealID(uint32_t id, float start, float end, float margin,
                              uint32_t now_ms);
/* Bring a newly focused member into view in the next frame. */
void Focal_ScrollView_revealFocusNow(uint32_t id);

/* The range of content (in content coordinates along the axis) a content
 * component should have laid out: the visible range, and the range to where
 * the motion is headed (the spring target or the projected end of a fling),
 * each a start and an end. */
struct Focal_ScrollWindow {
    float visible_start, visible_end;
    float motion_start, motion_end;
    int direction; /* -1 toward the start, 0 still, 1 toward the end */
};

/* Declarations inside a component; the content goes between open and close,
 * as for CLAY(). The declaration's layout is the viewport's; the content
 * stacks along the axis at the viewport's breadth. `style` is copied.
 * Open returns 0 without opening elements on allocation or nesting failure;
 * the toolkit reports an error and the declaration body is skipped. */
struct Focal_ScrollView *Focal_ScrollView_open(
    Clay_ElementId id, const struct Focal_ScrollViewStyle *style,
    Clay_LayoutConfig layout);
void Focal_ScrollView_close(void);
/* Inside a scroll view, after its content: what follows is declared in the
 * scroll view itself, fixed over the scrolling content, and its touches
 * reach the scroll view's recognizers (UIScrollView subviews it keeps in
 * place, as its indicators). */
void Focal_ScrollView_endContent(void);

#define FOCAL_SCROLL_VIEW(id, style, ...) \
    for (int Focal_scrollOpen = (Focal_ScrollView_open(\
             id, style, (Clay_LayoutConfig){__VA_ARGS__}) != 0); \
         Focal_scrollOpen; Focal_ScrollView_close(), Focal_scrollOpen = 0)

/* For a content component declared inside a scroll view: the enclosing
 * scroll view, or 0. */
struct Focal_ScrollView *Focal_ScrollView_current(void);

/* Place `observer_id`'s owner again whenever the window moves. */
void Focal_ScrollView_observe(struct Focal_ScrollView *view,
                                uint32_t observer_id);

struct Focal_ScrollWindow Focal_ScrollView_window(
    const struct Focal_ScrollView *view);

/* While the offset flies, the draw also writes `layer_id`'s property:
 * clamp(offset + scale * the scroll offset, minimum, maximum). It lasts until
 * the view rests; the layer's own value holds after that. */
void Focal_ScrollView_drive(struct Focal_ScrollView *view, uint32_t layer_id,
                            enum Focal_AnimatedProperty property, float offset,
                            float scale, float minimum, float maximum);
/* Hold `layer_id`, a layer in the content placed for where the scroll comes
 * to rest, still on screen while the offset flies there. */
void Focal_ScrollView_pin(struct Focal_ScrollView *view, uint32_t layer_id);

/* Consume a finger pan once its scroll motion has reached rest. */
int Focal_ScrollView_takeSettledPan(struct Focal_ScrollView *view);

/* Scroll the least distance that shows [start, end] with `margin` around
 * it, carrying a fling's remaining travel into the reveal (focus moves). */
void Focal_ScrollView_reveal(struct Focal_ScrollView *view,
                               float start, float end, float margin,
                               uint32_t now_ms);
/* Scroll to `offset` (within range) with the glide every scroll takes, or at
 * once with `immediate`: only to place a view (a screen shown again), never
 * for a key or the dial (tools/focal_lint checks it). */
void Focal_ScrollView_scrollTo(struct Focal_ScrollView *view,
                                  float offset, int immediate, uint32_t now_ms);
/* Scroll so that [start, end] is centered, as far as the content allows
 * (picker wheels). */
void Focal_ScrollView_center(struct Focal_ScrollView *view,
                               float start, float end, uint32_t now_ms);
/* A pan attached elsewhere drives the view as its own finger pan does
 * (UIKit: a scroll view's panGestureRecognizer added to another view), from
 * whichever of its phases reaches the view first. Returns the pan's answer. */
int Focal_ScrollView_follow(struct Focal_ScrollView *view,
                              const struct Focal_Gesture *gesture);
/* The same gesture path addressed by element id, for callers that do not own
 * the scroll view's state pointer. */
int Focal_ScrollView_followID(uint32_t id,
                              const struct Focal_Gesture *gesture);

/* An enclosing, already-recognized pan supplies a content offset directly.
 * These calls preserve the view's bounce and release momentum. */
int Focal_ScrollView_dragToID(uint32_t id, float offset, double now_ms);
void Focal_ScrollView_releaseID(uint32_t id, float velocity);
#endif

