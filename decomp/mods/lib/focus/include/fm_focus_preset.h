/* Move the lens to a preset distance in MF (snap-focus, zone-focus). Saved
 * targets use the body's representation; live positions and move endpoints use
 * its physical counter frame. The body owns conversions and optical bounds.
 * Every function runs on the UI task unless its comment says otherwise. */
#ifndef FM_FOCUS_PRESET_H
#define FM_FOCUS_PRESET_H

/* The preset, in the body's representation, and how a move to it ends. Each
 * body's provider defines them with its own defaults. */
extern int snap_target;
extern int snap_tolerance, snap_min_position, snap_max_position;
extern int snap_overshoot, snap_approach, snap_reversal_offset;
/* The target follows the live aperture instead of snap_target: as a setting,
 * or for one move. */
extern unsigned int snap_hyperfocal, snap_hyperfocal_once;
extern int snap_coc_um;                 /* circle of confusion, micrometers */

/* 0: this body cannot move the lens to a preset; the row and the button
 * action are left out. */
int FM_FocusPreset_available(void);
/* 0: this body does not report the lens position in the frame it moves in. A
 * move there is one FM_FocusPreset_request, nothing is drawn, and the
 * functions that read or steer the position answer 0. */
int FM_FocusPreset_tracksPosition(void);
/* Ask stock to move the lens to a saved target, on a body that does not track
 * the position. Return 1 when stock took the request. */
int FM_FocusPreset_request(int target);
/* Whether FM_FocusPreset_hyperfocalTarget can ever answer. */
int FM_FocusPreset_hasHyperfocal(void);
/* Hold a move's end inside the lens's range. */
int snap_bound_position(int position);

unsigned int FM_FocusPreset_uiMode(void);
unsigned int FM_FocusPreset_recState(void);
int FM_FocusPreset_recIdle(void);
int FM_FocusPreset_focusLocked(void);
int FM_FocusPreset_modeOk(void);
int FM_FocusPreset_position(void);
/* Direction paired with that measured start, rather than a later live read. */
unsigned int FM_FocusPreset_measuredDirection(void);
/* Verify that a measured start and the frame used for aim/bounds are still
 * current. The shared engine checks this before accepting an at-target result;
 * the movement adapter also checks it before publication. */
int FM_FocusPreset_positionMatches(int position);
int FM_FocusPreset_rawPosition(void);
unsigned int FM_FocusPreset_direction(void);
int FM_FocusPreset_moving(void);
int FM_FocusPreset_aim(int target); /* saved target -> current physical frame */
/* Nonzero identity of the current compatible lens/calibration context. Change
 * it on invalidation or replacement; zero means no usable position context. */
unsigned int FM_FocusPreset_context(void);
/* Capture a press context. XPP may return the current compatible epoch while
 * an ordinary position query temporarily hides the last accepted sample. */
unsigned int FM_FocusPreset_pressContext(void);
/* Convert a captured physical position to the body's saved representation,
 * applying that representation's validation/clamps. Return 1 and publish
 * on success; 0 leaves output untouched. Physical move limits do not bound
 * the saved representation in the shared engine. */
int FM_FocusPreset_savedTarget(int position, unsigned int direction, int *target);
/* Destination and measured start are in the current physical counter frame.
 * The adapter checks that start is still current, then submits the body's
 * relative or absolute stock request. Refusal leaves result untouched. */
int FM_FocusPreset_move(int start, int destination, unsigned int state, int *result);
int FM_FocusPreset_instantAf(int release, unsigned int key);
/* Return 0 after publishing a valid conversion, negative on refusal. A refused
 * conversion leaves its output untouched. Zero meters denotes infinity. */
int FM_FocusPreset_distanceToTarget(double meters, int *target);
int FM_FocusPreset_targetToDistance(int target, double *meters);
/* Hyperfocal conversion can refuse when lens/aperture data is unavailable.
 * Return 1 and publish a target, or 0 without touching output. */
int FM_FocusPreset_hyperfocalTarget(int *target);
/* Whether the body can name a target. Temporary conversion failure still
 * refuses a label. */
int FM_FocusPreset_hasTargetText(void);
/* Return a label or NULL when conversion is unavailable; out has 8 bytes.
 * The body owns distance-table/calibration units and hyperfocal formatting. */
const char *FM_FocusPreset_targetText(int target, int hyperfocal, char *out);
/* Read-only render-task visibility, separate from UI-task action permission. */
int FM_FocusPreset_overlayVisible(void);
void FM_FocusPreset_consumeInput(void);
void FM_FocusPreset_redraw(void);
void FM_FocusPreset_text(char *text, int column, int row, int clear);
#endif
