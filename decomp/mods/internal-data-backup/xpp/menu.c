#include <string.h>

#include "x70mod.h"
#include "x70_menu.h"
#include "backup.h"

extern const struct x70_menu_item fujimod_page_item;

/* UI-task state for an admission refusal. The job's result and progress
 * stay intact when a second request arrives while it is running. */
static int FM_busy;

int FM_InternalBackupMenu_activate(const struct x70_menu_item *item, int event)
{
    unsigned int state;
    int error;

    if (event != 0x10) return 0;
    if (item->context) {
        FM_InternalBackup_cancel();
        return 0;
    }
    state = FM_InternalBackup_status.state;
    error = FM_InternalBackup_start();
    FM_busy = error == FM_BACKUP_BUSY &&
        (state == FM_BACKUP_IDLE || state == FM_BACKUP_DONE || state == FM_BACKUP_FAILED);
    FM_InternalBackup_redraw();
    return 0;
}

static const char *FM_state(const struct x70_menu_item *item)
{
    static char complete[] = "BACKUP COMPLETE: XT20_000.IMG";
    static char progress[] = "BACKING UP 00%";
    const struct FM_InternalBackupStatus *s = &FM_InternalBackup_status;
    unsigned int percent;
    (void)item;

    if (s->poisoned) return "RESTART CAMERA";
    if (s->state == FM_BACKUP_STAGED ||
        s->state == FM_BACKUP_RECEIPT_STAGED || s->state == FM_BACKUP_RECEIPT_WRITING ||
        (s->state >= FM_BACKUP_LISTING && s->state <= FM_BACKUP_WRITING)) {
        percent = s->blocks * 100u / (FM_INTERNAL_STORAGE_BYTES / FM_BACKUP_BLOCK_BYTES);
        if (percent > 99u) percent = 99u;
        progress[11] = '0' + percent / 10;
        progress[12] = '0' + percent % 10;
        return progress;
    }
    if (FM_busy) return "A backup is already running.";
    if (s->error == FM_BACKUP_NAMES_FULL) return "/BACKUP already holds 999 backups.";
    if (s->error == FM_BACKUP_MEMORY) return "Not enough free memory for the backup.";
    if (s->error == FM_BACKUP_CANCELED) return "The backup was canceled.";
    if (s->error == FM_BACKUP_WRAP) return "Check failed. Do not use this backup.";
    if (s->state == FM_BACKUP_FAILED) return "The backup failed.";
    if (s->state == FM_BACKUP_DONE) {
        memcpy(complete + sizeof("BACKUP COMPLETE: ") - 1, s->name, sizeof s->name);
        return complete;
    }
    return "BACK UP";
}

static const struct x70_menu_page FM_page = {.title = "BACK UP INTERNAL DATA"};
X70_MENU_ITEM(FM_internal_backup_page, PAGE) = {
    .parent_item = &fujimod_page_item, .key = 200, .label = "BACK UP INTERNAL DATA", .page = &FM_page,
};
X70_MENU_ITEM(FM_internal_backup_start, COMMAND) = {
    .parent_item = &FM_internal_backup_page, .key = 1, .label = "BACK UP", .activate = FM_InternalBackupMenu_activate,
    .label_text = FM_state,
};
X70_MENU_ITEM(FM_internal_backup_cancel, COMMAND) = {
    .parent_item = &FM_internal_backup_page, .key = 2, .label = "CANCEL",
    .activate = FM_InternalBackupMenu_activate, .context = 1,
};
#ifdef FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES
_Static_assert(FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES == 64 * 1024, "the note names the unread tail's size");
X70_MENU_ITEM(FM_internal_backup_unread, INFO) = {
    .parent_item = &FM_internal_backup_page, .key = 3, .label = "LAST 64 KB NOT READ, A5 FILL", .heading = 1,
};
#endif
