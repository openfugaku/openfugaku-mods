/* Emulator-only finite contention fixture. The holder releases independently
 * of the software timer; no native storage lock is patched or stubbed. */
#include "x70mod.h"
#include "fm_cardio.h"
#include "x70_lifetime.h"
#include "fm_tasks.h"
#include "fm_camera_state.h"
#include "fm_hook.h"

extern unsigned int dispatch_current_task(void);
extern int dispatch_delay_request(int);
extern int dispatch_elapsed_milliseconds(int);
extern int graphics_semaphore_take(unsigned int, int);
extern int graphics_semaphore_give(unsigned int);

X70_SHARED volatile unsigned int FM_probe_timer_ticks, FM_probe_still_names;
X70_SHARED volatile unsigned int FM_probe_acquired, FM_probe_released, FM_probe_attempt, FM_probe_issued;
X70_SHARED volatile int FM_probe_error, FM_probe_take_status, FM_probe_give_status;
X70_SHARED volatile unsigned int FM_probe_holder_id, FM_probe_acquired_ms, FM_probe_released_ms;
X70_SHARED static FM_TaskId FM_holder;
static volatile unsigned int FM_holder_started;
X70_SHARED static unsigned char FM_holder_stack[2048] __attribute__((aligned(8)));
X70_SHARED static struct FM_CardioJob FM_job;
X70_SHARED static char FM_buffer[64] __attribute__((aligned(64)));
static struct x70_timer FM_timer;

static void FM_tick(void)
{
    FM_probe_timer_ticks++;
    (void)FM_Cardio_busy();
    if (!FM_probe_acquired || FM_probe_released || !FM_probe_still_names || FM_probe_attempt) return;
    FM_probe_attempt = 1;
    __sync_synchronize();
    if (FM_Cardio_write(&FM_job, FM_CardioCurrentMedium(), "FUJIMOD", "CONTEND.TXT", FM_buffer, sizeof FM_buffer)) {
        FM_probe_attempt = 0;
        return;
    }
    FM_probe_issued = 1;
}
static void FM_hold(void *unused)
{
    int i, status;
    (void)unused;
    FM_probe_holder_id = dispatch_current_task();
    status = dispatch_delay_request(5000);
    if (status) { FM_probe_error = status; return; }
    for (i = 0; i < 100; i++) {
        FM_probe_take_status = graphics_semaphore_take(XPP_CARDIO_TOKEN_SEMAPHORE, 0);
        if (!FM_probe_take_status) break;
        if (dispatch_delay_request(20)) { FM_probe_error = -1; return; }
    }
    if (FM_probe_take_status) { FM_probe_error = FM_probe_take_status; return; }
    FM_probe_acquired_ms = dispatch_elapsed_milliseconds(0);
    __sync_synchronize();
    FM_probe_acquired = 1;
    status = dispatch_delay_request(12000);
    /* Always release, including a failed finite delay. */
    FM_probe_give_status = graphics_semaphore_give(XPP_CARDIO_TOKEN_SEMAPHORE);
    FM_probe_released_ms = dispatch_elapsed_milliseconds(0);
    FM_probe_released = 1;
    if (status || FM_probe_give_status) FM_probe_error = status ? status : FM_probe_give_status;
    while (FM_Tasks_park(FM_holder, 0)) {}
}
static void FM_start(void)
{
    unsigned int i;
    int status;
    const struct FM_TaskConfig config = {
        .channel = 0, .priority = 11, .stack_bytes = sizeof FM_holder_stack,
        .entry = FM_hold, .context = 0, .stack = FM_holder_stack,
        .name = "FM_HOLD", .cores = 1
    };
    if (FM_CameraState_mode() != FM_CAMERA_STATE_REC || FM_holder || FM_holder_started) return;
    for (i = 0; i < sizeof FM_buffer; i++) FM_buffer[i] = 'A' + i % 26;
    if (!FM_Tasks_start(&config, &FM_holder)) status = -22;
    else {
        FM_holder_started = 1;
        status = x70_timer_start(&FM_timer, 1, 20, FM_tick);
    }
    if (status) FM_probe_error = status;
}
FM_ON(FM_CameraStateChanged, FM_start);

void FM_named(unsigned int a, unsigned int b, unsigned int c, unsigned int d)
{
    (void)a; (void)b; (void)c; (void)d;
    FM_probe_still_names++;
}
FM_HOOK_ENTRY_ARGS_OBSERVER(still_name_door, FM_named, FM_STOCK_WORD(still_name_door));
