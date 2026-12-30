#ifndef FM_X70_EFFECT_ARENA_LAYOUT_H
#define FM_X70_EFFECT_ARENA_LAYOUT_H

/* One layout for every body that builds the arena (its wiring profile entry):
 * rows of pitch 9888, the 4896 x 3264 still plane; effect_arena.c refuses a
 * body whose plane is wider. The row-local passes' slices first and
 * disjoint, so their reservation is no larger than the last of them;
 * HALATION's per-shot memory covers the arena, with its core-1 outputs at the
 * end. CLARITY shares HALATION's core-1 outputs. */

/* COLOR CHROME's core-1 double buffer of 1-row bands, NEGATIVE's, then GRAIN
 * EFFECT's of 8-row bands: the small slices first, so a reservation for one
 * of them fits the small spare-memory gap the UI's toolkit leaves. */
#define X70_EFFECT_CHROME_OFFSET 0u
#define X70_EFFECT_CHROME_BYTES (2u * 9888u)
#define X70_EFFECT_NEGATIVE_OFFSET (X70_EFFECT_CHROME_OFFSET + X70_EFFECT_CHROME_BYTES)
#define X70_EFFECT_NEGATIVE_BYTES (2u * 9888u)
#define X70_EFFECT_GRAIN_OFFSET (X70_EFFECT_NEGATIVE_OFFSET + X70_EFFECT_NEGATIVE_BYTES)
#define X70_EFFECT_GRAIN_BYTES (2u * 8u * 9888u)

/* HALATION (halation/halation.c): reduced planes of 306 x 204 cells rounded up
 * to whole lines, each core's 2 x 306 accumulators rounded up to whole lines,
 * and 306 column sums. CPU0's accumulators, planes 2 and 3 and the column
 * sums come first, sharing the row-local slices (one pass at a time on CPU0);
 * core 1's outputs (planes 0 and 1, its accumulators) follow at the end of
 * the slice, clear of every row-local slice. */
#define X70_EFFECT_HALO_PLANE_BYTES (((306u * 204u + 15u) & ~15u) * 2u)
#define X70_EFFECT_HALO_ACCUMULATOR_BYTES (((2u * 306u + 7u) & ~7u) * 4u)
#define X70_EFFECT_HALO_COLUMNS_BYTES (306u * 4u)
#define X70_EFFECT_HALO_OFFSET 0u
#define X70_EFFECT_HALO_CPU0_BYTES (X70_EFFECT_HALO_ACCUMULATOR_BYTES + \
                                    2u * X70_EFFECT_HALO_PLANE_BYTES + X70_EFFECT_HALO_COLUMNS_BYTES)
#define X70_EFFECT_HALO_CORE1_OFFSET \
    ((X70_EFFECT_HALO_CPU0_BYTES + X70_EFFECT_ARENA_LINE - 1) & ~(X70_EFFECT_ARENA_LINE - 1))
#define X70_EFFECT_HALO_CORE1_BYTES (2u * X70_EFFECT_HALO_PLANE_BYTES + X70_EFFECT_HALO_ACCUMULATOR_BYTES)
/* Core 1's mask spreads (the halo, then the red in place in plane 0): their extra plane and column sums,
 * held only during the shot, after its outputs, so everything core 1 writes is one range. */
#define X70_EFFECT_HALO_SPREAD_OFFSET (X70_EFFECT_HALO_CORE1_OFFSET + X70_EFFECT_HALO_CORE1_BYTES)
#define X70_EFFECT_HALO_SPREAD_BYTES (X70_EFFECT_HALO_PLANE_BYTES + \
    ((X70_EFFECT_HALO_COLUMNS_BYTES + X70_EFFECT_ARENA_LINE - 1) & ~(X70_EFFECT_ARENA_LINE - 1)))
#define X70_EFFECT_HALO_BYTES (X70_EFFECT_HALO_SPREAD_OFFSET + X70_EFFECT_HALO_SPREAD_BYTES)

/* CLARITY's memory (shot, scratch, core 1's bands and cell means) shares HALATION's core-1
 * outputs: a stalled halation job quarantines CLARITY's take. */
#define X70_EFFECT_CLARITY_OFFSET X70_EFFECT_HALO_CORE1_OFFSET
#define X70_EFFECT_CLARITY_BYTES 174464u

/* The fused traversal's core-1 double buffer of 2-row bands (lib/still-passes/exr2/workers),
 * at the start: its members (COLOR CHROME, NEGATIVE, GRAIN EFFECT, CLARITY)
 * do not use their own band buffers while it runs, and it ends before
 * CLARITY's shot memory and HALATION's core-1 outputs. HALATION is never a
 * member. */
#define X70_EFFECT_FUSED_BAND_ROWS 2u
#define X70_EFFECT_FUSED_OFFSET 0u
#define X70_EFFECT_FUSED_BYTES (2u * X70_EFFECT_FUSED_BAND_ROWS * 9888u)

#define X70_EFFECT_ARENA_BYTES X70_EFFECT_HALO_BYTES

_Static_assert(X70_EFFECT_CHROME_OFFSET + X70_EFFECT_CHROME_BYTES <= X70_EFFECT_NEGATIVE_OFFSET,
               "COLOR CHROME and NEGATIVE are disjoint");
_Static_assert(X70_EFFECT_NEGATIVE_OFFSET + X70_EFFECT_NEGATIVE_BYTES <= X70_EFFECT_GRAIN_OFFSET,
               "NEGATIVE and GRAIN EFFECT are disjoint");
_Static_assert(X70_EFFECT_GRAIN_OFFSET + X70_EFFECT_GRAIN_BYTES <= X70_EFFECT_HALO_CORE1_OFFSET,
               "the row-local slices end before HALATION's core-1 outputs");
_Static_assert(X70_EFFECT_FUSED_OFFSET + X70_EFFECT_FUSED_BYTES <= X70_EFFECT_HALO_CORE1_OFFSET,
               "the fused slice ends before HALATION's core-1 outputs: no larger arena");
_Static_assert(X70_EFFECT_HALO_CPU0_BYTES <= X70_EFFECT_HALO_CORE1_OFFSET,
               "HALATION's CPU0 parts end before its core-1 outputs");
_Static_assert(X70_EFFECT_CLARITY_OFFSET + X70_EFFECT_CLARITY_BYTES <= X70_EFFECT_ARENA_BYTES,
               "CLARITY shares HALATION's core-1 outputs inside the arena");
_Static_assert(X70_EFFECT_HALO_PLANE_BYTES % X70_EFFECT_ARENA_LINE == 0 &&
               X70_EFFECT_HALO_ACCUMULATOR_BYTES % X70_EFFECT_ARENA_LINE == 0,
               "HALATION's planes and accumulators are whole lines: the cores never share one");
_Static_assert(X70_EFFECT_GRAIN_OFFSET % X70_EFFECT_ARENA_LINE == 0 &&
               X70_EFFECT_CHROME_OFFSET % X70_EFFECT_ARENA_LINE == 0 &&
               X70_EFFECT_NEGATIVE_OFFSET % X70_EFFECT_ARENA_LINE == 0 &&
               X70_EFFECT_HALO_CORE1_OFFSET % X70_EFFECT_ARENA_LINE == 0 &&
               X70_EFFECT_CLARITY_OFFSET % X70_EFFECT_ARENA_LINE == 0,
               "slices start on a line");
_Static_assert(X70_EFFECT_ARENA_BYTES % X70_EFFECT_ARENA_LINE == 0, "the arena ends on a line");

/* SMOOTH SKIN EFFECT, a pass of its own (never in a fused group), so its
 * slice may cover the others': its split sequential stage (lib/still-passes)
 * walks the raster on both cores, so it holds one walk's band state and rings
 * twice (lib/smooth-skin; sizeof(struct SmoothWork) to a line in
 * smooth-skin/still_pass.c) and then the 19 original rows below the split that
 * CPU0's walk writes first and core 1's walk still reads. FM_StillExr2Take
 * hands it this slice. */
#define X70_EFFECT_SMOOTH_SKIN_OFFSET 0u
#define X70_EFFECT_SMOOTH_SKIN_BYTES 95584u    /* one walk's band state and rings, to a line */
#define X70_EFFECT_SMOOTH_SKIN_EDGE_OFFSET (X70_EFFECT_SMOOTH_SKIN_OFFSET + 2u * X70_EFFECT_SMOOTH_SKIN_BYTES)
#define X70_EFFECT_SMOOTH_SKIN_EDGE_BYTES (19u * 2u * 4896u)
#define X70_EFFECT_SMOOTH_SKIN_ALL_BYTES (X70_EFFECT_SMOOTH_SKIN_EDGE_OFFSET + X70_EFFECT_SMOOTH_SKIN_EDGE_BYTES)
_Static_assert(X70_EFFECT_SMOOTH_SKIN_OFFSET + X70_EFFECT_SMOOTH_SKIN_BYTES <= X70_EFFECT_HALO_CORE1_OFFSET,
               "SMOOTH SKIN's first walk ends before HALATION's core-1 outputs");
_Static_assert(X70_EFFECT_SMOOTH_SKIN_OFFSET + X70_EFFECT_SMOOTH_SKIN_ALL_BYTES <= X70_EFFECT_ARENA_BYTES &&
               X70_EFFECT_SMOOTH_SKIN_EDGE_OFFSET % X70_EFFECT_ARENA_LINE == 0 &&
               X70_EFFECT_SMOOTH_SKIN_EDGE_BYTES % X70_EFFECT_ARENA_LINE == 0,
               "SMOOTH SKIN's two walks and edge rows are inside the arena, the edge on its own lines");

/* COLOR SPACE Adobe RGB (lib/color-space): a direction's tables each. To Adobe RGB, read by the last pass, follows
 * SMOOTH SKIN's, GRAIN's and the fused group's slices, disjoint from every slice a fused group holds. To sRGB, read only inside COLOR CHROME's
 * stage, which never shares a group with CLARITY and runs before CLARITY's take, opens HALATION's core-1 outputs. */
#define X70_EFFECT_COLOR_SPACE_TABLE_BYTES 24608u
#define X70_EFFECT_END_MAX(a, b) ((a) > (b) ? (a) : (b))
#define X70_EFFECT_COLOR_SPACE_TO_ADOBE_RGB_OFFSET                                                                  \
    ((X70_EFFECT_END_MAX(X70_EFFECT_SMOOTH_SKIN_OFFSET + X70_EFFECT_SMOOTH_SKIN_BYTES,                              \
                         X70_EFFECT_END_MAX(X70_EFFECT_GRAIN_OFFSET + X70_EFFECT_GRAIN_BYTES,                       \
                                            X70_EFFECT_FUSED_OFFSET + X70_EFFECT_FUSED_BYTES)) +                    \
      X70_EFFECT_ARENA_LINE - 1) & ~(X70_EFFECT_ARENA_LINE - 1))
#define X70_EFFECT_COLOR_SPACE_TO_SRGB_OFFSET X70_EFFECT_HALO_CORE1_OFFSET
_Static_assert(X70_EFFECT_COLOR_SPACE_TO_ADOBE_RGB_OFFSET >= X70_EFFECT_GRAIN_OFFSET + X70_EFFECT_GRAIN_BYTES &&
               X70_EFFECT_COLOR_SPACE_TO_ADOBE_RGB_OFFSET >= X70_EFFECT_FUSED_OFFSET + X70_EFFECT_FUSED_BYTES &&
               X70_EFFECT_COLOR_SPACE_TO_ADOBE_RGB_OFFSET + X70_EFFECT_COLOR_SPACE_TABLE_BYTES <=
               X70_EFFECT_HALO_CORE1_OFFSET &&
               X70_EFFECT_COLOR_SPACE_TO_SRGB_OFFSET + X70_EFFECT_COLOR_SPACE_TABLE_BYTES <= X70_EFFECT_ARENA_BYTES &&
               X70_EFFECT_COLOR_SPACE_TABLE_BYTES % X70_EFFECT_ARENA_LINE == 0,
               "the color-space tables are disjoint from the row-local slices and inside the arena");

/* COLOR CHROME on a stock film at Adobe RGB: each core's row scratch (the pairs' sRGB form, the law's output and the
 * changed pairs' positions, 10 bytes a pair), after the to-sRGB tables, which only COLOR CHROME's stage reads with
 * it. */
#define X70_EFFECT_CHROME_SPACE_LANE_BYTES (((9888u / 4u * 10u) + 31u) & ~31u)
#define X70_EFFECT_CHROME_SPACE_OFFSET (X70_EFFECT_COLOR_SPACE_TO_SRGB_OFFSET + X70_EFFECT_COLOR_SPACE_TABLE_BYTES)
#define X70_EFFECT_CHROME_SPACE_BYTES (2u * X70_EFFECT_CHROME_SPACE_LANE_BYTES)
_Static_assert(X70_EFFECT_CHROME_SPACE_OFFSET + X70_EFFECT_CHROME_SPACE_BYTES <= X70_EFFECT_ARENA_BYTES &&
               X70_EFFECT_CHROME_SPACE_OFFSET % X70_EFFECT_ARENA_LINE == 0,
               "COLOR CHROME's Adobe RGB row scratch is inside the arena, on whole lines");

#endif
