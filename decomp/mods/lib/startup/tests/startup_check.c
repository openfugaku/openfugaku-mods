#include "fm_startup.h"
#include "startup_provider.h"
#include "startup_host.h"
#include "utest.h"

enum { DELIVERY_EARLY = 1, DELIVERY_LATE = 2, DELIVERY_BACKGROUND = 3 };
enum { REGISTRATION_EARLY = 10, REGISTRATION_LATE = 11,
       REGISTRATION_BACKGROUND = 12 };

static struct FM_StartupActivation activation;
static enum FM_StartupProviderOutcome outcomes[4];
static int calls[3];
static enum FM_StartupResult early_result;

static enum FM_StartupResult early(void *context)
{
    (void)context;
    ++calls[0];
    return early_result;
}

static enum FM_StartupResult late(void *context)
{
    (void)context;
    ++calls[1];
    return FM_StartupResult_DONE;
}

static enum FM_StartupResult fallback(void *context)
{
    (void)context;
    ++calls[2];
    return FM_StartupResult_DONE;
}

static void reset(void)
{
    calls[0] = calls[1] = calls[2] = 0;
    early_result = FM_StartupResult_DONE;
}

static enum FM_StartupResult begin(
    const struct FM_StartupRegistration *registrations, unsigned int count)
{
    return FM_StartupProvider_beginActivation(
        &activation, registrations, count, outcomes,
        sizeof(outcomes) / sizeof(outcomes[0]));
}

UTEST(startup, prerequisites_gate_execution_and_success_is_returned)
{
    FM_StartupRegistrationId prerequisite = REGISTRATION_EARLY;
    struct FM_StartupRegistration registrations[] = {
        {REGISTRATION_EARLY, DELIVERY_EARLY, FM_StartupDeadline_NONE,
         0, 0, early, 0, 0},
        {REGISTRATION_LATE, DELIVERY_LATE, FM_StartupDeadline_NONE,
         &prerequisite, 1, late, 0, 0},
    };

    reset();
    ASSERT_EQ(FM_StartupResult_DONE, begin(registrations, 2));
    ASSERT_EQ(FM_StartupResult_DONE,
              FM_StartupHost_deliverBoundary(&activation, DELIVERY_EARLY,
                                              FM_StartupDeadline_NONE));
    ASSERT_EQ(FM_StartupResult_DONE,
              FM_StartupHost_deliverBoundary(&activation, DELIVERY_LATE,
                                              FM_StartupDeadline_NONE));
    ASSERT_EQ(1, calls[0]);
    ASSERT_EQ(1, calls[1]);
    ASSERT_EQ(0, calls[2]);
}

UTEST(startup, prerequisite_at_same_point_runs_before_its_dependent)
{
    FM_StartupRegistrationId prerequisite = REGISTRATION_EARLY;
    struct FM_StartupRegistration registrations[] = {
        {REGISTRATION_LATE, DELIVERY_EARLY, FM_StartupDeadline_NONE,
         &prerequisite, 1, late, 0, 0},
        {REGISTRATION_EARLY, DELIVERY_EARLY, FM_StartupDeadline_NONE,
         0, 0, early, 0, 0},
    };

    reset();
    ASSERT_EQ(FM_StartupResult_DONE, begin(registrations, 2));
    ASSERT_EQ(FM_StartupResult_DONE,
              FM_StartupHost_deliverBoundary(&activation, DELIVERY_EARLY,
                                              FM_StartupDeadline_NONE));
    ASSERT_EQ(1, calls[0]);
    ASSERT_EQ(1, calls[1]);
}

UTEST(startup, cyclic_prerequisites_are_refused)
{
    FM_StartupRegistrationId prerequisite[] = {REGISTRATION_LATE, REGISTRATION_EARLY};
    struct FM_StartupRegistration registrations[] = {
        {REGISTRATION_EARLY, DELIVERY_EARLY, FM_StartupDeadline_NONE,
         &prerequisite[0], 1, early, 0, 0},
        {REGISTRATION_LATE, DELIVERY_EARLY, FM_StartupDeadline_NONE,
         &prerequisite[1], 1, late, 0, 0},
    };

    reset();
    ASSERT_EQ(FM_StartupResult_DONE, begin(registrations, 2));
    ASSERT_EQ(FM_StartupResult_REJECTED,
              FM_StartupHost_deliverBoundary(&activation, DELIVERY_EARLY,
                                              FM_StartupDeadline_NONE));
    ASSERT_EQ(FM_StartupProviderOutcome_REJECTED, outcomes[0]);
    ASSERT_EQ(FM_StartupProviderOutcome_REJECTED, outcomes[1]);
    ASSERT_EQ(0, calls[0]);
    ASSERT_EQ(0, calls[1]);
}

UTEST(startup, rejected_prerequisite_uses_declared_fallback)
{
    FM_StartupRegistrationId prerequisite = REGISTRATION_EARLY;
    struct FM_StartupRegistration registrations[] = {
        {REGISTRATION_EARLY, DELIVERY_EARLY, FM_StartupDeadline_NONE,
         0, 0, early, 0, 0},
        {REGISTRATION_LATE, DELIVERY_LATE, FM_StartupDeadline_NONE,
         &prerequisite, 1, late, fallback, 0},
    };

    reset();
    early_result = FM_StartupResult_REJECTED;
    ASSERT_EQ(FM_StartupResult_DONE, begin(registrations, 2));
    ASSERT_EQ(FM_StartupResult_REJECTED,
              FM_StartupHost_deliverBoundary(&activation, DELIVERY_EARLY,
                                              FM_StartupDeadline_NONE));
    ASSERT_EQ(FM_StartupResult_DONE,
              FM_StartupHost_deliverBoundary(&activation, DELIVERY_LATE,
                                              FM_StartupDeadline_NONE));
    ASSERT_EQ(0, calls[1]);
    ASSERT_EQ(1, calls[2]);
}

UTEST(startup, missed_deadline_permanently_refuses_late_execution)
{
    struct FM_StartupRegistration value = {
        REGISTRATION_EARLY, DELIVERY_LATE,
        FM_StartupDeadline_BEFORE_FIRST_CAPTURE, 0, 0, early, 0, 0
    };

    reset();
    ASSERT_EQ(FM_StartupResult_DONE, begin(&value, 1));
    ASSERT_EQ(FM_StartupResult_REJECTED,
              FM_StartupHost_deliverBoundary(
                  &activation, DELIVERY_EARLY,
                  FM_StartupDeadline_BEFORE_FIRST_CAPTURE));
    ASSERT_EQ(FM_StartupResult_REJECTED,
              FM_StartupProvider_runRegistration(&activation,
                                                  REGISTRATION_EARLY));
    ASSERT_EQ(0, calls[0]);
}

UTEST(startup, refusal_checks_storage_duplicates_and_bad_prerequisite_sets)
{
    FM_StartupRegistrationId missing = 99;
    struct FM_StartupRegistration duplicate[] = {
        {REGISTRATION_EARLY, DELIVERY_EARLY, FM_StartupDeadline_NONE,
         0, 0, early, 0, 0},
        {REGISTRATION_EARLY, DELIVERY_LATE, FM_StartupDeadline_NONE,
         0, 0, late, 0, 0},
    };
    struct FM_StartupRegistration invalid = {
        REGISTRATION_LATE, DELIVERY_LATE, FM_StartupDeadline_NONE,
        0, 1, late, 0, 0
    };
    struct FM_StartupRegistration unknown_prerequisite = {
        REGISTRATION_LATE, DELIVERY_LATE, FM_StartupDeadline_NONE,
        &missing, 1, late, 0, 0
    };

    ASSERT_EQ(FM_StartupResult_REJECTED,
              FM_StartupProvider_beginActivation(&activation, &invalid, 1,
                                                  outcomes, 0));
    ASSERT_EQ(FM_StartupResult_REJECTED, begin(duplicate, 2));
    ASSERT_EQ(FM_StartupResult_REJECTED, begin(&invalid, 1));
    ASSERT_EQ(FM_StartupResult_REJECTED,
              begin(&unknown_prerequisite, 1));
}

UTEST(startup, activation_reenrollment_runs_again_with_fresh_results)
{
    struct FM_StartupRegistration value = {
        REGISTRATION_EARLY, DELIVERY_EARLY, FM_StartupDeadline_NONE,
        0, 0, early, 0, 0
    };

    reset();
    ASSERT_EQ(FM_StartupResult_DONE, begin(&value, 1));
    ASSERT_EQ(FM_StartupResult_DONE,
              FM_StartupHost_deliverBoundary(&activation, DELIVERY_EARLY,
                                              FM_StartupDeadline_NONE));
    ASSERT_EQ(FM_StartupResult_DONE, begin(&value, 1));
    ASSERT_EQ(FM_StartupResult_DONE,
              FM_StartupHost_deliverBoundary(&activation, DELIVERY_EARLY,
                                              FM_StartupDeadline_NONE));
    ASSERT_EQ(2, calls[0]);
}

UTEST(startup, background_waits_for_overlay_owner_success)
{
    struct FM_StartupRegistration value = {
        REGISTRATION_BACKGROUND, DELIVERY_BACKGROUND,
        FM_StartupDeadline_NONE, 0, 0, late, 0, 0
    };

    reset();
    ASSERT_EQ(FM_StartupResult_DONE, begin(&value, 1));
    ASSERT_EQ(FM_StartupResult_REJECTED,
              FM_StartupProvider_backgroundAfterOverlay(
                  &activation, DELIVERY_BACKGROUND, FM_StartupResult_REJECTED));
    ASSERT_EQ(0, calls[1]);
    ASSERT_EQ(FM_StartupResult_DONE,
              FM_StartupProvider_backgroundAfterOverlay(
                  &activation, DELIVERY_BACKGROUND, FM_StartupResult_DONE));
    ASSERT_EQ(1, calls[1]);
}

UTEST_MAIN();
