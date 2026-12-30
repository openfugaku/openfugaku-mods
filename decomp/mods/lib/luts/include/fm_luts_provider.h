#ifndef FM_LUTS_PROVIDER_H
#define FM_LUTS_PROVIDER_H

/* The platform operations the LUT engine asks of its provider (luts/xpp), and
 * the engine's bank queries the provider answers its own callers with.
 *
 * The engine owns the requests, the settings, the bank bookkeeping and the
 * prepared files. A bank is 1..FM_PREPARED_LUT_COUNT; 0 is none. The provider
 * owns what the camera's engine develops with: the recipe built from a bank's
 * prepared file, the base film the LUT stands on, and publishing a change. */

#include "fm_lv3d_product.h"

struct FM_FilmLiveRecipe;
struct film_user;
struct FM_FilmStillRecipe;
struct FM_LutLiveBase;

/* Camera state. Each is a plain read, safe on either core. */
int FM_LutsProvider_inRec(void);          /* the shooting screen */
int FM_LutsProvider_recIdle(void);        /* shooting screen, no capture under way */
int FM_LutsProvider_movieDrive(void);     /* the drive is set to movie */
int FM_LutsProvider_baseRange(void);      /* the D-RANGE the base is prepared for: 100 or 400 */
int FM_LutsProvider_baseFilmSelected(void);
int FM_LutsProvider_liveBaseFilm(void);   /* live view develops with the base film */

/* Put the base film in effect for stills. */
void FM_LutsProvider_selectBaseFilm(void);
/* After selectBaseFilm: publish the setting as a row apply does. */
void FM_LutsProvider_publishFilmChange(void);
/* The LUT replaces any added film choice. */
void FM_LutsProvider_clearFilmChoice(void);
/* Live view must build its development again (the LUT in effect changed). */
void FM_LutsProvider_refreshLive(void);

/* The recipe of a bank, from its prepared file. */
void FM_LutsProvider_buildRecipe(int bank, const struct film_user *parsed,
                                 const struct FM_FilmStillRecipe *still);
/* 1 when the bank's recipe is the base development alone, so the live
 * companion may use the still path's matrix, curves and nodes. */
int FM_LutsProvider_plainRecipe(int bank);
/* The bank recipe's matrix and tone points into a live companion base. */
void FM_LutsProvider_recipeBase(int bank, struct FM_LutLiveBase *base);
/* The live revision publishing this base now, or 0. */
unsigned int FM_LutsProvider_matchingNeutral(const struct FM_LutLiveBase *base);

/* Engine queries for the provider's recipe API. */
/* The bank stills or live view develop with now, or 0. stored_base: the
 * stored film is the base film. */
int FM_LutEngine_developBank(int stored_base, int still);
int FM_LutEngine_conversionBank(unsigned int fingerprint);
unsigned int FM_LutEngine_bankFingerprint(int bank);
/* Live view built the bank's recipe: its preview is shown. */
void FM_LutEngine_bankBuilt(int bank);
/* A stock row apply of the film or of D-RANGE. */
void FM_LutEngine_filmApplied(void);
void FM_LutEngine_rangeApplied(void);
/* The current custom setting was stored into slot, or slot was recalled. */
void FM_LutEngine_slotStored(int slot);
void FM_LutEngine_recallSlot(unsigned int slot);
int FM_LutEngine_liveSnapshot(struct FM_FilmLiveRecipe *);
/* The selected live companion's base while its neutral revision is current. */
int FM_LutEngine_neutralSnapshot(unsigned int revision, struct FM_LutLiveBase *);

#endif
