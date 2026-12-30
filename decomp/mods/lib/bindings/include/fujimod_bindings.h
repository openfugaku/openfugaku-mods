/* lib/bindings public API (DESIGN.md). Controls and stock actions come from
 * the target's generated catalog; binding values are the saved names of
 * lib/settings' generated fujimod_binding_t (stock, stock actions, then mod
 * actions). Bindings are saved in FUJIMOD/SETTINGS.JSN as controls.dial. */
#ifndef FUJIMOD_BINDINGS_H
#define FUJIMOD_BINDINGS_H
#include "x70mod.h"
#include "x70_settings.h"
#include "fm_event.h"
#include <bindings.generated.h>
#include "fujimod_controls.h"

/* Current binding per control, in the catalog's control order. */
extern volatile int fujimod_bindings[];
/* The controls.dial settings section; menu rows name it as their file. */
extern struct x70_settings_file fujimod_bindings_settings;
/* Bind a control (applies at once; the caller requests the save). */
void fujimod_binding_set(int control, int binding);
/* Whether the bindings filter takes Q's shooting-display press. */
int FM_Binding_quickMenuAssigned(void);
/* The key a button acts as (key_bindings.def), or code itself for a key
 * that acts as no other. A screen that reads the keys itself while it is
 * open asks this, so a button acting as Q is Q there too. */
unsigned int FM_Binding_keyActingAs(unsigned int code);
/* Shared timing policy for every enrolled button trigger, in milliseconds. */
extern unsigned int bindings_hold_ms, bindings_double_tap_ms;

/* A bound control applied an option: its setting and value as the Q menu
 * names them, after any stock projection. setting is 0 when the action is
 * not enrolled. A subscriber presents it; when none does, bindings draws its
 * stock indicator. */
struct FM_BindingChanged {
    unsigned int setting, key;
};
FM_EVENT(FM_BindingChanged, FM_EVENT_TASK, "binding update context", 0, 0);
/* A subscriber drew the change itself; bindings skips the stock indicator. */
void FM_bindingChangePresented(void);

#endif
