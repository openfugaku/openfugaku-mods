#ifndef FM_ACTION_SOURCE_H
#define FM_ACTION_SOURCE_H

#include "fm_actions.h"

/* An extension route carries the extender's own key and the native key it
 * stands for. The target provider runs it within its transaction when stock
 * needs dependency checking, publication or persistence. */
struct FM_ActionRoute {
    const struct FM_ActionExtender *extender;
    uint32_t key, native_key;
    FM_ActionRevision revision;
};

/* Publish nonoverlapping declaration ranges once their instances are ready. A
 * failed publication leaves the range hidden. source.c sends each reference to
 * the declared actions or to the stock settings by its declaration number; a
 * host test links a source of its own instead. */
bool FM_ActionsRegisterRange(uint16_t first, uint16_t last);
bool FM_ActionSource_valid(struct FM_ActionRef);
const char *FM_ActionSource_name(struct FM_ActionRef);
bool FM_ActionSource_enabled(struct FM_ActionRef);
/* Enumerate in declaration and instance order. Zero destinations includes
 * unassignable actions for saved name resolution. End with the zero ref. */
struct FM_ActionRef FM_ActionSource_next(struct FM_ActionRef after, unsigned int destinations);
bool FM_ActionSource_describe(struct FM_ActionRef, struct FM_ActionDescription *);
/* The revision is the one describe answered earlier in the same call of the router, which has compared
 * the caller's with it; it changes when an option's key or saved name does. */
bool FM_ActionSource_option(struct FM_ActionRef, FM_ActionRevision, size_t, struct FM_ActionChoice *);
enum FM_ActionAdmission FM_ActionSource_apply(struct FM_ActionRef, struct FM_ActionRoute, FM_ActionToken);
enum FM_ActionAdmission FM_ActionSource_begin(struct FM_ActionRef, FM_ActionSession);
enum FM_ActionAdmission FM_ActionSource_preview(struct FM_ActionRef, FM_ActionSession, struct FM_ActionRoute);
enum FM_ActionAdmission FM_ActionSource_commit(struct FM_ActionRef, FM_ActionSession,
    struct FM_ActionRoute, FM_ActionToken);
enum FM_ActionRestore FM_ActionSource_cancel(struct FM_ActionRef, FM_ActionSession);
enum FM_ActionAdmission FM_ActionSource_hold(struct FM_ActionRef, enum FM_ActionHold);
bool FM_ActionSource_shown(struct FM_ActionRef, const struct FM_ActionChoice *);
void FM_ActionSource_save(struct FM_ActionRef);

#endif
