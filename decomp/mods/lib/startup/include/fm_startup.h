#ifndef FM_STARTUP_H
#define FM_STARTUP_H

#include <stdint.h>

/* Delivery points are assigned by the provider. Their order and site
 * ownership remain provider details. */
typedef uint32_t FM_StartupDelivery;
typedef uint32_t FM_StartupRegistrationId;

enum FM_StartupResult {
    FM_StartupResult_DONE,
    FM_StartupResult_REJECTED,
};

/* A provider offers a deadline only after verifying it against stock's
 * reader for the body and installation mode. */
enum FM_StartupDeadline {
    FM_StartupDeadline_NONE,
    FM_StartupDeadline_BEFORE_SETTINGS_RESTORE,
    FM_StartupDeadline_BEFORE_FIRST_EXTENDED_MENU_OPERATION,
    FM_StartupDeadline_BEFORE_SCREEN,
    FM_StartupDeadline_BEFORE_FIRST_CAPTURE,
};

typedef enum FM_StartupResult FM_StartupCallback(void *context);

struct FM_StartupRegistration {
    FM_StartupRegistrationId id;
    FM_StartupDelivery delivery;
    enum FM_StartupDeadline deadline;
    const FM_StartupRegistrationId *prerequisites;
    uint8_t prerequisite_count;
    FM_StartupCallback *run;
    FM_StartupCallback *fallback;
    void *context;
};

/* The boot screen's first frame and Background. A display owner whose first
 * frame needs no Background work says so at ScreenOn, and says when that
 * frame shows or will not; a module that makes the first frame wait for
 * Background work says so too. The EXR II provider, whose Background runs
 * above the display's tasks, starts Background once an expected first frame
 * has shown, or after its own bound. */
void FM_Startup_firstFrameExpected(void);
void FM_Startup_firstFrameShown(void);
void FM_Startup_firstFrameNeedsBackground(void);

/* Bind one declaration at a provider's existing void delivery point. The
 * outcome stays in provider diagnostics. A declaration with prerequisites
 * uses the provider's activation table instead. */
#define FM_STARTUP_DELIVERY_ADAPTER(name, registration) \
    static unsigned int name##_refusals; \
    static void name(void) \
    { \
        void FM_StartupProvider_runStandalone(const struct FM_StartupRegistration *, unsigned int *); \
        FM_StartupProvider_runStandalone(&(registration), &name##_refusals); \
    }

#endif
