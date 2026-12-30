#ifndef FM_STARTUP_PROVIDER_H
#define FM_STARTUP_PROVIDER_H

/* Private provider/diagnostic contract. It intentionally has no generic
 * runtime status query for feature callers. */
#include "fm_startup.h"

enum FM_StartupProviderOutcome {
    FM_StartupProviderOutcome_WAITING,
    FM_StartupProviderOutcome_RUNNING,
    FM_StartupProviderOutcome_DONE,
    FM_StartupProviderOutcome_REJECTED,
};

/* Each provider owns an activation and an outcome slice sized to its
 * declaration table. Startup reserves no fixed global table or RAM. */
struct FM_StartupActivation {
    const struct FM_StartupRegistration *registrations;
    unsigned int registration_count;
    enum FM_StartupProviderOutcome *outcomes;
    unsigned int expired_deadlines;
};

/* Begin one boot or runtime INIT activation over immutable declarations and
 * provider-owned outcome storage. */
enum FM_StartupResult FM_StartupProvider_beginActivation(
    struct FM_StartupActivation *activation,
    const struct FM_StartupRegistration *registrations,
    unsigned int registration_count,
    enum FM_StartupProviderOutcome *outcomes,
    unsigned int outcome_count);

/* Direct result-aware runner hook, suitable for the existing init.S runner.
 * It executes only the chosen registration; the provider still owns its site. */
enum FM_StartupResult FM_StartupProvider_runRegistration(
    struct FM_StartupActivation *activation,
    FM_StartupRegistrationId id);
enum FM_StartupResult FM_StartupProvider_deliver(
    struct FM_StartupActivation *activation,
    FM_StartupDelivery delivery);
enum FM_StartupResult FM_StartupProvider_expireDeadline(
    struct FM_StartupActivation *activation,
    enum FM_StartupDeadline deadline);

/* The provider checks the overlay owner's successful load result before
 * sending Background. The owner retains ownership of overlay readiness. */
enum FM_StartupResult FM_StartupProvider_backgroundAfterOverlay(
    struct FM_StartupActivation *activation,
    FM_StartupDelivery background,
    enum FM_StartupResult overlay_load_result);

#endif
