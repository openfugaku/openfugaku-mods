/* lib/lifetime's timer and heap, for a host test. */
#ifndef X70_LIFETIME_H
#define X70_LIFETIME_H
#include <stdlib.h>
struct x70_timer { unsigned int handle; int hold; volatile unsigned int running; };
#define X70_TIMER_PERIODIC 0
#define X70_TIMER_ONESHOT 0x10f
int x70_timer_start(struct x70_timer *timer, unsigned int id, unsigned int ms, void (*callback)(void));
#ifdef SETTINGS_BORROWED_MEMORY
/* The check counts what the settings take from stock's heap. */
void *x70_malloc(unsigned int bytes);
void x70_free(void *block);
#else
#define x70_malloc malloc
#define x70_free free
#endif
#endif
