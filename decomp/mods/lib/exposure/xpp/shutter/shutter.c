/* The record side reads the shutter time of the next exposure through two
 * accessors: the nominal and the actual exposure value of the set speed. Both
 * answer for the step a feature asked for, so metering, live view and every
 * frame use it. The speed setting, the display and the metadata keep theirs. */
#include "x70mod.h"
#include "fm_shutter_range.h"
#include "../../include/fm_exposure_shutter.h"

enum { STEP_FIRST = 36, STEP_LAST = 98, BRIGHTNESS = XPP_SCENE_BRIGHTNESS_OFFSET };

extern int shutter_speed_current(void);
extern int shutter_code_exposure_value(int step, int actual);
extern int record_shutter_nominal(void *settings);
extern int record_shutter_actual(void *settings);
/* Stock keeps the scene's brightness with each set of exposure settings, already
 * without the exposure in use. */
extern void record_scene_brightness(void *out, void *settings);
extern int record_sensitivity(void *settings);
extern int record_exposure_compensation(void *settings);
extern const volatile unsigned char input_record_mode;
extern const volatile short lens_f_numbers[];       /* 1/100, ends with -1 */
extern unsigned int * volatile osd_record_state;

int FM_Exposure_shutterStep(void)
{
    int step = shutter_speed_current();
    return step >= STEP_FIRST && step <= STEP_LAST ? step : 0;
}

int FM_Exposure_shutterTv(int step, int actual) { return shutter_code_exposure_value(step, actual); }

void FM_Exposure_electronicSteps(int *first, int *last)
{
    *first = STEP_FIRST;
    *last = STEP_LAST;
}

int FM_Exposure_scene(const struct FM_ExposureMeter *meter, struct FM_ExposureScene *scene)
{
    void *settings = (void *)meter;
    short metered[XPP_SCENE_BRIGHTNESS_BYTES / 2];
    unsigned int i, smallest = 0, used = !osd_record_state ? 0 :
        *(const volatile unsigned short *)((const volatile unsigned char *)osd_record_state + XPP_RECORD_STATE_F_NUMBER);
    for (i = 0; i < XPP_LENS_F_NUMBERS && lens_f_numbers[i] > 0; ++i)
        if ((unsigned int)lens_f_numbers[i] > smallest) smallest = (unsigned int)lens_f_numbers[i];
    scene->manual = input_record_mode == XPP_RECORD_MODE_MANUAL;
    if ((scene->manual ? used : smallest) < 100) return -61;
    record_scene_brightness(metered, settings);
    if (!metered[BRIGHTNESS / 2]) return -61;       /* not metered yet */
    scene->brightness = metered[BRIGHTNESS / 2];
    scene->sensitivity = (short)record_sensitivity(settings);
    scene->compensation = (short)record_exposure_compensation(settings);
    scene->aperture = FM_Exposure_apertureValue(used);
    scene->smallest_aperture = FM_Exposure_apertureValue(smallest);
    return 0;
}

static FM_ExposureShutterTaken volatile taken;
void FM_Exposure_takeShutter(FM_ExposureShutterTaken function) { taken = function; }

static int taken_step(void *settings)
{
    FM_ExposureShutterTaken function = taken;
    return function ? function((const struct FM_ExposureMeter *)settings) : 0;
}

static int nominal(void *settings)
{
    int step = taken_step(settings);
    return step ? shutter_code_exposure_value(step, 0) : FM_STOCK(record_shutter_nominal)(settings);
}
FM_HOOK_ENTRY(record_shutter_nominal, nominal);

static int actual(void *settings)
{
    int step = taken_step(settings);
    return step ? shutter_code_exposure_value(step, 1) : FM_STOCK(record_shutter_actual)(settings);
}
FM_HOOK_ENTRY(record_shutter_actual, actual);
