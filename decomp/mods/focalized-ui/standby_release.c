/* Stock's standby releases its output, which terminates the EGL display with
 * every context on it, Focal's included, while RAM survives. Focal stops
 * before that release and opens a new display when stock's output is back, so
 * its first frame there draws. Each release is logged with Focal's state. */
#include "session_internal.h"
#include "fm_focal_host_renderer.h"
#include "fm_focal_host_display.h"
#include "x70_compositor.h"
#include "fm_log.h"

int syscont_release_display_and_audio(void);
int display_release_output(void);
int vglib_api_release(void (*completion)(int));
int display_release_allocations(void);
void display_finish_initial_configuration(int status);
struct DisplayHardwarePacket;
int display_initialize_output(int engine, const struct DisplayHardwarePacket *packet, void (*completion)(void));

/* display_release_output has two callers in stock: the power-off route below,
 * and the standby route (dcfu_initialize_output_services), which keeps RAM. */
static int full_release;

/* GL state in bits 0..3 (2: running), Focal failed in bit 5, session phase from bit 8. */
static unsigned int focal_state(void)
{
    return (unsigned int)FM_GLDisplay_state(FM_FocalRenderer_glDisplay()) |
        (unsigned int)FM_FocalHost_failed() << 5 | (unsigned int)READ(Focalized_sessionPhase) << 8;
}

static int release_full(void)
{
    int result;
    full_release = 1;
    result = display_release_output();
    full_release = 0;
    return result;
}

static int release_vglib(void (*completion)(int))
{
    int result, standby = !full_release;
    if (standby) {
        FM_LOG_TEXT("EGL release standby", focal_state());
        /* No frame binds the old context from here on, and no step opens a
         * new one on the output being released. */
        FM_GLDisplay_contextLost(FM_FocalRenderer_glDisplay());
        FM_FocalHost_contextLost();
        /* An output change the standby cut off does not go on. */
        FM_FocalDisplay_hold(FM_FOCAL_DISPLAY_FREE);
        /* The engine has stopped. Stock keeps a timing interrupt while anyone
         * subscribes to it, so ours would carry the old one over the sleep:
         * drop them as stock does when it changes the panel. The restart
         * subscribes again. */
        x70_compositor_output_stopped();
        display_release_allocations();
    } else FM_LOG_TEXT("EGL release full", focal_state());
    result = vglib_api_release(completion);
    FM_LOG_TEXT("EGL release end", result);
    return result;
}

/* Stock's output is configured again: after a standby, or at its first start. */
static int initialize_output(int engine, const struct DisplayHardwarePacket *packet, void (*completion)(void))
{
    int result = display_initialize_output(engine, packet, completion);
    FM_FocalHost_contextRestored();
    return result;
}

/* A standby or power-off comes after the boot: installed with the main unit,
 * which holds the runtime this calls. */
FM_HOOK_CALL(syscont_release_display_and_audio, display_release_output, 1, release_full, FM_PHASE_MAIN);
FM_HOOK_CALL(display_release_output, vglib_api_release, 1, release_vglib, FM_PHASE_MAIN);
FM_HOOK_CALL(display_finish_initial_configuration, display_initialize_output, 1, initialize_output, FM_PHASE_MAIN);
FM_HOOK_CALL(display_finish_initial_configuration, display_initialize_output, 2, initialize_output, FM_PHASE_MAIN);
