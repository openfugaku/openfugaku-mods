/* The timer's passes while a save waits behind the gate (../../camera/timer/schedule.c, XPP_SETTINGS_LOOK_PERIOD_MS). */
#include <assert.h>
#include "../../camera/timer/schedule.c"

volatile int x70_settings_draining;
static int now, due, waits, idle, pending, passes, starts, last_pass;

unsigned int x70_settings_period(void) { return 300; }
int x70_settings_booting(void) { return 0; }
int x70_settings_inflight(void) { return 0; }
int x70_settings_pending(void) { return pending; }
bool FM_NativeSettingsSavePending(void) { return pending; }
int FM_SettingsGate_waits(void) { return waits; }
int FM_SettingsGate_idle(void) { return idle; }
void x70_settings_schedule_failed(int status) { (void)status; assert(0); }
void x70_settings_run(void) { ++passes; last_pass = now; if (idle) pending = 0; }
int x70_lifetime_drain_register(struct x70_lifetime_drain *drain) { (void)drain; return 0; }
int x70_timer_stop(struct x70_timer *timer) { (void)timer; return 0; }
int x70_timer_start(struct x70_timer *timer, unsigned int id, unsigned int ms, void (*run)(void))
{
    (void)timer;
    assert(id == X70_TIMER_ONESHOT && run == settings_timer_run);
    ++starts;
    due = now + (int)ms;
    return 0;
}

static void run_to(int end)
{
    while (armed && due <= end) { now = due; settings_timer_run(); }
    now = end;
}

int main(void)
{
    pending = 1;                                    /* a capture: a pass every 300 ms, nothing between them */
    (void)x70_settings_schedule();
    run_to(3000);
    assert(passes == 10 && starts == 11);
    waits = 1;                                      /* a menu or playback: as many passes, looks between them */
    run_to(6000);
    assert(passes == 20 && last_pass == 6000 && starts > 50);
    run_to(6060);
    waits = 0;                                      /* a capture begins: no pass before its time */
    run_to(6299);
    assert(passes == 20);
    run_to(9300);
    assert(passes == 31);
    waits = 1;
    run_to(9700);
    assert(passes == 32);
    waits = 0;                                      /* switching off opens the gate: a pass within 50 ms, then none */
    idle = 1;
    run_to(9750);
    assert(passes == 33 && !pending);
    run_to(20000);
    assert(passes == 33 && !armed);
    return 0;
}
