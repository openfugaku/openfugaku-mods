/* Stock's 500 ms panel check waits four display refreshes. The panel task must
 * be able to read touch reports through that wait: the check held the panel
 * semaphore, so reports waited about 100 ms and swipes were lost. */
#include <assert.h>
#include "../touch/touch.c"

struct ViewportState viewport_state = {.semaphore = 0xfa};
struct TouchEvent latest_touch_event;
struct timer_clock_state x70_timer_clock_state;

static int held = 1, waits, wait_result, take_result;

int touch_panel_wait_refreshes(unsigned int cycles)
{
    assert(cycles == 4 && !held); /* the panel task reads here */
    ++waits;
    return wait_result;
}
int dispatch_wait_reserved_timed(unsigned int semaphore, int timeout)
{
    assert(semaphore == 0xfa && timeout == -1 && !held);
    held = !take_result;
    return take_result;
}
int dispatch_signal_reserved_wait(unsigned int semaphore)
{
    assert(semaphore == 0xfa && held);
    held = 0;
    return 0;
}

int touch_panel_check_start_progress(void) { return 0; }
void touch_panel_task(void *argument) { (void)argument; }
int touch_panel_emit_notification(const struct TouchEvent *event) { (void)event; return 0; }
int dispatch_elapsed_milliseconds(int start_ticks) { return -start_ticks; }
int dispatch_leave_nested_critical(int saved_context) { return saved_context; }
int dispatch_receive_message(unsigned int queue, struct configuration_message *message,
                             unsigned int timeout)
{
    (void)queue; (void)message; (void)timeout;
    return 0;
}
int x70_timer_clock_read(struct timer_clock_sample *out) { (void)out; return -1; }
void FM_Input_touchPublish(const struct FM_InputTouch *touch) { (void)touch; }

int main(void)
{
    /* Stock's second heartbeat read, or its restart of the panel, follows
     * with the semaphore held again. */
    assert(!touch_check_wait_refreshes(4) && waits == 1 && held);
    wait_result = -255;
    assert(touch_check_wait_refreshes(4) == -255 && waits == 2 && held);
    /* A semaphore that cannot be taken back is the check's failure. */
    wait_result = 0;
    take_result = -50;
    assert(touch_check_wait_refreshes(4) == -50 && waits == 3);
    return 0;
}
