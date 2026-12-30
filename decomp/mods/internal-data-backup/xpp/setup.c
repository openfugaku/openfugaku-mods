#include <string.h>

#include "../../lib/fujimod-setup/setup_internal.h"
#include "backup.h"

static void copy_progress(struct FM_SetupState *state)
{
    state->backup_done = FM_InternalBackup_status.blocks;
    state->backup_total = FM_INTERNAL_STORAGE_BYTES / FM_BACKUP_BLOCK_BYTES;
    memcpy(state->backup_name, FM_InternalBackup_status.name, sizeof state->backup_name);
}

void FM_InternalBackup_setupProgress(void)
{
    struct FM_SetupState *state = FM_Setup__edit();
    if (state->backup != FM_SETUP_BACKUP_RUNNING ||
        (state->backup_done == FM_InternalBackup_status.blocks &&
         !memcmp(state->backup_name, FM_InternalBackup_status.name, sizeof state->backup_name))) return;
    copy_progress(state);
    FM_Setup__changed();
}

static void backup_finished(int result)
{
    struct FM_SetupState *state = FM_Setup__edit();
    copy_progress(state);
    state->backup = result ? FM_SETUP_BACKUP_FAILED : FM_SETUP_BACKUP_DONE;
    if (result) FM_Setup__fail(&state->backup_error, FM_SETUP_FAILURE_BACKUP, result,
                              "The internal data backup did not finish.", 0);
    FM_Setup__changed();
}

int FM_Setup_backup(void)
{
    struct FM_SetupState *state = FM_Setup__edit();
    if (state->boot_job != FM_SETUP_BOOT_IDLE && state->boot_job != FM_SETUP_BOOT_FAILED)
        return FM_BACKUP_BUSY;
    int result = FM_InternalBackup_start_notify(backup_finished);
    if (result) {
        if (state->backup != FM_SETUP_BACKUP_RUNNING) backup_finished(result);
        return result;
    }
    copy_progress(state);
    state->backup = FM_SETUP_BACKUP_RUNNING;
    FM_Setup__changed();
    return 0;
}
