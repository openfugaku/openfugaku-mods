#ifndef FM_STILL_LIGHT_LANES_H
#define FM_STILL_LIGHT_LANES_H

#include "fm_frame_crew.h"
#include "fm_halation_lanes.h"

/* The light pass on four cores (light_lanes.c), for a target with XPP_STILL_LIGHT_LANES. */

#define FM_STILL_LIGHT_LANE_TICKS 600u  /* 6 s: a part takes a fraction of one; after it the photo goes on without the lanes */

/* A faster drawer for the lit picture. The pass calls it on its own task, one shot at a time, once the light is settled:
 * open, step until it answers 0, close, column; the four cores draw what it leaves, and finished ends the shot. A shot
 * that ends early gets its close too, between two steps. Every function is due. */
struct FM_StillLightDrawer {
    unsigned int (*clock)(void);        /* microseconds, 0 without a clock */
    /* 1: step and close are due. 0: the four cores have the whole shot. `spare`: memory on a cache line that the drawer may
     * use until close, 0 bytes = none; the pass cleans it if a lane was lost. */
    int (*open)(struct FM_HaloLanes *, const struct FM_FrameCrewRows *, void *spare, unsigned int spare_bytes);
    int (*compares)(void);              /* the open shot is compared with the four cores: its steps take long */
    int (*step)(void);                  /* a part of the picture; 1 = there is more */
    unsigned int (*close)(void);        /* gives its memory back: the first tile row the cores have to draw, rows + 1 = none */
    unsigned int (*column)(void);       /* behind close: the first tile they have to draw in that tile row, 0 as a rule */
    int (*lost)(void);                  /* a crew did not finish at some point since power-on: nobody may draw on in that shot */
    void (*finished)(unsigned int microseconds);        /* the shot is drawn, in this time since its light was settled */
};

/* Once, while the camera starts, with one that stays. Without a drawer the four cores draw. */
void FM_StillLightLanes_setDrawer(const struct FM_StillLightDrawer *);

/* For a debugger or a test: what the lanes have done since power-on. */
struct FM_HaloLanesState {
    unsigned int shots;                 /* done by the lanes, checked ones included */
    unsigned int checked;               /* lit shots that compared equal */
    unsigned int refused;               /* shots left to the plain pass for want of a block or a thread */
    unsigned int bad;                   /* light cells or picture bytes that differed: the lanes are off */
    unsigned int stuck;                 /* a thread that did not finish or could not be removed: the lanes are off */
    unsigned int settle_milliseconds;   /* the last shot's, from its first settle to the light, chain rests included */
    unsigned int composite_milliseconds;
    unsigned int slept;                 /* ticks the last shot's threads gave away to camera threads */
    unsigned int dark;                  /* shots without a glow whose light compared equal */
    unsigned int light_us;              /* settle_milliseconds by the drawer's clock, 0 without one */
};
extern struct FM_HaloLanesState FM_halation_lanes;

#endif
