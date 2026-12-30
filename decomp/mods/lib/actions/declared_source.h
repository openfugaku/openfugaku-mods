#ifndef FM_DECLARED_SOURCE_H
#define FM_DECLARED_SOURCE_H

/* FM_ActionSource over the declared FM_ACTIONs (declared.c). */
#include "fm_action_source.h"

bool FM_DeclaredActions_valid(struct FM_ActionRef);
const char *FM_DeclaredActions_name(struct FM_ActionRef);
bool FM_DeclaredActions_enabled(struct FM_ActionRef);
struct FM_ActionRef FM_DeclaredActions_next(struct FM_ActionRef after, unsigned int destinations);
bool FM_DeclaredActions_describe(struct FM_ActionRef, struct FM_ActionDescription *);
bool FM_DeclaredActions_option(struct FM_ActionRef, FM_ActionRevision, size_t, struct FM_ActionChoice *);
enum FM_ActionAdmission FM_DeclaredActions_apply(struct FM_ActionRef, struct FM_ActionRoute, FM_ActionToken);
enum FM_ActionAdmission FM_DeclaredActions_begin(struct FM_ActionRef, FM_ActionSession);
enum FM_ActionAdmission FM_DeclaredActions_preview(struct FM_ActionRef, FM_ActionSession, struct FM_ActionRoute);
enum FM_ActionAdmission FM_DeclaredActions_commit(struct FM_ActionRef, FM_ActionSession,
    struct FM_ActionRoute, FM_ActionToken);
enum FM_ActionRestore FM_DeclaredActions_cancel(struct FM_ActionRef, FM_ActionSession);
enum FM_ActionAdmission FM_DeclaredActions_hold(struct FM_ActionRef, enum FM_ActionHold);
bool FM_DeclaredActions_shown(struct FM_ActionRef, const struct FM_ActionChoice *);
void FM_DeclaredActions_save(struct FM_ActionRef);

#endif
