#ifndef BINDINGS_CHANGE_H
#define BINDINGS_CHANGE_H

struct x70_qfn_binding;

/* Announce the option a bound control applied. Returns 1 when a subscriber
 * presented it and the stock indicator must stay hidden. */
int bindings_announce_change(const struct x70_qfn_binding *binding,
                             unsigned int key);

#endif
