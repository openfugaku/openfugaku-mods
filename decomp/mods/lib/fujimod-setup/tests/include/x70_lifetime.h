#ifndef X70_LIFETIME_H
#define X70_LIFETIME_H

#define X70_TIMER_PERIODIC 0
struct x70_timer {
    unsigned int handle;
    int hold;
    volatile unsigned int running;
};
int x70_timer_start(struct x70_timer *, unsigned int, unsigned int, void (*)(void));
int x70_timer_stop(struct x70_timer *);

#define X70_LIFETIME_BUSY 1
typedef int (*x70_lifetime_stop)(void *context);
int x70_lifetime_hold(x70_lifetime_stop stop, void *context);
void x70_lifetime_release(int handle);

#endif
