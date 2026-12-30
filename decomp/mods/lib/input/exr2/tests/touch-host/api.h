/* Host stand-in for the stock names lib/input/exr2/touch uses. */
struct TouchEvent;
struct ViewportState { int emit_events, semaphore; };
extern struct ViewportState viewport_state;
extern struct TouchEvent latest_touch_event;
void touch_panel_task(void *argument);
int touch_panel_check_start_progress(void);
int touch_panel_emit_notification(const struct TouchEvent *event);
int dispatch_elapsed_milliseconds(int start_ticks);
int dispatch_leave_nested_critical(int saved_context);
int touch_panel_wait_refreshes(unsigned int cycles);
int dispatch_wait_reserved_timed(unsigned int object, int timeout);
int dispatch_signal_reserved_wait(unsigned int object);
