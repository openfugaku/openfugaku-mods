/* The SD card in the slot: presence, the media epoch and mediums. */
#include "include/fm_cardio_provider.h"

FM_NOTICE_EVENT_DEFINE(FM_CardChanged);

bool FM_Cardio_supports(enum FM_CardioCapability capability)
{
    return (FM_CardioProvider_capabilities() & (unsigned int)capability) != 0;
}

void FM_CardioQueue_storageClosed(void)
{
    __sync_fetch_and_add(&FM_cardioQueue.mount_epoch, 1);
}

void FM_CardioQueue_removed(void)
{
    FM_CardioQueue_storageClosed();
    __sync_fetch_and_add(&FM_cardioQueue.media_epoch, 1);
}

/* Every caller looks, so a removal seen by anyone advances the epoch. The
 * first look finds what was in the slot all along and changes nothing. */
int FM_CardioQueue_look(void)
{
    const int present = FM_CardioProvider_present() != 0;
    const int previous = FM_cardioQueue.present;
    if (present != previous &&
        __sync_bool_compare_and_swap(&FM_cardioQueue.present, previous, present) &&
        previous >= 0 && !FM_CardioProvider_reportsRemovals()) {
        if (previous) FM_CardioQueue_removed();
        __sync_fetch_and_add(&FM_cardioQueue.revision, 1);
        FM_CardChanged_emit();
    }
    return present;
}

FM_CardState FM_CardioQueue_sampledState(void)
{
    const int present = FM_cardioQueue.present == 1;
    return (FM_CardState){ present, present, FM_cardioQueue.revision };
}

unsigned int FM_Cardio_mediaEpochSeen(void)
{
    return FM_cardioQueue.media_epoch;
}

unsigned int FM_Cardio_mediaEpoch(void)
{
    (void)FM_Cardio_ready();
    return FM_cardioQueue.media_epoch;
}

int FM_CardioQueue_sessionCurrent(int bank)
{
    return !FM_cardioQueue.stream[bank] ||
        ((FM_CardioQueue_look() || FM_CardioProvider_inspects(FM_cardioQueue.job[bank])) &&
         FM_cardioQueue.mount[bank] == FM_cardioQueue.mount_epoch);
}

FM_CardioMedium FM_CardioCurrentMedium(void)
{
    const unsigned int epoch = FM_cardioQueue.media_epoch;
    if (!FM_Cardio_supports(FM_CARDIO_SENSED_PRESENCE) || !FM_Cardio_ready() ||
        epoch != FM_cardioQueue.media_epoch)
        return 0;
    return FM_CardioEpochMedium(epoch);
}

FM_CardioMount FM_CardioCurrentMount(void)
{
    const unsigned int mount = FM_cardioQueue.mount_epoch;
    if (!FM_Cardio_supports(FM_CARDIO_SENSED_PRESENCE) || !FM_Cardio_ready() ||
        mount != FM_cardioQueue.mount_epoch)
        return 0;
    return mount + 1;
}

enum FM_CardioMediumStatus FM_CardioCheckMedium(FM_CardioMedium expected)
{
    if (!expected)
        return FM_CARDIO_NO_MEDIUM;
    const FM_CardioMedium current = FM_CardioCurrentMedium();
    if (expected != FM_CardioEpochMedium(FM_cardioQueue.media_epoch))
        return FM_CARDIO_STALE_MEDIUM;
    return current == expected ? FM_CARDIO_MEDIUM_OK : FM_CARDIO_NO_MEDIUM;
}

void FM_Cardio_watchFolder(struct FM_CardioFolder *folder, void (*read_again)(struct FM_CardioFolder *))
{
    folder->read_again = read_again;
    FM_CardioProvider_watchFolder(folder);
}
