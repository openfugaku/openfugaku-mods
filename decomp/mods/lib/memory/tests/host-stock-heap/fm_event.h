/* Host stand-in for lib/event: the test calls the boot subscriber itself. */
#ifndef FM_EVENT_H
#define FM_EVENT_H
#define FM_ON(event, fn) typedef char fm_on_##fn
#endif
