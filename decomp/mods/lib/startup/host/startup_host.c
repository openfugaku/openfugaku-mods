#include "startup_provider.h"
#include "startup_host.h"

enum FM_StartupResult FM_StartupHost_deliverBoundary(
    struct FM_StartupActivation *activation,
    FM_StartupDelivery delivery,
    enum FM_StartupDeadline deadline_at_boundary)
{
    enum FM_StartupResult result = FM_StartupProvider_deliver(activation, delivery);
    if (deadline_at_boundary != FM_StartupDeadline_NONE &&
        FM_StartupProvider_expireDeadline(activation, deadline_at_boundary) !=
            FM_StartupResult_DONE)
        result = FM_StartupResult_REJECTED;
    return result;
}

enum FM_StartupResult FM_StartupProvider_backgroundAfterOverlay(
    struct FM_StartupActivation *activation,
    FM_StartupDelivery background,
    enum FM_StartupResult overlay_load_result)
{
    if (overlay_load_result != FM_StartupResult_DONE)
        return FM_StartupResult_REJECTED;
    return FM_StartupProvider_deliver(activation, background);
}
