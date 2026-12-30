/* Date folders on the X-T3 5.11: one DCIM folder per shooting day, NNN_MMDD.
 *
 * Both SD card slots' DCF modules read the folder suffix (the five characters
 * after a folder's number, "_FUJI" or SAVE DATA SET-UP > SELECT FOLDER's name)
 * through one getter, folder_suffix_read, when they build a file name and when
 * they pick its folder. With DATE FOLDERS ON the hook answers that read with
 * the camera day's "_MMDD"; stock keeps a folder only when its own suffix is
 * the one read, so it carries on today's folder and otherwise opens the next
 * numbered folder with today's suffix, creating and registering it itself.
 * Stills and movies, slot 1, slot 2, SEQUENTIAL, BACKUP and the RAW/JPEG split
 * all take this path. OFF runs the stock read, so SELECT FOLDER's name applies
 * again. Nothing is written: no settings field, no counter, no DCF context. */
#include "fm_hook.h"
#include "x70_menu.h"
#include "x70_menu_save_data.h"
#include "x70_save_data.h"

/* Six fields: two-digit year, month, day, hour, minute, second. */
extern void calendar_read(unsigned char *fields);

/* Diagnostics, read by the tests: suffix reads, and those answered with the day. */
volatile unsigned int date_folders_reads;
volatile unsigned int date_folders_dated;

int date_folders_suffix_read(unsigned int *args)
{
    unsigned char *suffix = (unsigned char *)args[0];
    unsigned char fields[6];

    date_folders_reads++;
    if (!save_data_date_folders || suffix == 0)
        return 0;
    calendar_read(fields);
    if (fields[1] < 1 || fields[1] > 12 || fields[2] < 1 || fields[2] > 31)
        return 0;
    suffix[0] = '_';
    suffix[1] = (unsigned char)('0' + fields[1] / 10);
    suffix[2] = (unsigned char)('0' + fields[1] % 10);
    suffix[3] = (unsigned char)('0' + fields[2] / 10);
    suffix[4] = (unsigned char)('0' + fields[2] % 10);
    date_folders_dated++;
    args[0] = 0;
    return 1;
}

/* SET UP > SAVE DATA SET-UP > DATE FOLDERS, declared as on X70 (../date_folders.c):
 * lib/menu-save-data puts it on that page; the value is save_data.date_folders of
 * FUJIMOD/SETTINGS.JSN (lib/save-data). */
static const struct x70_setting_choice date_folders_choices[] = {{"on", 1}, {"off", 0}, {0, 0}};
static const char *const date_folders_labels[] = {"ON", "OFF"};
X70_MENU_ITEM(date_folders_item, VALUE) = {
    .parent = &ui_save_data_menu_node, .key = X70_SAVE_DATA_MENU_KEY(0), .label = "DATE FOLDERS",
    .file = &save_data_settings, .value = &save_data_date_folders,
    .changed = FM_saveData_dateFoldersChanged,
    .choices = date_folders_choices, .choice_labels = date_folders_labels, .set_up_reset = 1,
};

FM_HOOK_ENTRY_ARGS(folder_suffix_read, date_folders_suffix_read);
