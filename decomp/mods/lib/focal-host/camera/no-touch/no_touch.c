/* Bodies without a touch panel: no reports, so no touch frames
 * (fm_focal_host_touch.h). */
#include "../../include/target/fm_focal_host_provider.h"
#include "../../include/fm_focal_host_touch.h"

int FM_FocalHostProvider_touchPresent(void) { return 0; }
int FM_FocalHostProvider_touchWake(void (*wake)(void)) { (void)wake; return 0; }
void FM_FocalHost_touchOpen(void) {}
void FM_FocalHost_touchClose(void) {}
int FM_FocalHost_touchWantsFrame(void) { return 0; }
int FM_FocalHost_touchFrame(unsigned int periods, struct Focal_Event *event) { (void)periods; (void)event; return 0; }
void FM_FocalHost_touchSubmit(unsigned short x, unsigned short y, int down) { (void)x; (void)y; (void)down; }
int FM_FocalHost_pinch(struct FM_FocalPinch *out) { (void)out; return 0; }
