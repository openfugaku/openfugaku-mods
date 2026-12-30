#ifndef FM_LIVE_EFFECTS_H
#define FM_LIVE_EFFECTS_H

#include "x70_color_chrome.h"
#include "x70_tone_fx.h"

struct FM_FilmGrade;

#define FM_LIVE_EFFECTS_NODES (17u * 17u * 17u)
#define FM_LIVE_EFFECTS_TAG   0x00080000u

/* Compose a 17^3 RGB->YCbCr delta LUT in `nodes` from:
 *   1. `base_nodes` (ported film sRGB residual table, or NULL for identity)
 *   2. `chrome` (prepared Color Chrome / FX Blue tables, or NULL)
 *   3. `tone` (prepared position-free Tone Effects tables, or NULL)
 *   4. `look` (the live editor's curves, mix and grading, or NULL)
 * Runs in the exact still-pass order: film-table (60) -> color-chrome (100) -> tone (120). */
void FM_LiveEffects_compose(unsigned int nodes[FM_LIVE_EFFECTS_NODES],
                            const unsigned int *base_nodes,
                            const struct x70_chrome_tables *chrome,
                            const struct x70_tone_tables *tone,
                            const struct FM_FilmGrade *look);

/* Product interface used as fallback by lib/luts when no custom LUT is streaming. */
unsigned int FM_LiveEffects_request(unsigned int *neutral_revision);
const unsigned int *FM_LiveEffects_pin(unsigned int revision);
void FM_LiveEffects_unpin(void);

/* Nonzero while the composed table is the editor's look and goes before the LUT's own. */
int FM_LiveEffects_overLut(void);

/* Wake the background composer when any film/effect setting changes. */
void FM_LiveEffects_notify(void);

/* Nonzero while live view composes the effects at all: the menu's switch, or the editor's look. */
int FM_LiveEffects_composes(void);

/* Nonzero when the live image shows the setting of the menu row `identity`. */
int FM_LiveEffects_showsRow(const char *identity);

#endif
