#ifndef FM_STARTUP_HOST_H
#define FM_STARTUP_HOST_H

#include "startup_provider.h"

enum FM_StartupResult FM_StartupHost_deliverBoundary(
    struct FM_StartupActivation *activation,
    FM_StartupDelivery delivery,
    enum FM_StartupDeadline deadline_at_boundary);

#endif
