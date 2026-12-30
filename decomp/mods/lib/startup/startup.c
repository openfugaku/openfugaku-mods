#include "startup_provider.h"

static int valid_deadline(enum FM_StartupDeadline deadline)
{
    return deadline >= FM_StartupDeadline_NONE &&
           deadline <= FM_StartupDeadline_BEFORE_FIRST_CAPTURE;
}

static unsigned int deadline_bit(enum FM_StartupDeadline deadline)
{
    return 1u << (unsigned int)deadline;
}

static int find_registration(const struct FM_StartupActivation *activation,
                             FM_StartupRegistrationId id)
{
    unsigned int i;
    for (i = 0; i < activation->registration_count; ++i)
        if (activation->registrations[i].id == id) return (int)i;
    return -1;
}

static int valid_activation(const struct FM_StartupActivation *activation)
{
    return activation && activation->registrations && activation->outcomes;
}

enum FM_StartupResult FM_StartupProvider_beginActivation(
    struct FM_StartupActivation *activation,
    const struct FM_StartupRegistration *registrations,
    unsigned int registration_count,
    enum FM_StartupProviderOutcome *outcomes,
    unsigned int outcome_count)
{
    unsigned int i, j;

    if (!activation || (registration_count && !registrations) ||
        (registration_count && !outcomes) || outcome_count < registration_count)
        return FM_StartupResult_REJECTED;
    for (i = 0; i < registration_count; ++i) {
        const struct FM_StartupRegistration *entry = &registrations[i];
        if (!entry->run || !valid_deadline(entry->deadline) ||
            (entry->prerequisite_count && !entry->prerequisites))
            return FM_StartupResult_REJECTED;
        for (j = 0; j < i; ++j)
            if (registrations[j].id == entry->id)
                return FM_StartupResult_REJECTED;
    }
    for (i = 0; i < registration_count; ++i) {
        const struct FM_StartupRegistration *entry = &registrations[i];
        for (j = 0; j < entry->prerequisite_count; ++j) {
            if (entry->prerequisites[j] == entry->id ||
                find_registration(&(struct FM_StartupActivation){
                    .registrations = registrations,
                    .registration_count = registration_count,
                }, entry->prerequisites[j]) < 0)
                return FM_StartupResult_REJECTED;
        }
    }

    for (i = 0; i < registration_count; ++i)
        outcomes[i] = FM_StartupProviderOutcome_WAITING;
    activation->registrations = registrations;
    activation->registration_count = registration_count;
    activation->outcomes = outcomes;
    activation->expired_deadlines = 0;
    return FM_StartupResult_DONE;
}

static int prerequisites_succeeded(const struct FM_StartupActivation *activation,
                                   const struct FM_StartupRegistration *entry)
{
    unsigned int i;
    for (i = 0; i < entry->prerequisite_count; ++i) {
        int prerequisite = find_registration(activation, entry->prerequisites[i]);
        if (prerequisite < 0 ||
            activation->outcomes[prerequisite] != FM_StartupProviderOutcome_DONE)
            return 0;
    }
    return 1;
}

enum FM_StartupResult FM_StartupProvider_runRegistration(
    struct FM_StartupActivation *activation,
    FM_StartupRegistrationId id)
{
    int index;
    const struct FM_StartupRegistration *entry;
    FM_StartupCallback *callback;
    enum FM_StartupResult result;

    if (!valid_activation(activation) ||
        (index = find_registration(activation, id)) < 0)
        return FM_StartupResult_REJECTED;
    entry = &activation->registrations[index];
    if (activation->outcomes[index] == FM_StartupProviderOutcome_DONE)
        return FM_StartupResult_DONE;
    if (activation->outcomes[index] != FM_StartupProviderOutcome_WAITING ||
        (activation->expired_deadlines & deadline_bit(entry->deadline)))
        return FM_StartupResult_REJECTED;

    callback = prerequisites_succeeded(activation, entry) ? entry->run :
                                                            entry->fallback;
    if (!callback) {
        activation->outcomes[index] = FM_StartupProviderOutcome_REJECTED;
        return FM_StartupResult_REJECTED;
    }

    activation->outcomes[index] = FM_StartupProviderOutcome_RUNNING;
    result = callback(entry->context);
    activation->outcomes[index] = result == FM_StartupResult_DONE ?
        FM_StartupProviderOutcome_DONE : FM_StartupProviderOutcome_REJECTED;
    return result;
}

static int awaits_same_delivery(const struct FM_StartupActivation *activation,
                                const struct FM_StartupRegistration *entry)
{
    unsigned int i;
    for (i = 0; i < entry->prerequisite_count; ++i) {
        int index = find_registration(activation, entry->prerequisites[i]);
        if (index >= 0 && activation->registrations[index].delivery == entry->delivery &&
            activation->outcomes[index] == FM_StartupProviderOutcome_WAITING)
            return 1;
    }
    return 0;
}

enum FM_StartupResult FM_StartupProvider_deliver(
    struct FM_StartupActivation *activation,
    FM_StartupDelivery delivery)
{
    unsigned int i;
    int deferred, progressed;
    enum FM_StartupResult outcome = FM_StartupResult_DONE;

    if (!valid_activation(activation)) return FM_StartupResult_REJECTED;
    do {
        deferred = progressed = 0;
        for (i = 0; i < activation->registration_count; ++i) {
            const struct FM_StartupRegistration *entry = &activation->registrations[i];
            if (entry->delivery != delivery) continue;
            if (activation->outcomes[i] == FM_StartupProviderOutcome_REJECTED)
                outcome = FM_StartupResult_REJECTED;
            if (activation->outcomes[i] != FM_StartupProviderOutcome_WAITING) continue;
            if (awaits_same_delivery(activation, entry)) {
                deferred = 1;
                continue;
            }
            if (FM_StartupProvider_runRegistration(activation, entry->id) != FM_StartupResult_DONE)
                outcome = FM_StartupResult_REJECTED;
            progressed = 1;
        }
    } while (deferred && progressed);

    if (!deferred) return outcome;
    /* The remaining registrations depend on one another at this point. */
    for (i = 0; i < activation->registration_count; ++i)
        if (activation->registrations[i].delivery == delivery &&
            activation->outcomes[i] == FM_StartupProviderOutcome_WAITING)
            activation->outcomes[i] = FM_StartupProviderOutcome_REJECTED;
    return FM_StartupResult_REJECTED;
}

enum FM_StartupResult FM_StartupProvider_expireDeadline(
    struct FM_StartupActivation *activation,
    enum FM_StartupDeadline deadline)
{
    unsigned int i;
    enum FM_StartupResult outcome = FM_StartupResult_DONE;

    if (!valid_activation(activation) || !valid_deadline(deadline) ||
        deadline == FM_StartupDeadline_NONE)
        return FM_StartupResult_REJECTED;
    activation->expired_deadlines |= deadline_bit(deadline);
    for (i = 0; i < activation->registration_count; ++i) {
        if (activation->registrations[i].deadline == deadline &&
            activation->outcomes[i] != FM_StartupProviderOutcome_DONE) {
            activation->outcomes[i] = FM_StartupProviderOutcome_REJECTED;
            outcome = FM_StartupResult_REJECTED;
        }
    }
    return outcome;
}

void FM_StartupProvider_runStandalone(const struct FM_StartupRegistration *entry,
                                      unsigned int *refusals)
{
    /* This adapter delivers one callback whose prerequisites are already
     * satisfied by the verified native boundary. */
    if (!entry->run || entry->prerequisite_count || !valid_deadline(entry->deadline) ||
        entry->run(entry->context) != FM_StartupResult_DONE)
        ++*refusals;
}
