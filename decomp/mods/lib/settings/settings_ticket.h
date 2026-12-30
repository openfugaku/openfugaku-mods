#ifndef FM_SETTINGS_TICKET_INTERNAL_H
#define FM_SETTINGS_TICKET_INTERNAL_H

#include "fm_settings.h"

static inline bool FM_SettingsTicketCovered(const struct FM_SettingsTicketResult *ticket,
    FM_SettingsMedium medium, FM_SettingsRevision revision, enum FM_SettingsFailure failure)
{
    if (ticket->medium != medium || ticket->requested > revision)
        return false;
    if (ticket->state == FM_SETTINGS_SAVE_PENDING)
        return true;
    return !failure && ticket->state == FM_SETTINGS_SAVE_FAILED &&
        ticket->failure != FM_SETTINGS_STALE_MEDIUM && ticket->failure != FM_SETTINGS_NO_MEDIUM;
}

#endif
