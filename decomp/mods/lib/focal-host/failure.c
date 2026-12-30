/* The first fatal error, and stopping the host. */
#include "target/fm_focal_host_compile.h"
#include "include/target/fm_focal_host_provider.h"

#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))

static FM_FOCAL_SHARED unsigned int failed;
/* The failure is an overlay's, which was dropped: it clears itself once the
 * failed session's storage is back, and the other overlays go on. */
static unsigned int overlay_failure;
enum teardown { HOST_ACTIVE, HOST_STOPPING, HOST_STOPPED };
static FM_FOCAL_SHARED volatile enum teardown teardown_requested;

int FM_FocalHost_failed(void) { return READ(failed) != 0; }

static void failed_call(void *error) { FM_FocalHost__pagesFailed(*(const int *)error); }

void FM_FocalHost_fail(int error)
{
    enum FM_FocalDisplayState state;
    if (FM_FocalHost_failed()) return;
    if (!error) error = FM_FOCAL_ERROR_FAILED;
    WRITE(failed, 1);
    FM_FocalDisplay__failed(error);
    FM_FocalEngine_halt();
    FM_FocalHostProvider_text("FocalUI runtime failed", (unsigned int)error);
    overlay_failure = (unsigned int)FM_FocalHost__overlayDrop();
    if (overlay_failure) FM_FocalHost__overlaysHidden();
    else FM_FocalEngine_within(failed_call, &error);
    state = FM_FocalHost_displayState();
    if (state != FM_FOCAL_DISPLAY_CLOSED && state != FM_FOCAL_DISPLAY_CLOSING)
        FM_FocalHost_close();
    /* The step gives the storage back. */
    if (overlay_failure || FM_FocalHost__onDemand()) FM_FocalHost_schedule();
}

void FM_FocalHost_clearFailure(void)
{
    overlay_failure = 0;
    FM_FocalHost__stepErrorClear();
    WRITE(failed, 0);
}

void FM_FocalHost__failureRetired(void)
{
    if (!overlay_failure || !FM_FocalHost_released()) return;
    FM_FocalHost_clearFailure();
    FM_FocalHost_schedule();
}

/* ---- The end (decomp/mods/README.md, "Teardown") ------------------------------ */

int FM_FocalHost_tearingDown(void) { return READ(teardown_requested) != HOST_ACTIVE; }

struct stop_call { int stopped; };
static void stop_call(void *context)
{
    ((struct stop_call *)context)->stopped = FM_FocalHost__stopPages();
}

/* The step's half: the providers let go of stock, then the display closes. 1
 * once both are asked for and done with. */
int FM_FocalHost__teardownStep(void)
{
    struct stop_call call = {0};
    FM_FocalEngine_within(stop_call, &call);
    if (!call.stopped) return 0;
    WRITE(teardown_requested, HOST_STOPPED);
    if (!FM_FocalHost_displayReleased() &&
        FM_FocalHost_displayState() != FM_FOCAL_DISPLAY_CLOSING)
        FM_FocalHost_close();
    return 1;
}

/* Removing the mod while a page is open would leave stock's screen up with
 * nothing to draw it, and the next install would enter that stale screen.
 * While held, TEARDOWN asks the step to stop the providers (closing stock's
 * side) and release GL, and reports busy until both are done; the installer
 * repeats TEARDOWN until then. */
int FM_FocalHost__stop(void *unused)
{
    (void)unused;
    if (READ(teardown_requested) == HOST_STOPPED &&
        (!FM_FocalHost__onDemand() || FM_FocalEngine_retired()) &&
        FM_FocalHost_displayReleased()) return 0;
    (void)__sync_bool_compare_and_swap(&teardown_requested, HOST_ACTIVE, HOST_STOPPING);
    FM_FocalHost_schedule();
    return 1;
}

int FM_FocalHost_stop(void)
{
    /* Nothing ever attached: nothing runs, and nothing may start. */
    if (!FM_FocalHost__scene.attached) {
        WRITE(teardown_requested, HOST_STOPPED);
        return 0;
    }
    return FM_FocalHost__stop(0);
}
