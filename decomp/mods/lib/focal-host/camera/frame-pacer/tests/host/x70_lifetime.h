/* The stock timer calls frame_pacer.c makes. */
#define X70_TIMER_ONESHOT 0x10f
struct x70_timer { void (*callback)(void); unsigned int ms; };
int x70_timer_start(struct x70_timer *timer, unsigned int id, unsigned int ms,
                    void (*callback)(void));
int x70_timer_stop(struct x70_timer *timer);
