/* The display's lifecycle: taking it and giving it back to stock, the frames
 * provider's state, and a GL context stock ended. */
#include "target/fm_focal_host_compile.h"
#include "include/target/fm_focal_host_provider.h"
#include "fm_elapsed.h"

#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))

/* Set when release gives the display to stock, cleared when show takes it:
 * the decision, which GL's hide follows a frame later. */
static volatile int given_to_stock = 1;
/* A released display's layer is still on the panel. */
static volatile int leaving_panel;

enum FM_FocalDisplayState FM_FocalHost_displayState(void) { return FM_FocalFrames_state(); }
int FM_FocalHost_displayHidden(void) { return FM_FocalFrames_hidden(); }
int FM_FocalHost_displayReleased(void) { return FM_FocalFrames_released(); }
void FM_FocalHost_requestFrame(void) { FM_FocalFrames_requestFrame(); }
void FM_FocalHost_closing(void) { FM_FocalFrames_closing(); }

int FM_FocalHost_show(void)
{
    int result = FM_FocalHostProvider_show(FM_FocalFrames_glDisplay());
    if (result >= 0) given_to_stock = leaving_panel = 0;
    return result;
}
void FM_FocalHost_release(void)
{
    given_to_stock = 1;
    FM_FocalHostProvider_hide(FM_FocalFrames_glDisplay());
    WRITE(leaving_panel, 1);
    FM_FocalHost_schedule();
    FM_FocalHostProvider_hidden();
}
void FM_FocalHost_close(void) { FM_FocalHostProvider_close(FM_FocalFrames_glDisplay()); }
int FM_FocalHost_givenToStock(void) { return given_to_stock || FM_FocalHost_displayHidden(); }

int FM_FocalHost__leavingPanel(void)
{
    if (READ(leaving_panel) && FM_FocalHost_displayHidden()) WRITE(leaving_panel, 0);
    return READ(leaving_panel);
}

int FM_FocalHost__toolkitLive(void) { return FM_FocalHost__toolkit != 0; }
int FM_FocalHost__frameDrawn(void) { return FM_FocalEngine_frameDrawn(); }

int FM_FocalHost_released(void)
{
    return FM_FocalEngine_retired() && FM_FocalHost_displayReleased();
}

/* ---- A GL context stock ended ------------------------------------------------ */

/* As FM_FocalHost_contextLost and _contextRestored report it from any task. */
enum { CONTEXT_USABLE, CONTEXT_LOST, CONTEXT_RESTORED };
/* A stock frame this long after the context was lost is on the output again. */
#define CONTEXT_RESTORE_MS 2000u
static volatile unsigned int context_state, context_lost_ms;
static int context_closing;

int FM_FocalHost_contextUsable(void) { return READ(context_state) == CONTEXT_USABLE; }

void FM_FocalHost_contextLost(void)
{
    WRITE(context_lost_ms, FM_FocalHost_timestampMs());
    WRITE(context_state, CONTEXT_LOST);
    FM_FocalHost__contextLostNotice();
}

void FM_FocalHost_contextRestored(void)
{
    if (__sync_bool_compare_and_swap(&context_state, CONTEXT_LOST, CONTEXT_RESTORED))
        FM_FocalHost_schedule();
}

/* Stock draws again long after its output went: the output is back even if
 * its restore was never reported. */
void FM_FocalHost__contextStockFrame(void)
{
    if (READ(context_state) == CONTEXT_LOST &&
        FM_Elapsed_waited(FM_FocalHost_timestampMs(), READ(context_lost_ms), CONTEXT_RESTORE_MS)) {
        FM_FocalHostProvider_text("Focal context restored by a stock frame", 0);
        FM_FocalHost_contextRestored();
    }
}

/* 1 while nothing may draw or open. Once the platform's output is back, the
 * display that lost its context closes and its storage goes; the step then
 * continues as it does before the first open. */
int FM_FocalHost__contextStep(void)
{
    const unsigned int state = READ(context_state);
    if (state == CONTEXT_USABLE) return 0;
    if (state == CONTEXT_LOST) return 1;
    if (!context_closing) {
        context_closing = 1;
        FM_FocalEngine_halt();
        FM_FocalHost_close();
    }
    if (FM_FocalFrames_state() != FM_FOCAL_DISPLAY_CLOSED ||
        FM_FocalEngine_retire()) {
        FM_FocalHost_wait(1);
        FM_FocalHost_schedule();
        return 1;
    }
    context_closing = 0;
    /* Lost again meanwhile: the next restore starts over. */
    return !__sync_bool_compare_and_swap(&context_state, CONTEXT_RESTORED, CONTEXT_USABLE);
}
