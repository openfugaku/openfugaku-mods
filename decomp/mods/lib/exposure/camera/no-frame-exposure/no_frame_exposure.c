#include "../../include/fm_frame_exposure.h"

int FM_FrameExposure_selectedStep(void) { return 0; }
unsigned int FM_FrameExposure_selectedMs(void) { return 0; }
bool FM_FrameExposure_shutterChosen(void) { return false; }
bool FM_FrameExposure_manual(void) { return false; }
void FM_FrameExposure_use(int step, bool locked) { (void)step; (void)locked; }
void FM_FrameExposure_keepSelected(bool keep) { (void)keep; }
void FM_FrameExposure_lock(void) {}
void FM_FrameExposure_unlock(void) {}
void FM_FrameExposure_watchMeter(bool on, void (*arrived)(void)) { (void)on; (void)arrived; }
unsigned int FM_FrameExposure_meterReports(void) { return 0; }
bool FM_FrameExposure_meter(struct FM_FrameMeter *out) { (void)out; return false; }
