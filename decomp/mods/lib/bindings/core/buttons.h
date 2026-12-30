#ifndef BINDINGS_BUTTONS_H
#define BINDINGS_BUTTONS_H
#include "x70_qfn.h"
extern unsigned int bindings_hold_ms;
/* Drain an owned lifetime before resolving a new assignment. */
int bindings_button_event(unsigned int key, unsigned int operation, unsigned int phase, int shooting);
/* A trigger keeps the enrollment record it was declared by. */
int bindings_button_start(unsigned int slot, unsigned int key,
                          const struct x70_qfn_binding *action);
#endif
