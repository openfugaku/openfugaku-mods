#ifndef FM_FOCUS_XPP_REFERENCE_H
#define FM_FOCUS_XPP_REFERENCE_H

struct FM_FocusXppReferenceFrame {
    int position;
    unsigned int direction, iris, context; /* iris is the normalized selector */
};

/* The body adapter must derive a valid monotone interval from the selected
 * calibration, with no signed-halfword wrapping. These are reference-target
 * coordinates, not raw position or distance units. This type alone does not
 * certify optical bounds or calibration validity. */
struct FM_FocusXppReferenceWindow { int minimum, maximum; };

/* Incremental certification of the native normal-AF reference interval.
 * Each step checks at most 32 reference values in BOTH direction frames.
 * The caller owns this object and must cancel/restart it on any lens or
 * calibration epoch change. No window is published until the complete
 * discrete interval has been checked without wrapping or decreasing. */
struct FM_FocusXppWindowCheck {
    struct FM_FocusXppReferenceFrame frame;
    struct FM_FocusXppReferenceWindow window;
    int offset, next, first[2], previous[2];
    unsigned int state;
};
int FM_FocusXpp_windowBegin(struct FM_FocusXppWindowCheck *check,
    const struct FM_FocusXppReferenceFrame *frame); /* 1 started; 0 refused */
int FM_FocusXpp_windowStep(struct FM_FocusXppWindowCheck *check,
    struct FM_FocusXppReferenceWindow *window); /* -1 refused, 0 pending, 1 ready */

/* A saved reference stays unchanged when the attached lens cannot reach it.
 * Only this request is clipped to the qualified interval, then mapped into
 * the current physical direction/iris/context frame. This matches the shared
 * Snap engine's existing lens-limit behavior without rewriting its setting.
 * The caller must recheck the lens/calibration epoch before submission.
 * Refusal leaves the entire output untouched. No request is submitted here. */
struct FM_FocusXppReferenceTarget { int reference, position; };
int FM_FocusXpp_aimReference(const struct FM_FocusXppReferenceFrame *frame,
    const struct FM_FocusXppReferenceWindow *window, int reference,
    struct FM_FocusXppReferenceTarget *target);

/* Find the closest representable target in an already qualified window.
 * Reject a sample outside its mapped endpoints; prefer the smaller reference
 * on a tie. The caller must verify its lens/calibration epoch after this call
 * before publishing the result. Refusal leaves *target untouched.
 * This helper is not yet connected to the production XPP Snap body adapter. */
int FM_FocusXpp_captureReference(const struct FM_FocusXppReferenceFrame *frame,
    const struct FM_FocusXppReferenceWindow *window, int *target);
#endif
