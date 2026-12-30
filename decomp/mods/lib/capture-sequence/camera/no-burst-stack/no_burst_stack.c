#include "../../include/fm_burst_stack.h"
#include "../../include/fm_drive_offer.h"
#include "../../include/fm_shooting_requests.h"

#define ABSENT (-95)

FM_NOTICE_EVENT_DEFINE(FM_HalfPressStarting);
FM_EVENT_DEFINE(FM_HalfPressReleasing);
FM_EVENT_DEFINE(FM_HalfPressReleased);
FM_EVENT_DEFINE(FM_HalfPressRequested);
FM_EVENT_DEFINE(FM_HalfPressCompleted);

struct FM_BurstStackObservation FM_BurstStack_observation;
bool FM_BurstStack_supported(void) { return false; }
int FM_BurstStack_storageStatus(void) { return ABSENT; }
int FM_BurstStack_reserve(unsigned int generation) { (void)generation; return ABSENT; }
int FM_BurstStack_start(unsigned int duration_ms, int align, int (*send)(unsigned int event))
{ (void)duration_ms; (void)align; (void)send; return ABSENT; }
int FM_BurstStack_poll(void) { return ABSENT; }
int FM_BurstStack_cancel(int reason) { (void)reason; return ABSENT; }
int FM_BurstStack_abortUnstarted(int reason) { (void)reason; return ABSENT; }
int FM_BurstStack_release(void) { return 0; }
unsigned int FM_BurstStack_frames(void) { return 0; }
unsigned int FM_BurstStack_elapsedMs(void) { return 0; }
bool FM_BurstStack_active(void) { return false; }
bool FM_BurstStack_stopping(void) { return false; }
bool FM_BurstStack_saving(void) { return false; }
bool FM_BurstStack_retained(void) { return false; }
bool FM_BurstStack_timedOut(void) { return false; }
void FM_BurstStack_keysReleased(void) {}

unsigned int FM_ShootingRequests_state(void) { return FM_ShootingState_NOT_SHOOTING; }
int FM_ShootingRequests_ready(void) { return ABSENT; }
int FM_ShootingRequests_post(void (*work)(void)) { (void)work; return ABSENT; }
int FM_ShootingRequests_repeat(struct FM_ShootingTimer *timer, unsigned int ms, void (*work)(void))
{ (void)timer; (void)ms; (void)work; return ABSENT; }
int FM_ShootingRequests_after(struct FM_ShootingTimer *timer, unsigned int ms, void (*work)(void))
{ (void)timer; (void)ms; (void)work; return ABSENT; }
void FM_ShootingRequests_stop(struct FM_ShootingTimer *timer) { (void)timer; }
int FM_ShootingRequests_hold(int (*busy)(void *unused)) { (void)busy; return ABSENT; }
void FM_ShootingRequests_unhold(int handle) { (void)handle; }
int FM_ShootingRequests_send(unsigned int event) { (void)event; return ABSENT; }
void FM_ShootingRequests_closeMenu(void) {}
void FM_ShootingRequests_redraw(void) {}

int FM_DriveOffer_add(const struct FM_DriveOffer *offer) { (void)offer; return ABSENT; }
unsigned int FM_DriveOffer_commits(void) { return 0; }
int FM_DriveOffer_openPicker(void) { return ABSENT; }
uint32_t FM_DriveOffer_icon(void) { return 0; }
