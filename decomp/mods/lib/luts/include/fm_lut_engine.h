#ifndef FM_LUT_ENGINE_H
#define FM_LUT_ENGINE_H

/* Include this provider header from a feature that uses the LUT engine. */
#include "lut_engine.h"

struct lut_entry;
int FM_LutEngine_entryBase(const struct lut_entry *entry);
/* The base for development D-RANGE `dr` (100, 200 or 400) percent, the way REC chooses it. */
int FM_LutEngine_entryBaseAt(const struct lut_entry *entry, int dr);

/* PLAY RAW CONVERSION: load a catalog LUT's prepared pair into a bank used only
 * by the conversion. It changes no LUT settings, active/held choice or slots, and
 * never uses the REC active pair's bank. Returns a request token, or 0 when refused. */
unsigned int FM_LutEngine_conversionRequest(const char *path, int dr);
/* 0 while loading, 1 when ready (and *fingerprint set), -1 when refused or failed. */
int FM_LutEngine_conversionStatus(unsigned int token, unsigned int *fingerprint);
/* Cancel a pending request and drop the PLAY conversion bank from conversion lookup. */
void FM_LutEngine_conversionCancel(void);
void FM_LutEngine_registerPreview(void (*start)(void));
int FM_LutEngine_previewFull(void);
int FM_LutEngine_setPreviewFull(int full);
int FM_LutEngine_stillMax(void);
int FM_LutEngine_setStillMax(int max);
/* LUT opacity: FM_LUT_OPACITY_MIN..100 in 5% steps (default 100). Per-LUT overrides are saved
 * in SETTINGS.JSN; C1..C7 slots save/recall their own opacity. */
enum { FM_LUT_OPACITY_MIN = 5 };
unsigned int FM_LutEngine_opacity(void);
/* RAW CONVERSION only: while nonzero, the still conversion path uses this
 * opacity instead of the global effective one; 0 clears it. Shooting and live
 * view never see it. A value that would return 0 is never given to the still path. */
void FM_LutEngine_setConversionOpacity(unsigned int percent);
unsigned int FM_LutEngine_opacityForPath(const char *path);
void FM_LutEngine_previewOpacity(unsigned int percent);
int FM_LutEngine_setOpacity(const char *path, unsigned int percent);
int FM_LutEngine_previewHasData(const struct lut_entry *entry);

/* Temporarily show stock live color while the film strip previews a film. */
void FM_LutEngine_previewStock(int enabled);

/* Restore the LUT for a committed stock slot or a recipe pinned to it. */
void FM_LutEngine_recallSlot(unsigned int slot);

#endif
