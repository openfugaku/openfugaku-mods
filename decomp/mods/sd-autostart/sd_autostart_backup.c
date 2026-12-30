/* An install copies internal storage to the SD card before it writes, as the X-Processor Pro's BOOT SETUP does
 * (setup_xpp.c): the backup is made in the same run, a file already on the SD card does not count, and only a backup
 * that ended without an error and holds every block counts. For the bodies internal-data-backup has an adapter for
 * (mod.json requires the mod there); backup_none.c on the others.
 *
 * The job is internal-data-backup's own: it holds off auto power-off, reads the stock flash window and writes the image
 * and its receipt with the checksums. The end of the window its target declares unread is filled and named in that
 * receipt; the job ends without an error with it. Its calls belong to the UI task, the installer to the timer task. */
#include "x70mod.h"
#include "fm_cardio.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "../internal-data-backup/xpp/backup.h"
#include "sd_autostart.h"

/* Steps the start may be refused (another SD card job runs) before the backup counts as failed: 10 s. */
#define MAX_START_STEPS 40
#define TOTAL_BLOCKS (FM_INTERNAL_STORAGE_BYTES / FM_BACKUP_BLOCK_BYTES)

/* SdAutostart_backupStep's value: 1 until the job has ended. */
X70_SHARED static volatile int outcome;
X70_SHARED static volatile int started;
X70_SHARED static volatile unsigned int posted;
static int startSteps;
X70_SHARED static FM_CardioMedium backupMedium;    /* the SD card the backup began on */

static void SdAutostart_backupDone(int result)
{
    if (!result && FM_InternalBackup_status.blocks != TOTAL_BLOCKS) result = FM_BACKUP_POISONED;
    outcome = result > 0 ? -result : result;
}

static void SdAutostart_backupStart(void)
{
    if (outcome == 1 && !started) {
        int result;
        backupMedium = FM_CardioCurrentMedium();
        result = FM_InternalBackup_start_notify(SdAutostart_backupDone);
        if (!result) started = 1;
        else if (result != FM_BACKUP_BUSY) outcome = result > 0 ? -result : result;
    }
    __atomic_store_n(&posted, 0u, __ATOMIC_RELEASE);
    x70_callback_returned();
}

void SdAutostart_backupBegin(void)
{
    startSteps = 0;
    started = 0;
    outcome = 1;
}

int SdAutostart_backupStep(void)
{
    int now = outcome;
    /* A removed SD card has the backup with it. */
    if (!now) return FM_CardioCheckMedium(backupMedium) == FM_CARDIO_MEDIUM_OK ? 0 : FM_BACKUP_POISONED;
    if (now != 1 || started) return now;
    if (++startSteps > MAX_START_STEPS) return outcome = FM_BACKUP_BUSY;
    if (__atomic_exchange_n(&posted, 1u, __ATOMIC_ACQ_REL)) return 1;
    x70_callback_issued();
    if (x70_menu_post(SdAutostart_backupStart)) {
        __atomic_store_n(&posted, 0u, __ATOMIC_RELEASE);
        x70_callback_returned();
    }
    return 1;
}

const char *SdAutostart_backupProgress(void)
{
    static char text[] = "00%";
    unsigned int percent = started ? FM_InternalBackup_status.blocks * 100u / TOTAL_BLOCKS : 0;
    if (percent > 99u) percent = 99u;
    text[0] = (char)('0' + percent / 10u);
    text[1] = (char)('0' + percent % 10u);
    return text;
}
