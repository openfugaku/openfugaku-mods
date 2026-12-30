#ifndef XPP_STILL_LIGHT_H
#define XPP_STILL_LIGHT_H

#include "target/fm_still_link.h"
#include "target/fm_still_light_memory.h"
#include "../../include/fm_still_light.h"
#include "x70_halation_light.h"
#include "xpp_conversion_cache.h"      /* XPP_STILL_RAW_EDITOR, for FM_XppLightShot */

#ifndef FM_HALATION_FRAME_WIDTH
#define FM_HALATION_FRAME_WIDTH 6000u      /* the X100F frame; a target header may set its own */
#endif

/* The body's light: lib/halation's own, or the glow. */
#define FM_XPP_LIGHT (FM_STILL_LIGHT_GLOW ? &x70_halo_light_glow : &x70_halo_light_own)

/* The tables for a look, held until unpinned, or NULL when they are not ready. */
struct x70_halo_tables *FM_XppLightPin(const FM_StillLightLook *);
void FM_XppLightUnpin(void);

/* Cell size and spread scale (Q8) for a window whose cell planes fit the
 * effect arena: 0, or -22 when no cell up to 64 pixels does. */
int FM_XppStillCells(unsigned int width, unsigned int height, unsigned int *cell, unsigned int *scale);

/* The pass's state for a shot (light.c). */
typedef struct {
    struct x70_halo_tables *tables;
    unsigned int extracted, mask_step, next_tile, height;
    int failure;
    bool begun, geometry_ready;
#if defined(XPP_STILL_RAW_EDITOR)
    bool measured;
#endif
} FM_XppLightShot;

/* The last shot, for the checks (light.c says what they hold). */
extern volatile unsigned int halation_shots, halation_last_status, halation_last_lit, halation_cell, halation_scale;

/* XPP_STILL_LIGHT_LANES (a target fact): the body draws the light on four
 * cores, light-lanes/ defines its FM_StillLightPass, and light.c's pass is
 * what that one falls back to, under a name of its own. */
#ifdef XPP_STILL_LIGHT_LANES
#define FM_XPP_LIGHT_PASS FM_XppLightPlainPass
extern const FM_StillPass FM_XppLightPlainPass;
/* A shot's cells and scale into its tables, halation_cell and halation_scale,
 * before any row is read: 0, or the status that refuses it. */
int FM_XppLight_geometry(FM_XppLightShot *, const struct x70_halo_raster *);
/* The cell light the plain pass has settled on. */
const unsigned short *FM_XppLight_cells(void);
#else
#define FM_XPP_LIGHT_PASS FM_StillLightPass
#endif

#endif
