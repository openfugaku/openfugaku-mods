/* Sends each action reference to what serves its declaration number. */
#include "declared_source.h"
#include "stock_source.h"
#include "fm_id.h"

static bool declared(struct FM_ActionRef ref)
{
    return ref.declaration >= FM_ID_MOD_FIRST && ref.declaration <= FM_ID_MOD_LAST;
}

bool FM_ActionSource_valid(struct FM_ActionRef ref)
{
    return declared(ref) ? FM_DeclaredActions_valid(ref) :
        FM_StockActions_valid(ref);
}

const char *FM_ActionSource_name(struct FM_ActionRef ref)
{
    return declared(ref) ? FM_DeclaredActions_name(ref) :
        FM_StockActions_name(ref);
}

bool FM_ActionSource_enabled(struct FM_ActionRef ref)
{
    return declared(ref) ? FM_DeclaredActions_enabled(ref) :
        FM_StockActions_enabled(ref);
}

bool FM_ActionSource_describe(struct FM_ActionRef ref, struct FM_ActionDescription *out)
{
    return declared(ref) ? FM_DeclaredActions_describe(ref, out) :
        FM_StockActions_describe(ref, out);
}

bool FM_ActionSource_option(struct FM_ActionRef ref,
    FM_ActionRevision revision, size_t index, struct FM_ActionChoice *out)
{
    return declared(ref) ? FM_DeclaredActions_option(ref, revision, index, out) :
        FM_StockActions_option(ref, revision, index, out);
}

enum FM_ActionAdmission FM_ActionSource_apply(struct FM_ActionRef ref,
    struct FM_ActionRoute route, FM_ActionToken token)
{
    return declared(ref) ? FM_DeclaredActions_apply(ref, route, token) :
        FM_StockActions_apply(ref, route, token);
}

enum FM_ActionAdmission FM_ActionSource_begin(struct FM_ActionRef ref, FM_ActionSession session)
{
    return declared(ref) ? FM_DeclaredActions_begin(ref, session) :
        FM_StockActions_begin(ref, session);
}

enum FM_ActionAdmission FM_ActionSource_preview(struct FM_ActionRef ref,
    FM_ActionSession session, struct FM_ActionRoute route)
{
    return declared(ref) ? FM_DeclaredActions_preview(ref, session, route) :
        FM_StockActions_preview(ref, session, route);
}

enum FM_ActionAdmission FM_ActionSource_commit(struct FM_ActionRef ref,
    FM_ActionSession session, struct FM_ActionRoute route, FM_ActionToken token)
{
    return declared(ref) ? FM_DeclaredActions_commit(ref, session, route, token) :
        FM_StockActions_commit(ref, session, route, token);
}

enum FM_ActionRestore FM_ActionSource_cancel(struct FM_ActionRef ref, FM_ActionSession session)
{
    return declared(ref) ? FM_DeclaredActions_cancel(ref, session) :
        FM_StockActions_cancel(ref, session);
}

enum FM_ActionAdmission FM_ActionSource_hold(struct FM_ActionRef ref, enum FM_ActionHold phase)
{
    return declared(ref) ? FM_DeclaredActions_hold(ref, phase) :
        FM_StockActions_hold(ref, phase);
}

bool FM_ActionSource_shown(struct FM_ActionRef ref, const struct FM_ActionChoice *choice)
{
    return declared(ref) ? FM_DeclaredActions_shown(ref, choice) :
        FM_StockActions_shown(ref, choice);
}

void FM_ActionSource_save(struct FM_ActionRef ref)
{
    if (declared(ref))
        FM_DeclaredActions_save(ref);
    else
        FM_StockActions_save(ref);
}

/* Enumeration follows declaration numbers. Stock settings' numbers lie on both
 * sides of the mods': an action of the camera's own can come after them (stock
 * DRIVE, lib/drive-action). The router asks for one published range at a time. */
struct FM_ActionRef FM_ActionSource_next(struct FM_ActionRef after, unsigned int destinations)
{
    struct FM_ActionRef ref;
    if (after.declaration < FM_ID_MOD_FIRST) {
        ref = FM_StockActions_next(after, destinations);
        if (ref.declaration && ref.declaration < FM_ID_MOD_FIRST) return ref;
    }
    if (after.declaration <= FM_ID_MOD_LAST) {
        ref = FM_DeclaredActions_next(after, destinations);
        if (ref.declaration) return ref;
        after = (struct FM_ActionRef){FM_ID_MOD_LAST, UINT64_MAX};
    }
    return FM_StockActions_next(after, destinations);
}
