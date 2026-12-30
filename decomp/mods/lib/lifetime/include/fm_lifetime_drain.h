#ifndef FM_LIFETIME_DRAIN_H
#define FM_LIFETIME_DRAIN_H

/* The teardown drain and callback accounting a library that owns an
 * asynchronous resource uses without the rest of the lifetime API's stock
 * task and timer declarations. */
typedef int (*x70_lifetime_stop)(void *context);

struct x70_lifetime_drain {
    struct x70_lifetime_drain *next;
    x70_lifetime_stop drain;
    void *context;
};

int x70_lifetime_drain_register(struct x70_lifetime_drain *drain);
int x70_lifetime_stopping(void);
void x70_callback_issued(void);
void x70_callback_returned(void);

#endif
