/* LCD-following HDMI, ported from patch.S op 7 and patch_lcd_commit.
 * Blocking work belongs exclusively to our CPU0 task. The commit hook runs
 * in the stock LCD IRQ and only clones cached engine state. */
#include "fm_event.h"
#include "x70mod.h"
#include "api.h"
#include "drivers/hdmi/display_hardware_packet.h"
#include "platform/boot/loadtest.h"
#include "hdmi_rec.h"
#include "hdmi_rec_abi.generated.h"
#include "../../include/x70_compositor.h"
#include "x70_lifetime.h"
#include "../../include/fm_screen.h"
#include "../../include/fm_screen_mirror.h"
#include "fm_stack_budget.h"

#define FIELD_CHECK(type, field, expected) \
    _Static_assert(__builtin_offsetof(struct type, field) == (expected), #type "." #field)
_Static_assert(sizeof(struct DisplaySelectionInput) == FUJIMOD_HDMI_REC_DISPLAY_SELECTION_INPUT_SIZE,
               "Display selection input size");
_Static_assert(sizeof(struct DisplayHardwarePacket) == FUJIMOD_HDMI_REC_DISPLAY_HARDWARE_PACKET_SIZE,
               "Display hardware packet size");
_Static_assert(sizeof(struct DisplayEngineContext) == FUJIMOD_HDMI_REC_DISPLAY_ENGINE_STRIDE,
               "Display engine stride");
_Static_assert(sizeof(struct DisplayRuntimeContext) == FUJIMOD_HDMI_REC_DISPLAY_RUNTIME_STRIDE,
               "Display runtime stride");
FIELD_CHECK(DisplayConfigurationSelection, primary_registration, FUJIMOD_HDMI_REC_DISPLAY_PRIMARY_REGISTRATION_OFFSET);
FIELD_CHECK(DisplayConfigurationSelection, hardware_configuration, FUJIMOD_HDMI_REC_DISPLAY_HARDWARE_CONFIGURATION_OFFSET);
FIELD_CHECK(DisplayHardwarePacket, graphic, FUJIMOD_HDMI_REC_DISPLAY_HARDWARE_PACKET_GRAPHIC_OFFSET);
FIELD_CHECK(DisplayHardwarePacket, transition, FUJIMOD_HDMI_REC_DISPLAY_HARDWARE_PACKET_TRANSITION_OFFSET);
FIELD_CHECK(DisplayRuntimeContext, processing, FUJIMOD_HDMI_REC_RUNTIME_PROCESSING_OFFSET);
FIELD_CHECK(DisplayRuntimeContext, pending, FUJIMOD_HDMI_REC_RUNTIME_PENDING_OFFSET);
FIELD_CHECK(DisplayRuntimeContext, initialized, FUJIMOD_HDMI_REC_RUNTIME_INITIALIZED_OFFSET);
FIELD_CHECK(GraphicSelectionState, configuration, FUJIMOD_HDMI_REC_GRAPHIC_CONFIGURATION_OFFSET);
FIELD_CHECK(HdmiRuntimeState, state, FUJIMOD_HDMI_REC_HDMI_RUNTIME_STATE_OFFSET);

#define READ(value) (*(volatile __typeof__(value) *)&(value))
#define WRITE(value, data) (*(volatile __typeof__(value) *)&(value) = (data))

X70_SHARED struct hdmi_rec_follow_log hdmi_rec_follow_log;
X70_SHARED unsigned int hdmi_rec_follow_phy;
X70_SHARED unsigned int hdmi_rec_follow_vic;
X70_SHARED unsigned int hdmi_rec_follow_seen;
X70_SHARED int hdmi_rec_follow_task_result;
X70_SHARED int hdmi_rec_commit_observer_status;
static X70_SHARED struct x70_task follow_task;
static struct x70_timer follow_deadline;
X70_SHARED volatile unsigned int hdmi_rec_follow_timed_out;
static X70_SHARED int follow_deadline_start;
static X70_SHARED volatile unsigned int follow_retry_ready;

extern int dispatch_signal_task_or_current(unsigned int task);
extern int kernel_sleep_task(void);

void hdmi_rec_follow_wake(void)
{
    if (READ(follow_task.id) > 0)
        (void)dispatch_signal_task_or_current((unsigned int)READ(follow_task.id));
}

/* A feature asked to follow the panel, now or later. */
X70_SHARED unsigned int hdmi_rec_follow_asked;
void hdmi_rec_follow_init(void);

void FM_Screen_followPanel(bool on)
{
    if (!__sync_lock_test_and_set(&hdmi_rec_follow_asked, 1)) hdmi_rec_follow_init();
    WRITE(hdmi_rec_enabled, on);
    if (!on) WRITE(hdmi_rec_follow_seen, 0);
    hdmi_rec_follow_wake();
}

static void hdmi_changed(void)
{
    if (!FM_screenState().outputs.hdmi_connected) WRITE(hdmi_rec_follow_seen, 0);
    hdmi_rec_follow_wake();
}
FM_ON(FM_ScreenChanged, hdmi_changed);
/* Only the first 0x40 bytes are consumed by the private configuration calls.
 * Allocate the full typed object so future stock declarations stay safe. */
X70_SHARED struct DisplayConfigurationSelection hdmi_rec_follow_configuration;
X70_SHARED struct DisplayHardwarePacket hdmi_rec_follow_hardware;
static const struct DisplaySelectionInput follow_request = {0, 2, 0, 1, 2, 2, 0};

static int enabled(void)
{
    return READ(hdmi_rec_enabled) == 1 &&
        (READ(hdmi_rec_options) & HDMI_REC_OPT_FOLLOW) != 0;
}

void hdmi_rec_follow_phy_done(void)
{
    WRITE(hdmi_rec_follow_phy, 1);
    hdmi_rec_follow_wake();
    x70_callback_returned();
}
void hdmi_rec_follow_vic_done(void)
{
    WRITE(hdmi_rec_follow_vic, 1);
    hdmi_rec_follow_wake();
    x70_callback_returned();
}
static void follow_timeout(void)
{
    /* A canceled timer callback may already have been fetched by stock.
     * It must not expire a later PHY or VIC wait early. */
    if (dispatch_elapsed_milliseconds(READ(follow_deadline_start)) >= 300) {
        WRITE(hdmi_rec_follow_timed_out, 1);
        hdmi_rec_follow_wake();
    }
}

static unsigned int wait_for(volatile unsigned int *flag)
{
    unsigned int waits = 0;
    if (*flag) return 0;
    dispatch_get_ticks(&follow_deadline_start);
    WRITE(hdmi_rec_follow_timed_out, 0);
    if (x70_timer_start(&follow_deadline, X70_TIMER_ONESHOT, 300, follow_timeout) != 0)
        return 0;
    while (*flag == 0 && READ(hdmi_rec_follow_timed_out) == 0) {
        ++waits;
        /* This is inside a follow operation, not a teardown safe point. */
        kernel_sleep_task();
    }
    (void)x70_timer_stop(&follow_deadline);
    return waits;
}

static int relink(void)
{
    hdmi_rec_follow_log.step = 9;
    WRITE(hdmi_rec_follow_vic, 0);
    x70_callback_issued();
    if (hdmi_send_configuration(1, (int)&hdmi_rec_follow_vic_done) != 0)
        x70_callback_returned();
    hdmi_rec_follow_log.vic_waits = wait_for(&hdmi_rec_follow_vic);
    /* Like the validated patch: even a VIC timeout ends with unmute. */
    hdmi_stop_wrapper();
    hdmi_rec_follow_log.step = 10;
    hdmi_rec_follow_log.result = 0;
    return 0;
}

int hdmi_rec_follow_start(void)
{
    struct hdmi_rec_follow_log *log = &hdmi_rec_follow_log;
    unsigned int header;
    unsigned char cache[FUJIMOD_HDMI_REC_GRAPHIC_CACHE_SIZE];
    int result;
    ++log->starts;
    log->step = 0;
    if (READ(hdmi_rec_commit_observer_status) != 0 || !enabled() || READ(display_configuration_selection.bridge_mode) != 0 ||
            READ(hdmi_runtime.state) != 7)
        goto refuse;
    if (READ(log->active) != 0) {
        if (READ(display_runtime_bank.contexts[0].initialized) == 0)
            goto refuse;
        return relink();
    }
    if (READ(display_runtime_bank.contexts[0].initialized) != 0 ||
            READ(display_runtime_bank.contexts[1].initialized) == 0 ||
            READ(display_configuration_selection.primary_registration) != 0)
        goto refuse;

    log->step = 1;
    hdmi_store_cached_status(1);
    app_copy_bytes(&hdmi_rec_follow_configuration, &display_configuration_selection,
                   FUJIMOD_HDMI_REC_DISPLAY_CONFIGURATION_PREFIX_SIZE);
    display_store_configuration(&hdmi_rec_follow_configuration, &follow_request);
    display_build_hardware_configuration(&hdmi_rec_follow_configuration, &hdmi_rec_follow_hardware);
    log->step = 2;
    /* Cache 0xc29bf8..0xc29c13 includes configuration, option and selected
     * mode; leaving HDMI's class here hangs Play (patch trials P2/P3). */
    app_copy_bytes(cache, &graphic_selection.configuration, sizeof cache);
    display_update_context_config(&hdmi_rec_follow_hardware.graphic);
    app_copy_bytes(&graphic_selection.configuration, cache, sizeof cache);
    display_set_primary_registration(1);
    header = READ(display_engine_bank.engines[1].configuration_word);
    log->timing_header = header;
    log->step = 3;
    display_engine_initialize(0, &hdmi_rec_follow_hardware.bridge);
    hdmi_display_config_candidate(&hdmi_rec_follow_hardware.engine);
    hdmi_bridge_set_enabled(1);
    log->step = 4;
    result = display_save_context(0, hdmi_rec_follow_hardware.words);
    if (result != 0) goto fail;
    log->step = 5;
    display_wait_input_ready(0);
    WRITE(hdmi_rec_follow_phy, 0);
    log->step = 6;
    x70_callback_issued();
    result = audio_zoom_command_390f(0, (unsigned int)&hdmi_rec_follow_phy_done);
    if (result != 0) {
        x70_callback_returned();
        goto fail;
    }
    log->phy_waits = wait_for(&hdmi_rec_follow_phy);
    if (READ(hdmi_rec_follow_phy) == 0) {
        result = -110;
        goto fail;
    }
    log->step = 7;
    display_acquire_reset(0);
    display_clear_pending(0);
    WRITE(display_engine_bank.engines[0].configuration_word, header);
    WRITE(display_engine_bank.engines[1].configuration_word, header);
    log->step = 8;
    display_copy_engine_context(1, 0);
    display_queue_secondary_callbacks(0, 0);
    WRITE(log->active, 1);
    hdmi_store_cached_status(0);
    return relink();
fail:
    log->result = result;
    WRITE(display_engine_bank.engines[0].configuration_word, header);
    WRITE(display_engine_bank.engines[1].configuration_word, header);
    hdmi_store_cached_status(0);
    return result;
refuse:
    log->result = -22;
    return -22;
}

/* The LCD commit is the completion of stock output setup. Only signal a
 * refused attempt once its display preconditions are satisfied. */
static void hdmi_rec_follow_retry_if_ready(void)
{
    if (READ(follow_retry_ready) &&
            enabled() && FM_screenState().outputs.hdmi_connected &&
            READ(hdmi_rec_commit_observer_status) == 0 &&
            READ(display_configuration_selection.bridge_mode) == 0 &&
            ((READ(hdmi_rec_follow_log.active) && READ(display_runtime_bank.contexts[0].initialized)) ||
             (!READ(hdmi_rec_follow_log.active) && !READ(display_runtime_bank.contexts[0].initialized) &&
              READ(display_runtime_bank.contexts[1].initialized) &&
              !READ(display_configuration_selection.primary_registration)))) {
        if (__sync_lock_test_and_set(&follow_retry_ready, 0)) hdmi_rec_follow_wake();
    }
}

void hdmi_rec_lcd_commit(unsigned int engine,unsigned int processing)
{
    if (engine == 1 && processing == 1) hdmi_rec_follow_retry_if_ready();
    if (engine != 1 || processing != 1 || !enabled() || READ(hdmi_rec_follow_log.active) != 1 ||
            READ(display_configuration_selection.bridge_mode) != 0)
        return;
    display_copy_engine_context(1, 0);
    if (READ(display_runtime_bank.contexts[0].pending) == 0)
        WRITE(display_runtime_bank.contexts[0].processing, 1);
    ++hdmi_rec_follow_log.mirrored;
}
void hdmi_rec_follow_init(void)
{
    hdmi_rec_commit_observer_status = x70_compositor_observe_commit(hdmi_rec_lcd_commit);
}

/* One attempt per negotiated plug. Disabled polls rearm the edge; failed
 * attempts wait for a new plug, avoiding repeated partial initialization.
 * A precondition refusal has no effects and can be retried as REC starts. */
void hdmi_rec_follow_poll(void)
{
    if (!enabled() || READ(hdmi_runtime.state) != 7) {
        WRITE(hdmi_rec_follow_seen, 0);
    } else if (READ(hdmi_rec_follow_seen) == 0) {
        WRITE(hdmi_rec_follow_seen, 1);
        if (hdmi_rec_follow_start() == -22) {
            WRITE(hdmi_rec_follow_seen, 0);
            WRITE(follow_retry_ready, 1);
            hdmi_rec_follow_retry_if_ready();
        } else {
            WRITE(follow_retry_ready, 0);
        }
    }
}

/* A follow operation is one unit of work; only the idle wait is safe for teardown. */
/* The stack hdmi_rec_follow_boot gives the task, the descriptor's fourth value. */
FM_STACK_TASK(hdmi_rec_follow_task, 0x1000);
void hdmi_rec_follow_task(void)
{
    for (;;) {
        hdmi_rec_follow_poll();
        x70_task_wait(&follow_task);
    }
}

void hdmi_rec_follow_boot(void)
{
    const struct loadtest_task_configuration task = {
        99, "hdmi_follow", 8, 0x1000, hdmi_rec_follow_task, 0, 0
    };
    if (!READ(hdmi_rec_follow_asked)) return;
    hdmi_rec_follow_task_result = x70_task_create(&follow_task, &task);
}
FM_ON(FM_BootScreenOn, hdmi_rec_follow_boot);
