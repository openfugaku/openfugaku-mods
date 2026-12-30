/* The host's step that found stock's `ui` queue full. A refusal for a full queue (-5) or for every post slot taken
 * (-16) is not an error: the one step waits here and is posted again from the next retry point. Any other refusal is
 * a real failure and is returned. The host keeps a held step counted as posted. The glyph job waits in glyph_post.c. */
#ifndef FM_FOCAL_HOST_HELD_STEP_H
#define FM_FOCAL_HOST_HELD_STEP_H

/* 0 when posted or held for a retry; the refusal code when the post itself is broken, or when another callback is
 * held already. */
int FM_FocalHostXp4_postStep(void (*step)(void));
/* Any task: post the held step again. */
void FM_FocalHostXp4_postHeldStep(void);

#endif
