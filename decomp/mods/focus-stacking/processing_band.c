/* The FOCUS STACKING band where stock's playback has the screen (fm_shooting_text.h): the text and the bar of processing.c,
 * as stock's own objects in every frame stock draws. */
#include "fm_shooting_text.h"
#if defined(FM_SHOOTING_TEXT_BAND)
#include "fm_camera_state.h"
#include "fm_event.h"
#include "fm_screen_overlay.h"
#include "fm_work.h"
#include "focus_stacking.h"
#include "x70_menu.h"
#include "x70_screen_overlay.h"

static void draw(void)
{
    struct FocusStacking_Progress now;
    unsigned int steps, done;
    if (FM_CameraState_mode() != FM_CAMERA_STATE_PLAYBACK || !FocusStacking_progress(&now))
        return;
    *FocusStacking_text(FocusStacking_title, &now) = 0;
    done = FocusStacking_steps(&now, &steps);
    FocusStacking_barSteps = done;
    FM_ShootingText_band(FocusStacking_title, done, steps);
}

static void redraw(void) { (void)x70_menu_post(x70_menu_redraw); }
FM_WORK_DEFINE(redraw_work, redraw, FM_PHASE_OVERLAYS);

/* Several steps can end between two frames: one redraw shows them all. */
void FocusStacking_progressed(void) { (void)FM_Work_scheduleAfter(&redraw_work, 0); }

void FocusStacking_previewed(const uint32_t *pixels) { (void)pixels; }

static void start(void) { (void)x70_screen_overlay_register(draw); }
FM_ON(FM_BootScreenOn, start);
#endif
