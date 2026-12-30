#ifndef FM_STOCK_SOURCE_H
#define FM_STOCK_SOURCE_H

/* FM_ActionSource over the stock settings bound by FM_ActionsAttachStock (stock.c). */
#include "fm_action_source.h"

bool FM_StockActions_valid(struct FM_ActionRef);
const char *FM_StockActions_name(struct FM_ActionRef);
bool FM_StockActions_enabled(struct FM_ActionRef);
struct FM_ActionRef FM_StockActions_next(struct FM_ActionRef after, unsigned int destinations);
bool FM_StockActions_describe(struct FM_ActionRef, struct FM_ActionDescription *);
bool FM_StockActions_option(struct FM_ActionRef, FM_ActionRevision, size_t, struct FM_ActionChoice *);
enum FM_ActionAdmission FM_StockActions_apply(struct FM_ActionRef, struct FM_ActionRoute, FM_ActionToken);
enum FM_ActionAdmission FM_StockActions_begin(struct FM_ActionRef, FM_ActionSession);
enum FM_ActionAdmission FM_StockActions_preview(struct FM_ActionRef, FM_ActionSession, struct FM_ActionRoute);
enum FM_ActionAdmission FM_StockActions_commit(struct FM_ActionRef, FM_ActionSession,
    struct FM_ActionRoute, FM_ActionToken);
enum FM_ActionRestore FM_StockActions_cancel(struct FM_ActionRef, FM_ActionSession);
enum FM_ActionAdmission FM_StockActions_hold(struct FM_ActionRef, enum FM_ActionHold);
bool FM_StockActions_shown(struct FM_ActionRef, const struct FM_ActionChoice *);
void FM_StockActions_save(struct FM_ActionRef);

#endif
