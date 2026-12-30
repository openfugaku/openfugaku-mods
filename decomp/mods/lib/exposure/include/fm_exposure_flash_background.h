/* How a still lit by flash is taken: how bright the background is, and how the
 * camera focuses on the people in front of it. The flash lights them at the
 * exposure the camera meters for it.
 * It applies only while a metered flash is ready to fire. Movies and pictures
 * without flash stay as stock takes them. No stock setting is written: the
 * owner's settings come back when the answer is off. */
#ifndef FM_EXPOSURE_FLASH_BACKGROUND_H
#define FM_EXPOSURE_FLASH_BACKGROUND_H

#include "fm_flash_balance.h"

/* Called on stock's exposure task each time the camera takes over its settings,
 * so answer from state already held. */
typedef struct FM_FlashStill (*FM_Exposure_FlashBackgroundQuery)(void);

/* Ask `query` from now on. Call once, at startup. */
void FM_Exposure_setFlashBackgroundQuery(FM_Exposure_FlashBackgroundQuery query);

/* The answer has changed: use it now rather than at the owner's next setting.
 * On the menu's task, after a choice is applied. */
void FM_Exposure_flashBackgroundChanged(void);

#endif
