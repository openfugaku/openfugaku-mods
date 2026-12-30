/* Stock changes between the LCD and the viewfinder in one call: it names the
 * new graphics source, stops the old output's engine and starts the other.
 * Focal's window ends with the old engine, so none of its picture stays, and
 * nothing here waits. Focal shows again once stock has drawn on the new output
 * (FM_GLDisplay_matchOutput); an open menu stays open, as stock's does. */
#include "session_internal.h"
#include "fm_focal_host_renderer.h"
#include "fm_focal_host_display.h"
#include "x70_compositor.h"
#include "fm_log.h"
#include "drivers/lcd/lcdevf_state.h"

int display_configure_mode_candidate(const void *configuration, void (*completion)(void));
int display_release_reset(int engine);
void display_wait_input_ready(int engine);
int display_engine1_configuration_word(void);
void overlay_request_mode_display_update(void);
void ov48b_set_update_request(int state, int argument);
int lcdevf_send_command(unsigned int command, void (*completion)(void));
int dispatch_send_message(int task, const struct GraphicMessage *message);
int overlay_render_event_view(unsigned int event, int source);
int overlay_complete_display_update(void (*completion)(void));
int ov48b_queue_completion(void (*completion)(void));
int vglib_schedule_animation(unsigned int task, void (*worker)(void));

/* A switch, in stock's order: turn the old panel off, name the new output with
 * the next display update, change the engine, turn the new panel on, and draw the
 * whole screen there with the update after that. Updates in between (the 500 ms
 * tick) draw nothing. Focal waits from the first step until the last one's frame:
 * its own layout would delay both the switch and the frame. */
enum { PANEL_OFF, PANEL_ON = 2 };
static void (*panel_completion)(void);
static volatile int panel_turns_on = 1, panel_lit = 1;
static int switching;

static void hold(void)
{
    /* After a standby the display closes and opens again first. */
    if (FM_FocalHost_contextUsable()) FM_FocalDisplay_hold(FM_FOCAL_DISPLAY_HELD);
}

static void panel_on(void)
{
    if (READ(panel_turns_on)) WRITE(panel_lit, 1);
    if (panel_completion) panel_completion();
}

static int send_panel(int task, const struct GraphicMessage *message)
{
    struct LcdevfCommand *request = (void *)message->payload;
    if (request->command == PANEL_OFF) {
        WRITE(panel_turns_on, 0);
        WRITE(panel_lit, 0);
        hold();
    } else if (request->command == PANEL_ON) {
        panel_completion = request->completion;
        request->completion = panel_on;
        WRITE(panel_turns_on, 1);
    }
    return dispatch_send_message(task, message);
}

static void request_update(int state, int argument)
{
    switching = (state == 0) != (display_engine1_configuration_word() == 1);
    x70_compositor_withhold_redraw(switching);
    if (switching) {
        hold();
        FM_GLDisplay_hide(FM_FocalRenderer_glDisplay());
    }
    ov48b_set_update_request(state, argument);
}

/* Stock reports its frames only while GL is closed. Over an open GL display,
 * as when the menu closes from SET-UP and stock turns the panel off and on,
 * Focal's frame is the next picture: waiting for stock's kept the close from
 * releasing GL (kit 125). */
static void hold_to_frame(void)
{
    FM_FocalDisplay_hold(x70_compositor_state() == X70_COMPOSITOR_CLOSED ?
        FM_FOCAL_DISPLAY_HELD_TO_FRAME : FM_FOCAL_DISPLAY_FREE);
}

/* The update changed the scene: its frame comes. */
static int queue_render(unsigned int task, void (*worker)(void))
{
    if (!switching && READ(panel_lit) && FM_FocalDisplay_held() == FM_FOCAL_DISPLAY_HELD)
        hold_to_frame();
    return vglib_schedule_animation(task, worker);
}

static int complete_update(void (*completion)(void))
{
    const int result = overlay_complete_display_update(completion);
    const int held = FM_FocalDisplay_held() == FM_FOCAL_DISPLAY_HELD;
    if (switching || (held && !READ(panel_lit))) return result;
    x70_compositor_withhold_render(0);
    /* Stock had nothing to draw, as in a display mode without information. Its
     * buffers still change size with its next frame. */
    if (held) {
        hold_to_frame();
        (void)x70_compositor_request_render();
    }
    return result;
}

/* Stock has blanked `engine` and is about to release it: no new frame for it. */
static int release_engine(int engine)
{
    FM_LOG_TEXT("FUI output switch", (unsigned int)engine | READ(Focalized_sessionPhase) << 8);
    FM_GLDisplay_hide(FM_FocalRenderer_glDisplay());
    /* The switch can start before stock asks for the new output's layout.
     * An open menu covers stock's picture, and draws at once. */
    if (FM_FocalHost_contextUsable())
        x70_compositor_withhold_render(READ(Focalized_sessionPhase) == FOCALIZED_SESSION_CLOSED);
    return display_release_reset(engine);
}

/* The engine has stopped, and its frame callback with it. */
static void engine_stopped(int engine)
{
    display_wait_input_ready(engine);
    x70_compositor_output_stopped();
    x70_compositor_clear_stock_marks(engine);
    /* An open menu is the new output's first picture. */
    if (READ(Focalized_sessionPhase) != FOCALIZED_SESSION_CLOSED)
        FM_FocalDisplay_hold(FM_FOCAL_DISPLAY_FREE);
    FM_FocalHost_schedule();
}

FM_HOOK_CALL(display_configure_mode_candidate, display_release_reset, 1, release_engine, FM_PHASE_MAIN);
FM_HOOK_CALL(display_configure_mode_candidate, display_wait_input_ready, 1, engine_stopped, FM_PHASE_MAIN);
FM_HOOK_CALL(overlay_request_mode_display_update, ov48b_set_update_request, 1, request_update);
FM_HOOK_CALL(ov48b_queue_completion, vglib_schedule_animation, 1, queue_render);
FM_HOOK_CALL(overlay_render_event_view, overlay_complete_display_update, 1, complete_update);
FM_HOOK_CALL(lcdevf_send_command, dispatch_send_message, 1, send_panel, FM_PHASE_MAIN);
