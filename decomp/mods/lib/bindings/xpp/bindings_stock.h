/* The stock adapter the XPP binding engine (bindings.c) drives. One firmware's
 * implementation is selected through the library's target_sources; it holds
 * every stock read, stock write and stock-read virtualization, so the engine
 * names no firmware symbol. Every call runs on the UI task unless noted. */
#ifndef XPP_BINDINGS_STOCK_H
#define XPP_BINDINGS_STOCK_H
#include "bindings_catalog.h"

/* A checked stock picker's value as stock holds it now (a key of entry's
 * values, or another key when stock holds none of them). */
unsigned int bindings_stock_current(const struct fujimod_stock_action *entry);
/* Commit one of entry's keys through stock's own setter. Returns 0 when stock
 * refused the key (it still holds its value), nonzero when it took it or when
 * the body cannot tell; a step passes over a refused value. A key of an action
 * that is not settable now is refused. */
int bindings_stock_apply(const struct fujimod_stock_action *entry, unsigned int key);
/* Whether stock takes any of entry's values where its controls rest now (a
 * value its dial sets natively has no effect off the notch where stock uses
 * the stored one); a step does nothing while it does not. */
int bindings_stock_settable(const struct fujimod_stock_action *entry);

/* A live stock action (fujimod_stock_live_action_ops): the body supplies its
 * values when they are used, ascending. A key is the value itself, so a saved
 * key keeps its meaning when the values change; apply resolves it to the
 * nearest value the body offers. Only firmware whose catalog declares live
 * actions (FUJIMOD_STOCK_LIVE_ACTIONS) implements these. */
unsigned int bindings_stock_live_count(const struct fujimod_stock_action *entry);
unsigned int bindings_stock_live_key(const struct fujimod_stock_action *entry, unsigned int index);
/* The value stock holds now, as one of the keys, or ACTION_VALUE_NONE. */
unsigned int bindings_stock_live_current(const struct fujimod_stock_action *entry);
/* The value the next step starts from: the value last given to stock while
 * its readback is still on its way, otherwise the current one. Stock reports
 * a live value late, so a step that started from the current one would repeat
 * the step before it. The current value stays the real one. */
unsigned int bindings_stock_live_origin(const struct fujimod_stock_action *entry);
/* Nonzero when stock was given the step (the value need not have changed yet
 * when it reports late, and its publish need not be confirmed), 0 when stock
 * refused it. */
int bindings_stock_live_apply(const struct fujimod_stock_action *entry, unsigned int key);
void bindings_stock_live_caption(const struct fujimod_stock_action *entry, unsigned int key,
                                 char *out, unsigned int capacity);

/* The value a position control's notch selects when controls.dial saves no
 * name for it, or ACTION_VALUE_NONE. */
unsigned int bindings_stock_position_default(int control, unsigned int position, int binding,
                                             const struct fujimod_action *action);

/* The notch stock's own position reader names for a position control, read
 * past any virtualization, or -1. Also called on the settings task. */
int bindings_stock_position(int control);
/* A position control leaves DEFAULT, before its binding is published: record
 * what the virtualized stock reads keep answering. position is the notch the
 * engine tracks (-1 when unknown). Returns a notch the engine adopts while it
 * tracks none, or -1. Also called on the settings task. */
int bindings_stock_takeover(int control, int position);
/* A physical press of a remapped position control, before the engine records
 * its new notch. */
void bindings_stock_turn(int control);
/* A remapped position control was published: the notch stock must re-read
 * now, the one its virtualized readers report where that differs from the
 * notch stock last read, or -1. The queued scheduling posts its key through
 * xpp_stock_key_post, as a physical detent would. UI task, in REC. */
int bindings_stock_remap_position(int control);
/* Bindings were published: control, or every control when control < 0
 * (settings decode and boot). Also called on the settings task. */
void bindings_stock_bindings_changed(int control);

#endif
