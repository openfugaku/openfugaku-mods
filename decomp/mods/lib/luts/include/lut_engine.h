/* lib/luts engine: LUT as the FILM SIMULATION choice.
 *
 * A LUT replaces the film simulation; it is never combined with one. While a
 * LUT is active the stock film setting holds the base the engine chooses (as
 * card films hold PROVIA), the still path develops with the LUT's prepared
 * recipe and any 17^3 companion, and the I.Q. settings that would act on the look are
 * locked. The base follows D-RANGE: DR100/DR200 use the LUT's DR100 recipe,
 * DR400 its DR400 recipe. A LUT with one base uses it at every D-RANGE.
 *
 * "Held" is the LUT the LUT entry stands for: the active one, or the last one
 * chosen while a film is active. Selection, held LUT and per-custom-slot LUTs
 * persist in FUJIMOD/SETTINGS.JSN, never in flash. All functions run on the
 * UI task and never block on card I/O. */
#ifndef LUT_ENGINE_H
#define LUT_ENGINE_H

int lut_engine_active(void);                /* 1 when FILM SIMULATION is LUT */
const char *lut_engine_held(void);          /* catalog path, "" when none yet */

/* Picker focus preview over live view. 0: started (not shown yet),
 * 1: shown, <0: refused (not READY, busy). End restores the held state. */
int lut_engine_preview(const char *path);
int lut_engine_preview_shown(void);
void lut_engine_preview_end(void);

int lut_engine_apply(const char *path);     /* choose LUT as FILM SIMULATION; 0 on success */
void lut_engine_leave(void);                /* a film was chosen: LUT inactive, held kept */

/* 1 when the active LUT locks this I.Q. row (enum lut_engine_row). */
enum lut_engine_row {
    LUT_ROW_COLOR, LUT_ROW_COLOR_CHROME, LUT_ROW_COLOR_CHROME_BLUE,
    LUT_ROW_MONOCHROMATIC, LUT_ROW_HIGHLIGHT_TONE, LUT_ROW_SHADOW_TONE,
};
int lut_engine_locks(enum lut_engine_row row);
int lut_engine_base_dr(void);               /* 100 or 400, from the current D-RANGE */

/* Custom settings C1-C7 (slot 0..6): the LUT stored with the slot, "" for none. */
const char *lut_engine_slot(unsigned int slot);

#endif
