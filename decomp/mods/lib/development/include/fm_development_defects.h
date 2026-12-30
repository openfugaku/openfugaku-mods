#ifndef FM_DEVELOPMENT_DEFECTS_H
#define FM_DEVELOPMENT_DEFECTS_H

#include <stdbool.h>

/* Further defect pixels of the sensor, repaired in every still (RAW and
 * JPEG) by the camera's own defect unit after the factory's list. The
 * factory's list and its calibration are only read. Provisional: EXR II
 * answers.
 *
 * A pixel is one key, ordered by (x, y) in RAF sample coordinates. */
#define FM_DEFECT_KEY(x, y) ((unsigned int)(x) << 12 | (unsigned int)(y))
#define FM_DEFECT_KEY_X(key) ((key) >> 12)
#define FM_DEFECT_KEY_Y(key) ((key) & 0xfffu)

/* The pixels the unit can repair, and the most setDefects can take. */
struct FM_DefectArea { int x_min, x_max, y_min, y_max, most; };
struct FM_DefectArea FM_Development_defectArea(void);

enum FM_DefectStatus {
    FM_DEFECTS_SET = 0,
    FM_DEFECTS_TOO_MANY = -2,       /* one of the strips the sensor is read in has too many */
    FM_DEFECTS_NO_SENSOR = -3,      /* the calibration does not say how the sensor is read */
};
/* Pixels per strip, and those written to both. */
struct FM_DefectCounts { int strip[2], both; };

/* Nothing but the factory's list from the next still on. False while a still
 * uses the list; ask again before setting a new one. */
bool FM_Development_withdrawDefects(void);
/* After withdrawDefects answered true: keys in ascending order, each once.
 * They are copied. Task context, one caller at a time. */
enum FM_DefectStatus FM_Development_setDefects(const unsigned int *keys, int count,
                                               struct FM_DefectCounts *counts);
/* Off until asked for; the list stays while it is off. Any task. */
void FM_Development_useDefects(bool on);

#endif
