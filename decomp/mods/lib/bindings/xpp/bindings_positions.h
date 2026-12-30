/* How a position control's map reaches stock: the engine (bindings.c) reports
 * each event, and the selected scheduling (positions_queued.c or
 * positions_direct.c) decides when the UI task applies the mapped values. */
#ifndef XPP_BINDINGS_POSITIONS_H
#define XPP_BINDINGS_POSITIONS_H
#include "bindings_catalog.h"

/* The notch each control's last physical input named, -1 when unknown. */
extern volatile int bindings_control_positions[FUJIMOD_CONTROL_COUNT];

/* A position control's binding changed to DEFAULT (stock nonzero) or to an
 * action; it is already published. Also called on the settings task. */
void bindings_positions_published(int control, int stock);
/* The value of the notch the control holds now changed. */
void bindings_positions_value_set(int control);
/* A control was bound from the controls editor. */
void bindings_positions_rebound(void);
/* The key filter runs; context is nonzero in REC without an active menu. */
void bindings_positions_input(int context);
/* A bound position control with choices moved outside REC. */
void bindings_positions_moved(int control);
/* Settings decode published every binding. Settings task. */
void bindings_positions_decoded(void);
/* Ask the UI task to apply the position maps now due. */
void bindings_positions_post(void);
/* The engine's part: apply the drive dial, which also carries modes. UI task. */
void bindings_positions_apply_drive(void);

#endif
