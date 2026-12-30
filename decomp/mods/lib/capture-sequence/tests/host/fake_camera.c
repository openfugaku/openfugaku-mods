#include "fake_camera.h"

#include "fake.h"
#include "fm_camera_state.h"
#include "fm_work.h"

struct FakeCamera camera = {
    .mode = FM_CAMERA_STATE_REC, .drive_single = true, .exposure_ms = 10, .file_ms = 700, .finish_ms = 300};

/* ---- Work items --------------------------------------------------------- */
#ifdef __APPLE__
extern FM_Work works_first[] __asm("section$start$__DATA$__x70_work");
extern FM_Work works_end[] __asm("section$end$__DATA$__x70_work");
#else
extern FM_Work works_first[] __asm("__start_fm_work");
extern FM_Work works_end[] __asm("__stop_fm_work");
#endif
FM_Work *FM_Work_hostFirst(void) { return works_first; }
FM_Work *FM_Work_hostEnd(void) { return works_end; }
void FM_Work_phaseArrived(unsigned int phase);
static int register_drain(FM_WorkDrain drain, void *context) { (void)drain; (void)context; return 0; }
static int not_stopping(void) { return 0; }
static const struct FM_WorkWiring wiring = {register_drain, not_stopping};

void camera_start(void)
{
    FM_Work_setWiring(&wiring);
    FM_Work_prepare();
    FM_Work_phaseArrived(FM_PHASE_OVERLAYS);
}

/* ---- UI task ------------------------------------------------------------ */
static void (*posted[64])(void);
static unsigned int first_post, last_post;
int FM_CaptureSequenceProvider_post(void (*run)(void))
{
    CHECK(last_post - first_post < 64);
    posted[last_post++ % 64] = run;
    return 0;
}
static void run_ui(void)
{
    while (!camera.ui_stalled && first_post != last_post) posted[first_post++ % 64]();
}

/* ---- camera-state ------------------------------------------------------- */
FM_NOTICE_EVENT_DEFINE(FM_CameraStateChanged);
FM_CameraStateSnapshot FM_CameraState_read(void)
{
    FM_CameraStateSnapshot now = {.valid = FM_CAMERA_STATE_MODE};
    now.values.mode = (unsigned char)camera.mode;
    return now;
}
void camera_mode(int mode)
{
    camera.mode = mode;
    FM_CameraStateChanged_emit();
    run_ui();
}
void camera_sleep(void)
{
    camera_mode(FM_CAMERA_STATE_OTHER);
    camera_mode(FM_CAMERA_STATE_REC);
}

/* ---- Pictures ----------------------------------------------------------- */
static enum { REST, COUNTDOWN, EXPOSING, WRITING, FINISHING } stage;
static unsigned int stage_ends;
static void enter(int next, unsigned int ms) { stage = next; stage_ends = fake_now + ms; }

static void begin(void) { enter(COUNTDOWN, camera.timer_ms); }
static void advance_picture(void)
{
    while (stage != REST && (int)(fake_now - stage_ends) >= 0) {
        switch (stage) {
        case COUNTDOWN:
            ++camera.pictures;
            enter(EXPOSING, camera.exposure_ms);
            FM_CaptureSequence_exposed();
            break;
        case EXPOSING:
            enter(WRITING, camera.file_ms);
            break;
        case WRITING:
            enter(FINISHING, camera.finish_ms);
            if (camera.no_file) break;
            ++camera.files;
            FM_CaptureSequence_saved();
            break;
        default:
            stage = REST;
        }
    }
}
void camera_shoot(void)
{
    CHECK(stage == REST);
    begin();
    advance_picture();
    run_ui();
}
void camera_cancel_timer(void)
{
    CHECK(stage == COUNTDOWN);
    stage = REST;
}

bool FM_CaptureSequence_isSingleFrame(void) { return camera.drive_single; }
bool FM_CaptureSequenceProvider_press(void)
{
    CHECK(stage == REST && !camera.shutter_down);
    camera.shutter_down = true;
    ++camera.presses;
    if (camera.press_refused) return false;
    if (!camera.press_ignored) begin();
    return true;
}
void FM_CaptureSequenceProvider_release(void)
{
    CHECK(camera.shutter_down);
    camera.shutter_down = false;
    ++camera.releases;
}
bool FM_CaptureSequenceProvider_shootingDisplay(void) { return !camera.covered; }
bool FM_CaptureSequenceProvider_atRest(void)
{
    return camera.mode == FM_CAMERA_STATE_REC && !camera.covered && stage == REST && !camera.shutter_down &&
           !(camera.busy && camera.busy());
}

/* ---- Time --------------------------------------------------------------- */
void camera_run(unsigned int ms)
{
    /* The one timer work.c arms fires fake_last_ms after it is armed. */
    static unsigned int starts, armed_at;
    for (; ms; ms -= ms < 10 ? ms : 10) {
        if (starts != fake_timer_starts) {
            starts = fake_timer_starts;
            armed_at = fake_now;
        }
        fake_advance(ms < 10 ? ms : 10);
        advance_picture();
        if (fake_armed && fake_now - armed_at >= fake_last_ms) fake_fire();
        run_ui();
    }
}
