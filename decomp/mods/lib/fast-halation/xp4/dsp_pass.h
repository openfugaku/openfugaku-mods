/* The drawing of a lit HALATION shot on the DSP, beside fast Clarity (dsp/hd_draw.h draws, lib/fast-clarity's slot 12 runs
 * it): the drawer of the light pass (still-passes/xpp/light-lanes). What it does not take, or not to the end, is left to the
 * four cores: close names the first tile row still to do, FM_HaloDsp_column the first tile in it. */
#ifndef FM_HALATION_DSP_PASS_H
#define FM_HALATION_DSP_PASS_H

#include "fm_frame_crew.h"
#include "fm_halation_lanes.h"
#include "../include/fm_fast_halation.h"

/* Memory: up to this many slots of the image pool, each asked for without waiting and given back in close. With the lanes'
 * block they are the pool's four records, so the pool never lends more than those. None below slot 58 of the bank's 0..73:
 * the pictures of the next photos start at its low end and must find the places they have without us. With Clarity one photo
 * reaches up to slot 35 and a second in work up to 45; pool 0x2e, the camera's RAW development, ends in slot 56. The camera's
 * coded files come from the top as our slots do, and take the next free place. Slot 58 is what four blocks of ours need when
 * MATTE's canvas for a larger file (eleven slots) has 63..73 and Focal's frame buffers have 62. Below it the cores draw.
 * What the lanes leave free of their own slot is used, too. All that is for the copies of the shots that are compared; the
 * others need one slot. */
#define FM_HALATION_DSP_ROOMS 3u
#define FM_HALATION_DSP_ROOM_LOW 0x35E3A000u
#ifndef FM_HALATION_DSP_WAIT
#define FM_HALATION_DSP_WAIT 100u       /* milliseconds a job may wait for the DSP: four cores need 310 for the whole drawing */
#endif

/* 1 s: how long the lanes may take for a part beside a job of ours, where one takes some 30 ms and others may be waiting for the
 * DSP. FM_STILL_LIGHT_LANE_TICKS otherwise. */
#define FM_HALATION_DSP_LANE_TICKS 100u

unsigned int FM_HaloDsp_clock(void);    /* microseconds */
/* 1: step and close are due. 0: the four cores have the whole shot; FM_halation_dsp.why says why.
 * `spare`: memory on a cache line that the DSP may use until close, 0 bytes = none; the owner cleans it if a lane was lost. */
int FM_HaloDsp_open(struct FM_HaloLanes *, const struct FM_FrameCrewRows *, void *spare, unsigned int spare_bytes);
int FM_HaloDsp_step(void);              /* a stage; 1 = there is more */
int FM_HaloDsp_compares(void);          /* the open shot is compared with the four cores: its stages take long */
/* Gives the memory back. The first tile row the cores have to draw. After a crew that did not finish the memory is kept. */
unsigned int FM_HaloDsp_close(void);
unsigned int FM_HaloDsp_column(void);   /* behind close: the first tile the cores have to draw in that tile row, 0 as a rule */
int FM_HaloDsp_lost(void);              /* the crew did not finish at some point since power-on: nobody may draw on in that shot, and none is opened again */
void FM_HaloDsp_finished(unsigned int microseconds);        /* the shot is drawn */

#endif
