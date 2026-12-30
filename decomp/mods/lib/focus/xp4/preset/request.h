#ifndef FM_FOCUS_XP4_REQUEST_H
#define FM_FOCUS_XP4_REQUEST_H

/* snap-focus on the X-Processor 4: the native absolute MF request (the UI's SNAPMF path) and the lens
 * positions it is checked against. Every firmware fact is a target symbol. */

/* Stock's unset SNAPMF target: never a mod target (xpp/request.c). */
#define FM_FOCUS_XP4_UNSET_TARGET 30000

/* Submits `reference` (a reference-coordinate target, as lens_resolve_reference_focus_target takes it) through
 * stock's policy-3 focus execution on the REC screen. Returns 1 when the request was posted, with *result the
 * stock dispatch candidate; 0 when it was refused before anything was written. */
int FM_FocusXp4_submitReference(int reference, int *result);

/* The body's focus position (the lens read-back), and the lens service's last resolved SNAPMF target. */
int FM_FocusXp4_focusPosition(void);
int FM_FocusXp4_resolvedTarget(void);

#endif
