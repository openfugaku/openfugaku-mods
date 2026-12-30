#include "actions_host.h"
#include "fm_action_source.h"

#include <assert.h>
#include <string.h>

struct HostValue host_value = {
    .revision = 1, .instance = HOST_INSTANCE, .committed = HOST_OFF, .shown = HOST_OFF,
};
struct HostHeld host_held = {.name = "held", .instance = HOST_INSTANCE};

bool FM_ActionSource_valid(struct FM_ActionRef ref)
{
    return (ref.declaration == HOST_VALUE && ref.instance == host_value.instance) ||
           (ref.declaration == HOST_HELD && ref.instance == host_held.instance);
}

const char *FM_ActionSource_name(struct FM_ActionRef ref)
{
    if (ref.declaration == HOST_HELD) return host_held.name;
    return ref.declaration == HOST_VALUE ? "snapshot-value" : NULL;
}

bool FM_ActionSource_enabled(struct FM_ActionRef ref)
{
    if (ref.declaration == HOST_HELD) return !host_held.deny;
    return ref.declaration == HOST_VALUE && !host_value.disabled;
}

struct FM_ActionRef FM_ActionSource_next(struct FM_ActionRef after, unsigned int destinations)
{
    const struct FM_ActionRef refs[] = {{HOST_HELD, host_held.instance}, {HOST_VALUE, host_value.instance}};
    if (!destinations || (destinations & FM_ACTION_DESTINATION_Q))
        for (size_t i = 0; i < sizeof refs / sizeof refs[0]; ++i)
            if (refs[i].declaration > after.declaration ||
                (refs[i].declaration == after.declaration && refs[i].instance > after.instance))
                return refs[i];
    return (struct FM_ActionRef){0};
}

bool FM_ActionSource_describe(struct FM_ActionRef ref, struct FM_ActionDescription *out)
{
    if (ref.declaration == HOST_HELD) {
        *out = (struct FM_ActionDescription){.type = FM_ACTION_COMMAND, .held = true,
            .enabled = !host_held.deny, .current = FM_ACTION_NO_KEY};
        return true;
    }
    struct HostValue *value = &host_value;
    ++value->descriptions;
    *out = (struct FM_ActionDescription){.type = FM_ACTION_CHOICE, .enabled = !value->disabled,
        .busy = value->pending != 0, .previews = true, .option_count = 2,
        .revision = value->revision, .current = value->committed, .label = {.utf8 = "Value"}};
    return true;
}

bool FM_ActionSource_option(struct FM_ActionRef ref, FM_ActionRevision revision, size_t index,
    struct FM_ActionChoice *out)
{
    struct HostValue *value = &host_value;
    static const char *const off_alias[] = {"41"};
    static const char *const on_alias[] = {"42"};
    if (ref.declaration != HOST_VALUE) return false;
    ++value->options;
    if (revision != value->revision || index > 1)
        return false;
    *out = (struct FM_ActionChoice){.key = index ? HOST_ON : HOST_OFF, .allowed = true,
        .saved_name = index && !value->collide_native ? "on" : "off",
        .aliases = index ? on_alias : off_alias, .alias_count = 1};
    return true;
}

enum FM_ActionAdmission FM_ActionSource_apply(struct FM_ActionRef ref,
    struct FM_ActionRoute route, FM_ActionToken token)
{
    struct HostValue *value = &host_value;
    if (ref.declaration == HOST_HELD) {
        assert(FM_ActionsComplete(token, FM_ACTION_COMMITTED));
        return FM_ACTION_ACCEPTED;
    }
    if (value->refuse)
        return FM_ACTION_REFUSED;
    if (value->context_lost)
        return FM_ACTION_REJECTED;
    if (route.extender) {
        value->stand_in = route.native_key;
        return route.extender->apply(route.extender->context, ref, route.key, token);
    }
    const FM_ActionToken superseded = value->pending;
    value->pending = token;
    value->requested = route.key;
    if (superseded)
        assert(FM_ActionsComplete(superseded, FM_ACTION_SUPERSEDED));
    if (!value->defer)
        host_finish(FM_ACTION_COMMITTED);
    return FM_ACTION_ACCEPTED;
}

enum FM_ActionAdmission FM_ActionSource_begin(struct FM_ActionRef ref, FM_ActionSession session)
{
    struct HostValue *value = &host_value;
    assert(ref.declaration == HOST_VALUE);
    (void)session;
    if (value->pending)
        return FM_ACTION_REFUSED;
    value->shown = value->committed;
    return FM_ACTION_ACCEPTED;
}

enum FM_ActionAdmission FM_ActionSource_preview(struct FM_ActionRef ref, FM_ActionSession session,
    struct FM_ActionRoute route)
{
    struct HostValue *value = &host_value;
    if (route.extender) {
        value->stand_in = route.native_key;
        return route.extender->preview(route.extender->context, ref, session, route.key);
    }
    value->shown = route.key;
    return FM_ACTION_ACCEPTED;
}

enum FM_ActionAdmission FM_ActionSource_commit(struct FM_ActionRef ref, FM_ActionSession session,
    struct FM_ActionRoute route, FM_ActionToken token)
{
    struct HostValue *value = &host_value;
    (void)session;
    if (value->context_lost) {
        value->shown = value->committed;
        assert(FM_ActionsComplete(token, FM_ACTION_FAILED));
        return FM_ACTION_ACCEPTED;
    }
    return FM_ActionSource_apply(ref, route, token);
}

enum FM_ActionRestore FM_ActionSource_cancel(struct FM_ActionRef ref, FM_ActionSession session)
{
    struct HostValue *value = &host_value;
    assert(ref.declaration == HOST_VALUE);
    if (value->context_lost)
        return FM_ACTION_RESTORE_FAILED;
    if (value->defer_cancel) {
        value->restoring = session;
        return FM_ACTION_RESTORING;
    }
    value->shown = value->committed;
    return FM_ACTION_RESTORED;
}

enum FM_ActionAdmission FM_ActionSource_hold(struct FM_ActionRef ref, enum FM_ActionHold phase)
{
    struct HostHeld *held = &host_held;
    assert(ref.declaration == HOST_HELD && ref.instance == held->instance);
    assert(held->count < sizeof(held->phases) / sizeof(held->phases[0]));
    held->phases[held->count++] = phase;
    return phase == FM_ACTION_PRESS && held->deny ? FM_ACTION_REFUSED : FM_ACTION_ACCEPTED;
}

bool FM_ActionSource_shown(struct FM_ActionRef ref, const struct FM_ActionChoice *choice)
{
    return ref.declaration != HOST_VALUE || !choice->extension || !host_value.hide_extension;
}

void FM_ActionSource_save(struct FM_ActionRef ref)
{
    if (ref.declaration == HOST_VALUE)
        ++host_value.saves;
}

void host_finish(enum FM_ActionCompletion completion)
{
    const FM_ActionToken token = host_value.pending;
    host_value.pending = 0;
    if (completion == FM_ACTION_COMMITTED)
        host_value.committed = host_value.requested;
    host_value.shown = host_value.committed;
    assert(FM_ActionsComplete(token, completion));
}

void host_restore(void)
{
    const FM_ActionSession session = host_value.restoring;
    host_value.restoring = 0;
    host_value.shown = host_value.committed;
    assert(FM_ActionsRestored(session, FM_ACTION_RESTORED));
}

static bool extension_option(void *context, size_t index, struct FM_ActionChoice *out)
{
    const struct HostExtension *ext = context;
    if (index)
        return false;
    *out = (struct FM_ActionChoice){.key = 7, .allowed = true,
        .native_key = ext->stand_in, .saved_name = ext->name, .aliases = &ext->alias,
        .alias_count = ext->alias != NULL};
    return true;
}

static bool extension_current(void *context, struct FM_ActionRef ref, uint32_t *key)
{
    (void)ref;
    *key = 7;
    return ((struct HostExtension *)context)->active;
}

static void extension_clear(void *context, struct FM_ActionRef ref)
{
    struct HostExtension *ext = context;
    (void)ref;
    ext->active = false;
    ++ext->cleared;
}

static enum FM_ActionAdmission extension_preview(void *context, struct FM_ActionRef ref,
    FM_ActionSession session, uint32_t key)
{
    (void)ref;
    (void)session;
    ((struct HostExtension *)context)->shown = key;
    return FM_ACTION_ACCEPTED;
}

static enum FM_ActionAdmission extension_apply(void *context, struct FM_ActionRef ref,
    uint32_t key, FM_ActionToken token)
{
    struct HostExtension *ext = context;
    (void)ref;
    if (key != 7)
        return FM_ACTION_REJECTED;
    ext->active = true;
    ++ext->applied;
    assert(FM_ActionsComplete(token, FM_ACTION_COMMITTED));
    return FM_ACTION_ACCEPTED;
}

struct FM_ActionExtender host_extension(struct HostExtension *extension, const char *target)
{
    return (struct FM_ActionExtender){.context = extension, .target_name = target, .option_count = 1,
        .option = extension_option, .current = extension_current, .clear = extension_clear,
        .preview = extension_preview, .apply = extension_apply};
}
