#ifndef FM_STILL_DIFFUSION_H
#define FM_STILL_DIFFUSION_H

#include "fm_still_feature.h"

/* A diffusion filter over the picture (lib/mist), after the light pass, on
 * the generations with memory for it: FM_STILL_HAS_DIFFUSION is 1 there, and
 * the feature declares the pass:
 *     FM_STILL_DIFFUSION(mist, OWNER, latch, wanted);
 * and its latch answers with the look of a shot, numbered as lib/mist's
 * setting. */
typedef struct { int type, grade; } FM_StillDiffusionLook;

#ifndef FM_STILL_DIFFUSION_MEMORY_H
#include "target/fm_still_diffusion_memory.h"
#endif

#if FM_STILL_HAS_DIFFUSION
extern const FM_StillPass FM_StillDiffusionPass;

#define FM_STILL_DIFFUSION(name, feature, latched, want) \
    FM_STILL_PASS(name, feature, FM_LOOK_DIFFUSION, .pass = &FM_StillDiffusionPass, .latch = (latched), \
                  .wanted = (want), FM_STILL_DIFFUSION_MEMORY)

/* The user's settings after every change to them, from any task. */
void FM_StillDiffusionChosen(const FM_StillDiffusionLook *);
#endif

#endif
