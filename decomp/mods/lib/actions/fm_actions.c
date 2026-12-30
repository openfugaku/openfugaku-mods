#include "fm_action_source.h"

#include <string.h>

#define RANGE_LIMIT 8
#define EXTENDER_LIMIT 8
#define OBSERVER_LIMIT 8
#define REQUEST_LIMIT 8

struct Range {
    uint16_t first, last;
};

struct Request {
    FM_ActionToken token;
    struct FM_ActionRef ref;
    enum FM_ActionCompletion completion;
    bool native, dispatching, notifying, released;
};

enum PreviewPhase { PREVIEW_OPEN, PREVIEW_CANCELLING, PREVIEW_DETACHED };

static struct Range ranges[RANGE_LIMIT];
static const struct FM_ActionExtender *extenders[EXTENDER_LIMIT];
static const struct FM_ActionObserver *observers[OBSERVER_LIMIT];
static struct Request requests[REQUEST_LIMIT];
static unsigned int range_count, extender_count, observer_count;
static FM_ActionToken next_token;
static FM_ActionSession next_session;
static struct {
    FM_ActionSession id;
    FM_ActionToken token;
    struct FM_ActionRef ref;
    enum PreviewPhase phase;
} session;

static bool before(struct FM_ActionRef a, struct FM_ActionRef b)
{
    return a.declaration < b.declaration ||
        (a.declaration == b.declaration && a.instance < b.instance);
}

static bool matches(const char *left, const char *right)
{
    return left && right && *left && *right && !strcmp(left, right);
}

static bool contains(const struct Range *range, struct FM_ActionRef ref)
{
    return range->first <= ref.declaration && ref.declaration <= range->last;
}

static bool registered(struct FM_ActionRef ref)
{
    for (unsigned int i = 0; i < range_count; ++i)
        if (contains(&ranges[i], ref))
            return FM_ActionSource_valid(ref);
    return false;
}

static struct FM_ActionRef next_for(const struct Range *range, struct FM_ActionRef after,
    unsigned int destinations)
{
    if (after.declaration > range->last)
        return (struct FM_ActionRef){0};
    /* Skip earlier declarations without skipping instance zero of the first. */
    if (after.declaration < range->first)
        after = (struct FM_ActionRef){range->first - 1, UINT64_MAX};
    const struct FM_ActionRef ref = FM_ActionSource_next(after, destinations);
    if (contains(range, ref) && before(after, ref) && FM_ActionSource_valid(ref))
        return ref;
    return (struct FM_ActionRef){0};
}

static unsigned int named(const struct Range *range, const char *name, struct FM_ActionRef *found)
{
    struct FM_ActionRef ref = {0};
    unsigned int count = 0;
    while ((ref = next_for(range, ref, 0)).declaration) {
        if (matches(FM_ActionSource_name(ref), name)) {
            *found = ref;
            if (++count == 2)
                break;
        }
    }
    return count;
}

bool FM_ActionsRegisterRange(uint16_t first, uint16_t last)
{
    if (!first || first > last || range_count == RANGE_LIMIT)
        return false;
    for (unsigned int i = 0; i < range_count; ++i)
        if (first <= ranges[i].last && ranges[i].first <= last)
            return false;

    const struct Range range = {first, last};
    struct FM_ActionRef ref = next_for(&range, (struct FM_ActionRef){0}, 0);
    if (!ref.declaration)
        return false;
    for (; ref.declaration; ref = next_for(&range, ref, 0)) {
        const char *name = FM_ActionSource_name(ref);
        if (!name || !*name)
            continue;
        struct FM_ActionRef found;
        if (named(&range, name, &found) != 1)
            return false;
        for (unsigned int i = 0; i < range_count; ++i)
            if (named(&ranges[i], name, &found))
                return false;
    }
    ranges[range_count++] = range;
    return true;
}

bool FM_ActionsExtend(const struct FM_ActionExtender *extender)
{
    if (!extender || !extender->target_name || !*extender->target_name || !extender->option_count ||
        !extender->option || !extender->current || !extender->clear || !extender->apply ||
        extender_count == EXTENDER_LIMIT)
        return false;
    for (unsigned int i = 0; i < extender_count; ++i)
        if (extenders[i] == extender)
            return false;
    extenders[extender_count++] = extender;
    return true;
}

struct FM_ActionRef FM_ActionsFind(const char *name)
{
    struct FM_ActionRef found = {0};
    unsigned int count = 0;
    if (name && *name)
        for (unsigned int i = 0; i < range_count; ++i) {
            count += named(&ranges[i], name, &found);
            if (count > 1)
                return (struct FM_ActionRef){0};
        }
    return found;
}

struct FM_ActionRef FM_ActionsNext(struct FM_ActionRef after, unsigned int destinations)
{
    struct FM_ActionRef next = {0};
    if (destinations)
        for (unsigned int i = 0; i < range_count; ++i) {
            const struct FM_ActionRef candidate = next_for(&ranges[i], after, destinations);
            if (candidate.declaration && (!next.declaration || before(candidate, next)))
                next = candidate;
        }
    return next;
}

const char *FM_ActionsName(struct FM_ActionRef ref)
{
    return registered(ref) ? FM_ActionSource_name(ref) : NULL;
}

bool FM_ActionsEnabled(struct FM_ActionRef ref)
{
    return registered(ref) && FM_ActionSource_enabled(ref);
}

struct Options {
    struct FM_ActionRef ref;
    struct FM_ActionDescription action;
    size_t raw_count;
};

static FM_ActionKey extension_key(unsigned int slot, uint32_t key)
{
    return ((FM_ActionKey)(slot + 1) << 32) | key;
}

static bool options_for(struct FM_ActionRef ref, struct Options *options)
{
    if (!registered(ref))
        return false;
    *options = (struct Options){.ref = ref,
        .action = {.current = FM_ACTION_NO_KEY}};
    if (!FM_ActionSource_describe(ref, &options->action))
        return false;
    options->action.saved_name = FM_ActionSource_name(ref);
    options->raw_count = options->action.option_count;
    for (unsigned int i = 0; i < extender_count; ++i) {
        const struct FM_ActionExtender *extender = extenders[i];
        if (!matches(options->action.saved_name, extender->target_name))
            continue;
        if (extender->option_count > SIZE_MAX - options->raw_count)
            return false;
        options->raw_count += extender->option_count;
    }
    return true;
}

static bool raw_option(const struct Options *options, size_t index, struct FM_ActionChoice *out)
{
    *out = (struct FM_ActionChoice){0};
    if (index < options->action.option_count)
        return FM_ActionSource_option(options->ref, options->action.revision, index, out)
            && out->key <= UINT32_MAX && !out->extension;
    index -= options->action.option_count;
    for (unsigned int i = 0; i < extender_count; ++i) {
        const struct FM_ActionExtender *extender = extenders[i];
        if (!matches(options->action.saved_name, extender->target_name))
            continue;
        if (index < extender->option_count) {
            if (!extender->option(extender->context, index, out) || out->key > UINT32_MAX ||
                !out->saved_name || !*out->saved_name)
                return false;
            out->key = extension_key(i, (uint32_t)out->key);
            out->extension = true;
            return true;
        }
        index -= extender->option_count;
    }
    return false;
}

static bool choice_named(const struct FM_ActionChoice *choice, const char *name)
{
    if (matches(choice->saved_name, name))
        return true;
    for (size_t i = 0; i < choice->alias_count; ++i)
        if (matches(choice->aliases[i], name))
            return true;
    return false;
}

static bool collides(const struct FM_ActionChoice *a, const struct FM_ActionChoice *b)
{
    if (a->key == b->key || choice_named(b, a->saved_name))
        return true;
    for (size_t i = 0; i < a->alias_count; ++i)
        if (choice_named(b, a->aliases[i]))
            return true;
    return false;
}

/* Whether another option has this one's key or saved name. */
static bool shares_identity(const struct Options *options, size_t index)
{
    struct FM_ActionChoice option, other;
    char name[64];
    if (!raw_option(options, index, &option))
        return false;
    /* The next read may reuse the text. */
    if (option.saved_name && strlen(option.saved_name) < sizeof name)
        option.saved_name = strcpy(name, option.saved_name);
    for (size_t i = 0; i < options->raw_count; ++i)
        if (i != index && raw_option(options, i, &other) && collides(&option, &other))
            return true;
    return false;
}

/* Comparing every option with the others reads the list once for each. The revision covers what is
 * compared, so the answer is kept for the action last listed. Extensions have no revision: an action
 * with any is compared each time. */
enum { COMPARED_LIMIT = 96, WORD_BITS = 32 };
static struct {
    struct FM_ActionRef ref;
    FM_ActionRevision revision;
    size_t count;
    uint32_t shared[COMPARED_LIMIT / WORD_BITS];
} compared;

static bool withheld(const struct Options *options, size_t index)
{
    const size_t count = options->raw_count;
    if (count != options->action.option_count || count > COMPARED_LIMIT)
        return shares_identity(options, index);
    if (compared.ref.declaration != options->ref.declaration || compared.ref.instance != options->ref.instance ||
        compared.revision != options->action.revision || compared.count != count) {
        memset(&compared, 0, sizeof compared);
        for (size_t i = 0; i < count; ++i)
            if (shares_identity(options, i))
                compared.shared[i / WORD_BITS] |= 1u << i % WORD_BITS;
        compared.ref = options->ref;
        compared.revision = options->action.revision;
        compared.count = count;
    }
    return compared.shared[index / WORD_BITS] >> index % WORD_BITS & 1u;
}

enum Visibility { HIDDEN, SHOWN, COLLISION };

static enum Visibility visibility(const struct Options *options, size_t index,
    struct FM_ActionChoice *out)
{
    /* Resolve collisions before filtering. Hiding one of the two entries
     * must never turn their shared saved name into a working binding. */
    if (withheld(options, index))
        return COLLISION;
    if (!raw_option(options, index, out))
        return HIDDEN;
    return FM_ActionSource_shown(options->ref, out) ? SHOWN : HIDDEN;
}

static bool extension_current(const char *name, struct FM_ActionRef ref, FM_ActionKey *out)
{
    for (unsigned int i = 0; i < extender_count; ++i) {
        const struct FM_ActionExtender *extender = extenders[i];
        uint32_t key;
        if (matches(name, extender->target_name) && extender->current(extender->context, ref, &key)) {
            *out = extension_key(i, key);
            return true;
        }
    }
    return false;
}

bool FM_ActionsDescribe(struct FM_ActionRef ref, struct FM_ActionDescription *out)
{
    struct Options options;
    if (!out || !options_for(ref, &options))
        return false;
    *out = options.action;
    out->option_count = 0;
    out->withheld_count = 0;
    for (size_t i = 0; i < options.raw_count; ++i) {
        struct FM_ActionChoice choice;
        const enum Visibility state = visibility(&options, i, &choice);
        out->option_count += state == SHOWN;
        out->withheld_count += state == COLLISION;
    }
    (void)extension_current(out->saved_name, ref, &out->current);
    return true;
}

bool FM_ActionsCurrent(struct FM_ActionRef ref, FM_ActionKey *out)
{
    struct Options options;
    if (!out || !options_for(ref, &options))
        return false;
    *out = options.action.current;
    (void)extension_current(options.action.saved_name, ref, out);
    return true;
}

bool FM_ActionsOption(struct FM_ActionRef ref, FM_ActionRevision revision, size_t index,
    struct FM_ActionChoice *out)
{
    struct Options options;
    if (!out || !options_for(ref, &options) || revision != options.action.revision)
        return false;
    for (size_t i = 0; i < options.raw_count; ++i)
        if (visibility(&options, i, out) == SHOWN && !index--)
            return true;
    return false;
}

bool FM_ActionsOptionByKey(struct FM_ActionRef ref, struct FM_ActionSelection selection,
    struct FM_ActionChoice *out)
{
    struct Options options;
    if (!out || !options_for(ref, &options) || selection.revision != options.action.revision)
        return false;
    for (size_t i = 0; i < options.raw_count; ++i)
        if (visibility(&options, i, out) == SHOWN && out->key == selection.key)
            return true;
    return false;
}

bool FM_ActionsOptionByName(struct FM_ActionRef ref, FM_ActionRevision revision, const char *name,
    struct FM_ActionChoice *out)
{
    struct Options options;
    if (!out || !name || !*name || !options_for(ref, &options) || revision != options.action.revision)
        return false;
    for (size_t i = 0; i < options.raw_count; ++i)
        if (visibility(&options, i, out) == SHOWN && choice_named(out, name))
            return true;
    return false;
}

static enum FM_ActionAdmission route_for(struct FM_ActionRef ref, struct FM_ActionSelection selection,
    struct FM_ActionRoute *route)
{
    struct Options options;
    if (!options_for(ref, &options) || selection.revision != options.action.revision)
        return FM_ACTION_REJECTED;
    *route = (struct FM_ActionRoute){.revision = selection.revision};
    if (options.action.type == FM_ACTION_COMMAND) {
        if (selection.key != FM_ACTION_NO_KEY)
            return FM_ACTION_REJECTED;
    } else {
        struct FM_ActionChoice choice;
        if (!FM_ActionsOptionByKey(ref, selection, &choice) || !choice.allowed)
            return FM_ACTION_REJECTED;
        route->key = (uint32_t)choice.key;
        if (choice.extension) {
            const uint64_t slot = choice.key >> 32;
            if (!slot || slot > extender_count)
                return FM_ACTION_REJECTED;
            route->extender = extenders[slot - 1];
            route->native_key = choice.native_key;
        } else {
            route->native_key = route->key;
        }
    }
    return FM_ActionSource_enabled(ref) ? FM_ACTION_ACCEPTED : FM_ACTION_REFUSED;
}

static struct Request *request_for(FM_ActionToken token)
{
    if (token)
        for (unsigned int i = 0; i < REQUEST_LIMIT; ++i)
            if (requests[i].token == token)
                return &requests[i];
    return NULL;
}

static struct Request *allocate_request(struct FM_ActionRef ref, bool native)
{
    for (unsigned int i = 0; i < REQUEST_LIMIT; ++i) {
        struct Request *request = &requests[i];
        if (request->token)
            continue;
        do {
            ++next_token;
        } while (!next_token || request_for(next_token));
        *request = (struct Request){.token = next_token,
            .ref = ref, .native = native, .dispatching = true};
        return request;
    }
    return NULL;
}

/* An extension may stop reporting itself once the native value it stood for
 * is chosen again: clear every one of the action, then tell observers. */
static void clear_extensions(struct FM_ActionRef ref)
{
    const char *name = FM_ActionSource_name(ref);
    for (unsigned int i = 0; i < extender_count; ++i) {
        const struct FM_ActionExtender *extender = extenders[i];
        if (matches(name, extender->target_name))
            extender->clear(extender->context, ref);
    }
    for (unsigned int i = 0; i < observer_count; ++i)
        if (observers[i]->native_chosen)
            observers[i]->native_chosen(observers[i]->context, ref);
}

static void publish_completion(struct Request *request)
{
    const FM_ActionToken token = request->token;
    const enum FM_ActionCompletion completion = request->completion;
    const struct FM_ActionRef ref = request->ref;
    request->notifying = true;
    if (session.id && session.phase == PREVIEW_DETACHED && session.token == token)
        session.id = 0;
    if (completion == FM_ACTION_COMMITTED) {
        if (request->native)
            clear_extensions(ref);
        FM_ActionSource_save(ref);
    }
    FM_ActionsChanged(ref);
    for (unsigned int i = 0; i < observer_count; ++i)
        if (observers[i]->completed)
            observers[i]->completed(observers[i]->context, token, completion);
    request->notifying = false;
    if (request->released)
        request->token = 0;
}

static struct FM_ActionRequest dispatch(struct FM_ActionRef ref, struct FM_ActionSelection selection,
    FM_ActionSession commit)
{
    struct FM_ActionRoute route;
    enum FM_ActionAdmission admission = route_for(ref, selection, &route);
    if (admission != FM_ACTION_ACCEPTED)
        return (struct FM_ActionRequest){.admission = admission};
    struct Request *request = allocate_request(ref, !route.extender);
    if (!request)
        return (struct FM_ActionRequest){.admission = FM_ACTION_REFUSED};
    const FM_ActionToken token = request->token;
    admission = commit ? FM_ActionSource_commit(ref, commit, route, token) :
        FM_ActionSource_apply(ref, route, token);
    if (admission != FM_ACTION_ACCEPTED) {
        request->token = 0;
        return (struct FM_ActionRequest){.admission = admission};
    }
    if (commit) {
        session.phase = PREVIEW_DETACHED;
        session.token = token;
    }
    request->dispatching = false;
    if (request->completion != FM_ACTION_PENDING)
        publish_completion(request);
    return (struct FM_ActionRequest){admission, token};
}

struct FM_ActionRequest FM_ActionsApply(struct FM_ActionRef ref, struct FM_ActionSelection selection)
{
    if (session.id)
        return (struct FM_ActionRequest){.admission = FM_ACTION_REFUSED};
    return dispatch(ref, selection, 0);
}

bool FM_ActionsOutcome(FM_ActionToken token, enum FM_ActionCompletion *out)
{
    const struct Request *request = request_for(token);
    if (!request || !out || request->dispatching)
        return false;
    *out = request->completion;
    return true;
}

bool FM_ActionsComplete(FM_ActionToken token, enum FM_ActionCompletion completion)
{
    struct Request *request = request_for(token);
    if (!request || request->completion != FM_ACTION_PENDING ||
        completion < FM_ACTION_COMMITTED || completion > FM_ACTION_SUPERSEDED)
        return false;
    request->completion = completion;
    if (!request->dispatching)
        publish_completion(request);
    return true;
}

void FM_ActionsRelease(FM_ActionToken token)
{
    struct Request *request = request_for(token);
    if (request && !request->dispatching && request->completion != FM_ACTION_PENDING) {
        if (request->notifying)
            request->released = true;
        else
            request->token = 0;
    }
}

enum FM_ActionAdmission FM_ActionsBegin(struct FM_ActionRef ref, FM_ActionSession *out)
{
    if (!out)
        return FM_ACTION_REJECTED;
    *out = 0;
    if (session.id)
        return FM_ACTION_REFUSED;
    struct FM_ActionDescription action;
    if (!registered(ref) || !FM_ActionSource_describe(ref, &action) || !action.previews)
        return FM_ACTION_REJECTED;
    if (!FM_ActionSource_enabled(ref))
        return FM_ACTION_REFUSED;
    if (!++next_session)
        ++next_session;
    session.id = next_session;
    session.ref = ref;
    session.phase = PREVIEW_OPEN;
    const enum FM_ActionAdmission result = FM_ActionSource_begin(ref, session.id);
    if (result == FM_ACTION_ACCEPTED)
        *out = session.id;
    else
        session.id = 0;
    return result;
}

enum FM_ActionAdmission FM_ActionsPreview(FM_ActionSession id, struct FM_ActionSelection selection)
{
    if (!id || id != session.id || session.phase != PREVIEW_OPEN)
        return FM_ACTION_REJECTED;
    struct FM_ActionRoute route;
    const enum FM_ActionAdmission result = route_for(session.ref, selection, &route);
    if (result != FM_ACTION_ACCEPTED)
        return result;
    return FM_ActionSource_preview(session.ref, id, route);
}

struct FM_ActionRequest FM_ActionsCommit(FM_ActionSession id, struct FM_ActionSelection selection)
{
    if (!id || id != session.id || session.phase != PREVIEW_OPEN)
        return (struct FM_ActionRequest){.admission = FM_ACTION_REJECTED};
    return dispatch(session.ref, selection, id);
}

enum FM_ActionRestore FM_ActionsCancel(FM_ActionSession id)
{
    if (!id || id != session.id || session.phase == PREVIEW_DETACHED)
        return FM_ACTION_RESTORE_FAILED;
    if (session.phase == PREVIEW_CANCELLING)
        return FM_ACTION_RESTORING;
    session.phase = PREVIEW_CANCELLING;
    const enum FM_ActionRestore result = FM_ActionSource_cancel(session.ref, id);
    if (result != FM_ACTION_RESTORING)
        FM_ActionsRestored(id, result);
    return result;
}

bool FM_ActionsRestored(FM_ActionSession id, enum FM_ActionRestore result)
{
    if (!id || id != session.id || session.phase != PREVIEW_CANCELLING ||
        (result != FM_ACTION_RESTORED && result != FM_ACTION_RESTORE_FAILED))
        return false;
    const struct FM_ActionRef ref = session.ref;
    session.id = 0;
    FM_ActionsChanged(ref);
    for (unsigned int i = 0; i < observer_count; ++i)
        if (observers[i]->restored)
            observers[i]->restored(observers[i]->context, id, result);
    return true;
}

bool FM_ActionsCanTakeOver(void)
{
    return !session.id;
}

enum FM_ActionAdmission FM_ActionsHeld(struct FM_ActionRef ref, enum FM_ActionHold phase)
{
    struct FM_ActionDescription action;
    if (!registered(ref) || phase < FM_ACTION_PRESS || phase > FM_ACTION_CANCEL ||
        !FM_ActionSource_describe(ref, &action) || !action.held)
        return FM_ACTION_REJECTED;
    return FM_ActionSource_hold(ref, phase);
}

bool FM_ActionsObserve(const struct FM_ActionObserver *observer)
{
    if (!observer || observer_count == OBSERVER_LIMIT)
        return false;
    for (unsigned int i = 0; i < observer_count; ++i)
        if (observers[i] == observer)
            return false;
    observers[observer_count++] = observer;
    return true;
}

void FM_ActionsNativeChosen(struct FM_ActionRef ref)
{
    if (!registered(ref))
        return;
    clear_extensions(ref);
    FM_ActionsChanged(ref);
}

void FM_ActionsChanged(struct FM_ActionRef ref)
{
    if (ref.declaration && !registered(ref))
        return;
    for (unsigned int i = 0; i < observer_count; ++i)
        if (observers[i]->changed)
            observers[i]->changed(observers[i]->context, ref);
}
