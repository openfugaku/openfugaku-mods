#include <stdlib.h>
#define X70_LIFETIME_BUSY 1
#define X70_TIMER_PERIODIC 0
struct x70_timer { unsigned int handle; int hold; volatile unsigned int running; };
int x70_lifetime_stopping(void);
int x70_lifetime_hold(int (*stop)(void *), void *context);
void x70_lifetime_release(int handle);
void *x70_malloc(unsigned int size);
void x70_free(void *data);
int x70_timer_start(struct x70_timer *, unsigned int, unsigned int, void (*)(void));
