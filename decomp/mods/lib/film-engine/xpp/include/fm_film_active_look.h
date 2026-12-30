#ifndef FM_FILM_ACTIVE_LOOK_H
#define FM_FILM_ACTIVE_LOOK_H

#include "fm_film_recipe.h"
#include <stdint.h>

/* Shooting-runtime owner of the Active Look (Layer 2 GRADE: RGB CURVES, COLOR MIX, COLOR GRADING).
 * - Committed Active Look persists across editor close and is snapshotted per-shot at shutter press.
 * - Optional Preview Override is used only while the live editor is open (for slider tweaks and AF-L bypass).
 * - Pool storage is lazily heap-allocated via x70_malloc on first non-neutral look to keep located-1 .bss minimal. */

/* Set or clear (NULL / neutral) the committed Active Look. UI task. */
void FM_FilmActiveLook_set(const struct FM_FilmGrade *look);

/* Compile compact 48-byte grade params directly into the committed Active Look pool (zero stack/bss overhead). */
void FM_FilmActiveLook_setParams(const struct FM_FilmLookParams *params);

/* Set a temporary live-view preview override (NULL = bypassed/neutral preview, e.g. AF-L). UI task. */
void FM_FilmActiveLook_setPreview(const struct FM_FilmGrade *look);

/* End the temporary preview override so live view returns to the committed Active Look. UI task. */
void FM_FilmActiveLook_clearPreview(void);

/* 1 if the committed Active Look is non-neutral (for HUD indicator). Safe from any task. */
int FM_FilmActiveLook_isActive(void);

/* Lock-free snapshot token of the current committed Active Look for a still shot (0 = neutral).
 * Token encodes generation + ring slot so a stale/overwritten slot resolves to NULL. */
uint32_t FM_FilmActiveLook_snapshot(void);

/* Resolve a previously snapshotted token to its immutable FM_FilmLook, or NULL if neutral/expired. */
const struct FM_FilmGrade *FM_FilmActiveLook_resolve(uint32_t token);

/* Current look for live view (preview override if active, otherwise committed Active Look; NULL = neutral). */
const struct FM_FilmGrade *FM_FilmActiveLook_live(void);

#endif
