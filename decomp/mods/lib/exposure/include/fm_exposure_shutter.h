#ifndef FM_EXPOSURE_SHUTTER_H
#define FM_EXPOSURE_SHUTTER_H

/* The camera's shutter speeds, by its own step numbers: a higher step is a
 * faster speed. Values are Tv in centi-EV (fm_shutter_range.h). */

/* The set speed's step, or 0 when it has no fixed duration (B, T, AUTO). */
int FM_Exposure_shutterStep(void);
/* A step's nominal Tv, or the one the camera times. */
int FM_Exposure_shutterTv(int step, int actual);
/* The steps the electronic shutter takes, first and last. */
void FM_Exposure_electronicSteps(int *first, int *last);

/* The rest: X-Processor Pro. */

/* What the camera knows about the light, in centi-EV. The picture is right when
 * Tv + aperture = brightness + sensitivity. */
struct FM_ExposureScene {
    int brightness, sensitivity;
    int compensation;
    int aperture;               /* the one in use */
    int smallest_aperture;      /* the attached lens's */
    int manual;                 /* the photographer sets aperture and speed */
};
struct FM_ExposureMeter;        /* only inside a FM_ExposureShutterTaken */
/* 0, or negative while the scene or the aperture is not known. */
int FM_Exposure_scene(const struct FM_ExposureMeter *meter, struct FM_ExposureScene *scene);

/* The step to expose with, or 0 for the set speed. The display and the picture's
 * metadata keep the set one. Called on camera tasks, several times per frame:
 * it must not wait. */
typedef int (*FM_ExposureShutterTaken)(const struct FM_ExposureMeter *meter);
void FM_Exposure_takeShutter(FM_ExposureShutterTaken taken);

#endif
