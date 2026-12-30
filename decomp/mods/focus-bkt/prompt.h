#ifndef FOCUS_BKT_PROMPT_H
#define FOCUS_BKT_PROMPT_H

/* Any task. The guide's screen on the shooting display: 1 set START, 2 set
 * END (AUTO only), 3 READY, 0 none. */
void FocusBkt_showPrompt(int step);

/* Any task. The frames a running series has left to shoot, drawn over any
 * prompt; 0 clears it. */
void FocusBkt_showLeft(int frames);

/* Whether FOCUS BKT is the DRIVE choice now, whatever the focus mode. */
int FocusBkt_active(void);

/* UILIB task, while FOCUS FARTHEST or READY is drawn. The series a press takes
 * from where the lens is now: its FRAMES, and its STEP on the STEP row's scale.
 * 0 while the lens gives no position. */
int FocusBkt_plan(int *frames, int *step);

#endif
