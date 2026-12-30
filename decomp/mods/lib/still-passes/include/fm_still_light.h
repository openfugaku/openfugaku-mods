#ifndef FM_STILL_LIGHT_H
#define FM_STILL_LIGHT_H

#include "fm_still_feature.h"

/* The glow around light sources (lib/halation), which each generation
 * traverses in its own way: on EXR II core 1 takes half the extraction, the
 * spreads and bands of the composite; X-Processor Pro and 4 work in time
 * slices in the shared effect arena; X-Processor 5 leases one workspace. The
 * feature declares the pass:
 *     FM_STILL_LIGHT(halation, FM_FEATURE_KEY, latch, wanted);
 * and its latch answers with the look of a shot. */
typedef struct {
    /* As lib/halation's setting numbers them (x70_halation_setting.h). Where
     * FM_STILL_LIGHT_DISCS is 1, a strength past the last of them is a red
     * disc: light, medium, strong. */
    int strength, color, size;
    /* The faster composite, on a kernel that has one. */
    bool fast;
} FM_StillLightLook;

extern const FM_StillPass FM_StillLightPass;

#define FM_STILL_LIGHT(name, feature, latched, want) \
    FM_STILL_PASS(name, feature, FM_LOOK_LIGHT, .pass = &FM_StillLightPass, .latch = (latched), .wanted = (want), \
                  FM_STILL_LIGHT_MEMORY); \
    FM_STILL_LIGHT_ALSO(name, feature, latched)

/* The user's settings after every change to them, from any task: a
 * generation that keeps tables between shots builds or returns them here. */
void FM_StillLightChosen(const FM_StillLightLook *);

/* Whether shots go without the glow until the camera restarts or a stalled
 * core returns. */
bool FM_StillLightPaused(void);

/* FM_STILL_LIGHT_MEMORY and FM_STILL_LIGHT_ALSO: what the generation adds to
 * the declaration. FM_STILL_LIGHT_DISCS: 1 when it draws the red discs.
 * FM_STILL_LIGHT_GLOW: 1 where the light is lib/halation's glow, which draws
 * SOURCE and ULTRA too, and ULTRA strength as STRONG. */
#ifndef FM_STILL_LIGHT_MEMORY_H
#include "target/fm_still_light_memory.h"
#endif

#endif
