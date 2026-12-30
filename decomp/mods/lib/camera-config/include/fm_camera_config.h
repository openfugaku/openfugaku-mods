#ifndef FM_CAMERA_CONFIG_H
#define FM_CAMERA_CONFIG_H

#include <stdint.h>

/* Stock's configuration values: single bytes at an offset into the camera's
 * configuration block (CFGDATA). What a value means belongs to the feature
 * that uses it. */

/* The value as stock reads it now. */
uint8_t FM_CameraConfig_read(uint32_t offset);

/* Set the value in the running camera only: nothing is saved, so the camera
 * starts with its stored value again after power-off. */
void FM_CameraConfig_set(uint32_t offset, uint8_t value);

/* Apply a byte, saving a changed value only on bodies that allow it.
 * A RAM-only write never enters the storage driver. */
int FM_CameraConfig_canSave(void);
void FM_CameraConfig_apply(uint32_t offset, uint8_t value);

/* The value last applied. It differs from what stock reads while a body holds
 * the change back until stock is done with the old value. */
uint8_t FM_CameraConfig_applied(uint32_t offset);

#endif
