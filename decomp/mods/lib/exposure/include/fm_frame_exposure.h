#ifndef FM_FRAME_EXPOSURE_H
#define FM_FRAME_EXPOSURE_H

#include <stdbool.h>

/* Expose the next frames with a shutter speed of a feature's own while the
 * camera shows and keeps the one its owner selected. A step is the camera's
 * number of a shutter speed (fm_exposure_shutter.h). A body without it links
 * exposure/camera/no-frame-exposure. */

/* The owner's shutter speed: its step, and milliseconds, 0 for one that is
 * automatic, bulb or outside 30 seconds to the electronic range. */
int FM_FrameExposure_selectedStep(void);
unsigned int FM_FrameExposure_selectedMs(void);
/* The owner chooses the shutter speed (S and M), and the aperture too (M). */
bool FM_FrameExposure_shutterChosen(void);
bool FM_FrameExposure_manual(void);

/* Use step for every frame the camera prepares from now on, with metering
 * and focus locked or not; a negative step gives the owner's back. Published
 * settings take it up (fm_burst_settings.h). */
void FM_FrameExposure_use(int step, bool locked);
/* Keep the owner's speed on screen although it is outside the electronic
 * shutter's range. */
void FM_FrameExposure_keepSelected(bool keep);
/* UI task: take the camera's AE and AF lock, and put back what it was. */
void FM_FrameExposure_lock(void);
void FM_FrameExposure_unlock(void);

/* The camera's own verdict on the exposure in effect. status is its exposure
 * state and residual its signed error in centi-EV. */
struct FM_FrameMeter { unsigned int report; int tv, status, residual; };
/* Report meter results from now on, or stop. arrived is called on the UI
 * task once one is in. */
void FM_FrameExposure_watchMeter(bool on, void (*arrived)(void));
/* The number of the last report, and the report itself unless it is being
 * written now. */
unsigned int FM_FrameExposure_meterReports(void);
bool FM_FrameExposure_meter(struct FM_FrameMeter *out);

#endif
