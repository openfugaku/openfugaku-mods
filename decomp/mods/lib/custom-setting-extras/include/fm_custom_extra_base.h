/* BASE of SELECT CUSTOM SETTING for the registered values, as stock keeps its own settings for it:
 * the values of when BASE was left, and since then every value the user changed while C1..C7 was
 * held. What a recall changes is never BASE's. UI task only. */
#ifndef FM_CUSTOM_EXTRA_BASE_H
#define FM_CUSTOM_EXTRA_BASE_H

#include "fm_custom_extra.h"

#include <stdbool.h>

/* A registered value's live value, through its record (read, write) or get and set. */
int FM_CustomExtraRead(const struct FM_CustomExtra *extra);
void FM_CustomExtraWrite(const struct FM_CustomExtra *extra, int value);

/* Before a recall, or work that belongs to one, changes the live values. leaving: BASE is held. */
void FM_CustomExtraBaseKeep(const struct FM_CustomExtra *const *extras, unsigned int count, bool leaving);
/* After it: the live values are slot's, and the user has changed none. */
void FM_CustomExtraBaseRecalled(const struct FM_CustomExtra *const *extras, unsigned int count, int slot);
/* The user chose a stock setting: the values that stand on it are the user's choice too, even when
 * they read as before (a whole step ends a half step that the recalled setting did not have). */
void FM_CustomExtraBaseChosen(const struct FM_CustomExtra *const *extras, unsigned int count, unsigned int property);
/* BASE was selected and stock has its settings back. False when BASE was never left. */
bool FM_CustomExtraBaseReturn(const struct FM_CustomExtra *const *extras, unsigned int count);
/* Stock's custom setting page loads its slot into the live settings and puts the camera's back when it
 * closes: Opening keeps the live values before that, Return brings them back, and does nothing before the
 * first Opening. */
void FM_CustomExtraEditOpening(const struct FM_CustomExtra *const *extras, unsigned int count);
void FM_CustomExtraEditReturn(const struct FM_CustomExtra *const *extras, unsigned int count);
/* FM_CustomExtras_finishRecall. */
bool FM_CustomExtraBaseFinish(const struct FM_CustomExtra *const *extras, unsigned int count, int slot,
    void (*work)(void));

#endif
