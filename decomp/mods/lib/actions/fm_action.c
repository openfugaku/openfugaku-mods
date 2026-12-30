#include "fm_mod_action.h"
#include <limits.h>
#include <string.h>

/* The firmware owns a fixed range of declarations. Standalone menu
 * fixtures supply all ranges, including that one, at runtime. */
#ifdef FM_ACTIONS_REGISTERED_ONLY
enum { DECLARED = 0 };
#else
enum { DECLARED = 1 };
#endif
enum { PROVIDERS = 8 - DECLARED };

static struct {
    const struct FM_ActionProvider *provider;
    uint16_t first, last;
} ranges[PROVIDERS];
static int provider_count;

static const struct FM_ActionProvider *FM_Action_providerFor(FM_ActionId id)
{
    uint16_t number;
    int i;

    if (id == FM_ACTION_NONE) return 0;
    number = FM_Id_number(id);
    /* The linked functions check the declaration number against their
     * table, so they also reject numbers with no registered owner. */
    if (DECLARED && number >= FM_ID_MOD_FIRST && number <= FM_ID_MOD_LAST) return 0;
    for (i = 0; i < provider_count; ++i)
        if (ranges[i].first <= number && number <= ranges[i].last)
            return ranges[i].provider;
    return 0;
}

enum FM_Result FM_Action_registerProvider(const struct FM_ActionProvider *provider,
                                          uint16_t first, uint16_t last)
{
    int i;

    if (!provider || !provider->get || !provider->getOption ||
        !provider->preview || !provider->apply || first > last ||
        (DECLARED && first <= FM_ID_MOD_LAST && last >= FM_ID_MOD_FIRST) ||
        provider_count == PROVIDERS)
        return FM_Result_REJECTED;
    for (i = 0; i < provider_count; ++i)
        if (first <= ranges[i].last && ranges[i].first <= last)
            return FM_Result_REJECTED;
    ranges[provider_count].provider = provider;
    ranges[provider_count].first = first;
    ranges[provider_count].last = last;
    ++provider_count;
    return FM_Result_DONE;
}

enum FM_Result FM_Action_get(FM_ActionId id, struct FM_Action *out)
{
    const struct FM_ActionProvider *provider = FM_Action_providerFor(id);

    if (!out) return FM_Result_REJECTED;
    if (!provider) return DECLARED ? FM_ModAction_get(id, out) : FM_Result_REJECTED;
    return provider->get(provider->self, id, out);
}

enum FM_Result FM_Action_describe(FM_ActionId id, struct FM_Action *out)
{
    if (!out) return FM_Result_REJECTED;
    if (DECLARED && !FM_Action_providerFor(id)) return FM_ModAction_describe(id, out);
    return FM_Action_get(id, out);
}

bool FM_Action_isEnabled(FM_ActionId id)
{
    const struct FM_ActionProvider *provider = FM_Action_providerFor(id);
    struct FM_Action action;
    if (provider && provider->isEnabled) return provider->isEnabled(provider->self, id);
    return FM_Action_get(id, &action) == FM_Result_DONE && action.enabled;
}

enum FM_Result FM_Action_getOption(FM_ActionId id, int index,
                                   struct FM_ActionOption *out)
{
    const struct FM_ActionProvider *provider = FM_Action_providerFor(id);
    struct FM_Action action;
    enum FM_Result result;

    if (!out) return FM_Result_REJECTED;
    if (!provider) return DECLARED ? FM_ModAction_getOption(id, index, out) : FM_Result_REJECTED;
    if (index >= 0)
        return provider->getOption(provider->self, id, index, out);
    result = provider->get(provider->self, id, &action);
    if (result != FM_Result_DONE) return result;
    if (action.count <= 0 || index < -action.count) return FM_Result_REJECTED;
    return provider->getOption(provider->self, id, index + action.count, out);
}

struct FM_ActionReading FM_Action_reading(FM_ActionId id)
{
    const struct FM_ActionProvider *provider = FM_Action_providerFor(id);
    struct FM_ActionReading reading = {id, 0, provider != 0};

    if (!provider) return DECLARED ? FM_ModAction_reading(id) : reading;
    return provider->reading ? provider->reading(provider->self, id) : reading;
}

bool FM_Action_isCurrent(const struct FM_ActionReading *reading)
{
    const struct FM_ActionReading now = FM_Action_reading(reading->id);
    return now.revision && now.revision == reading->revision && now.instance == reading->instance;
}

FM_ActionId FM_Action_find(const char *name)
{
    int i;

    if (!name || !*name) return FM_ACTION_NONE;
    /* Saved Q/Fn names are resolved by the catalog before declarations,
     * the same order as settings enrollment and screen startup. */
    for (i = 0; i < provider_count; ++i) {
        const struct FM_ActionProvider *provider = ranges[i].provider;
        if (provider->find) {
            const FM_ActionId id = provider->find(provider->self, name);
            if (id != FM_ACTION_NONE) return id;
        }
    }
    return DECLARED ? FM_ModAction_find(name) : FM_ACTION_NONE;
}

const char *FM_Action_name(FM_ActionId id)
{
    const struct FM_ActionProvider *provider = FM_Action_providerFor(id);
    if (!provider) return DECLARED ? FM_ModAction_savedName(id) : 0;
    return provider->name ? provider->name(provider->self, id) : 0;
}

FM_ActionId FM_Action_nextAssignable(FM_ActionId after, unsigned int assign)
{
    FM_ActionId next = FM_ACTION_NONE;
    int i;
    if (!assign) return FM_ACTION_NONE;
    if (DECLARED) next = FM_ModAction_next(after, assign);
    for (i = 0; i < provider_count; ++i) {
        const struct FM_ActionProvider *provider = ranges[i].provider;
        if (provider->next) {
            const FM_ActionId id = provider->next(provider->self, after, assign);
            if (id != FM_ACTION_NONE &&
                (next == FM_ACTION_NONE || FM_Id_number(id) < FM_Id_number(next)))
                next = id;
        }
    }
    return next;
}

/* An adapter can supply a faster search. Otherwise both kinds of lookup
 * use the same options a menu reads, including computed and translated rows. */
static int option_index(FM_ActionId id, uint32_t key, const char *name)
{
    const struct FM_ActionProvider *provider = FM_Action_providerFor(id);
    struct FM_Action action;
    struct FM_ActionOption option;

    if (provider) {
        if (name && provider->optionNamed) return provider->optionNamed(provider->self, id, name);
        if (!name && provider->optionIndex) return provider->optionIndex(provider->self, id, key);
    }
    /* Most computed lists key an option by its place. */
    if (!name && key <= INT_MAX && FM_Action_getOption(id, (int)key, &option) == FM_Result_DONE &&
        option.key == key) return (int)key;
    if (FM_Action_get(id, &action) != FM_Result_DONE) return -1;
    for (int i = 0; i < action.count; ++i) {
        if (FM_Action_getOption(id, i, &option) != FM_Result_DONE) continue;
        if (name ? option.name && !strcmp(option.name, name) : option.key == key) return i;
    }
    return -1;
}

int FM_Action_optionIndex(FM_ActionId id, uint32_t key)
{
    return option_index(id, key, 0);
}

int FM_Action_optionNamed(FM_ActionId id, const char *name)
{
    return name && *name ? option_index(id, 0, name) : -1;
}

enum FM_Result FM_Action_preview(FM_ActionId id, uint32_t key)
{
    const struct FM_ActionProvider *provider = FM_Action_providerFor(id);

    if (!provider) return DECLARED ? FM_ModAction_preview(id, key) : FM_Result_REJECTED;
    return provider->preview(provider->self, id, key);
}

enum FM_Result FM_Action_apply(FM_ActionId id, uint32_t key)
{
    const struct FM_ActionProvider *provider = FM_Action_providerFor(id);

    if (!provider) return DECLARED ? FM_ModAction_apply(id, key) : FM_Result_REJECTED;
    return provider->apply(provider->self, id, key);
}

void FM_Action_checkpoint(FM_ActionId id)
{
    if (DECLARED && !FM_Action_providerFor(id)) FM_ModAction_checkpoint(id);
}

void FM_Action_restore(FM_ActionId id)
{
    if (DECLARED && !FM_Action_providerFor(id)) FM_ModAction_restore(id);
}
