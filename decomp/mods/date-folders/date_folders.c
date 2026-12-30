/* No FM_CardioMedium here: these hooks adapt stock photo creation. */
/* Daily DCF folders. Stock still builds every still name; on the first shot
 * of a camera day this moves the name into the next numbered folder with the
 * suffix _MMDD and the first file number stock gives a new folder. The
 * storage task creates that folder through stock's catalog routine just
 * before the write opens it. Later names in the folder only take its suffix.
 * After a card mount, the newest folder carries on if it has today's name. */
#include <string.h>
#include "api.h"
#include "fm_features.h"
#include "fm_event.h"
#include "x70mod.h"
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "x70_save_data.h"
#include "drivers/rtc/calendar_context.h"
#include "media/image_async.h"
#include "storage/fs/fs_catalog_state.h"
#include "storage/service/storage_file_state.h"

void file_build_output_name(struct image_task *task);
void calendar_read_wrapper(struct calendar_fields *fields);
int fs_catalog_create_directory(unsigned int directory, const void *suffix);
int storage_rebuild_directory_catalog(void);
int fs_open_file_path(const unsigned char *path, unsigned int mode, unsigned int handle, int lookup_option);
int fs_query_directory_path(const char *path, const char *name, void *output);
void storage_file_drive_prefix(char *path);
int dcfu_format_channel_bounds_text(char *output, int mode, const char *code);

#define DATE_FOLDERS_FIRST 100u
#define DATE_FOLDERS_LAST 999u
#define DATE_FOLDERS_ABSENT 0u
#define DATE_FOLDERS_CONFLICT 0xffffffffu
#define DATE_FOLDERS_DIRECTORY_ATTRIBUTE 0x10u

/* The day's folder: number and camera date (years from 2000). Written by the
 * image task when it names a new folder and by the storage task on mount. */
X70_SHARED volatile unsigned int date_folders_directory;
X70_SHARED volatile unsigned int date_folders_date;
/* A named folder the storage task has not created yet. */
X70_SHARED volatile unsigned int date_folders_pending;
static unsigned int date_folders_stock_suffix_directory;
static int date_folders_stock_suffix_known;

static unsigned int date_folders_today(void)
{
    struct calendar_fields date = {0};
    calendar_read_wrapper(&date);
    if (date.year > 99 || date.month < 1 || date.month > 12 || date.day < 1 || date.day > 31)
        return 0;
    return (unsigned int)date.year << 16 | (unsigned int)date.month << 8 | date.day;
}

static void date_folders_suffix(char *suffix, unsigned int date)
{
    unsigned int month = date >> 8 & 0xff, day = date & 0xff;
    suffix[0] = '_';
    suffix[1] = (char)('0' + month / 10);
    suffix[2] = (char)('0' + month % 10);
    suffix[3] = (char)('0' + day / 10);
    suffix[4] = (char)('0' + day % 10);
}

static void date_folders_digits(char *out, unsigned int value, unsigned int width)
{
    while (width--) {
        out[width] = (char)('0' + value % 10);
        value /= 10;
    }
}

static int date_folders_number(const char *text, unsigned int width, unsigned int *value)
{
    unsigned int i, result = 0;
    for (i = 0; i < width; i++) {
        if (text[i] < '0' || text[i] > '9') return 0;
        result = result * 10 + (unsigned int)(text[i] - '0');
    }
    *value = result;
    return 1;
}

/* Stock's still name: X:\DCIM\NNNSSSSS\PPPPFFFF, extension appended later. */
static int date_folders_stock_name(const char *name, unsigned int *directory, unsigned int *file)
{
    return name[1] == ':' && name[2] == '\\' && memcmp(name + 3, "DCIM\\", 5) == 0 &&
           name[16] == '\\' && name[25] == 0 &&
           date_folders_number(name + 8, 3, directory) &&
           date_folders_number(name + 21, 4, file);
}

/* The first file number stock gives a folder it has just started. */
static unsigned int date_folders_first_file(unsigned int directory)
{
    return directory % 10 ? directory % 10 * 1000 + 1 : 1;
}

struct date_folders_name_scope {
    struct StorageFileContext *context;
    unsigned int matching_directory;
};

/* Stock's group-zero numbering rolls past a newest folder whose suffix is
 * not _FUJI. During name selection, admit today's dated folder to that same
 * stock numbering policy. Restore the native suffix match afterward so OFF
 * and unrelated storage operations retain their ordinary behavior. */
static int date_folders_on(void) { return save_data_date_folders && !FM_FEATURE_HIDDEN(); }

static struct date_folders_name_scope date_folders_begin_name(void)
{
    struct date_folders_name_scope scope = {0};
    struct StorageFileContext *context = storage_file_context_slot.context;
    unsigned int folder = date_folders_directory;
    unsigned int match;
    if (context && (!date_folders_stock_suffix_known || !folder ||
        context->largest_matching_directory != folder)) {
        date_folders_stock_suffix_directory = context->largest_matching_directory;
        date_folders_stock_suffix_known = 1;
    }
    if (context && folder &&
        context->maximum_directory == folder &&
        context->page_clusters[folder] != DATE_FOLDERS_ABSENT &&
        context->page_clusters[folder] != DATE_FOLDERS_CONFLICT) {
        match = context->largest_matching_directory;
        if (date_folders_on() && date_folders_date == date_folders_today())
            match = folder;
        else if (!date_folders_on() && date_folders_stock_suffix_known)
            match = date_folders_stock_suffix_directory;
        if (match != context->largest_matching_directory) {
            scope.context = context;
            scope.matching_directory = context->largest_matching_directory;
            context->largest_matching_directory = match;
        }
    }
    return scope;
}

static void date_folders_end_name(struct date_folders_name_scope scope)
{
    if (scope.context && scope.context == storage_file_context_slot.context)
        scope.context->largest_matching_directory = scope.matching_directory;
}

static void date_folders_rewrite_name(char *name)
{
    struct StorageFileContext *context;
    unsigned int date, directory, number, folder;

    if (!date_folders_on() || !date_folders_stock_name(name, &directory, &number) ||
        !(date = date_folders_today()))
        return;
    context = storage_file_context_slot.context;
    if (!context) return;
    folder = date_folders_directory;
    if (folder && date_folders_date == date) {
        if (directory < folder) return;
        if (directory > folder) {
            /* Stock rolled over to its next folder within the day. */
            date_folders_directory = directory;
            date_folders_pending = directory;
        }
    } else {
        folder = context->maximum_directory + 1;
        if (directory > folder) folder = directory;
        if (folder > DATE_FOLDERS_LAST || context->page_clusters[folder] != DATE_FOLDERS_ABSENT)
            return;
        if (folder != directory) {
            number = date_folders_first_file(folder);
            date_folders_digits(name + 8, folder, 3);
            date_folders_digits(name + 21, number, 4);
        }
        date_folders_date = date;
        date_folders_directory = folder;
        date_folders_pending = folder;
    }
    date_folders_suffix(name + 11, date);
}

static void date_folders_build_output_name(struct image_task *task)
{
    struct file_transfer *file;
    struct date_folders_name_scope scope = date_folders_begin_name();
    file_build_output_name(task);
    date_folders_end_name(scope);
    if (!task || !task->owner_1c || !(file = task->owner_1c->file_28)) return;
    if (file->kind_04 == 0 || file->kind_04 == 1 || file->kind_04 == 3 || file->kind_04 == 6)
        date_folders_rewrite_name(file->name_8c);
}

/* Still capture requests its basename through the DCF channel service,
 * independently of the media-file task. Keep stock's pending-channel bounds
 * calculation, then apply the same folder policy to its returned basename. */
static int date_folders_still_name(char *output, int mode, const char *code)
{
    struct date_folders_name_scope scope = date_folders_begin_name();
    int status = dcfu_format_channel_bounds_text(output, mode, code);
    date_folders_end_name(scope);
    if (status == 0) date_folders_rewrite_name(output);
    return status;
}

/* DCF's create-and-open request creates the folder before its file-open
 * dispatch. Supply the pending suffix there too, before stock can create a
 * second folder with the same number and its default suffix. */
static int date_folders_create_directory(unsigned int directory, const void *suffix)
{
    char daily_suffix[5];
    int daily = date_folders_pending == directory && date_folders_date != 0;
    int status;
    struct StorageFileContext *context;
    if (daily) {
        date_folders_suffix(daily_suffix, date_folders_date);
        suffix = daily_suffix;
    }
    status = fs_catalog_create_directory(directory, suffix);
    context = storage_file_context_slot.context;
    if (status == 0 && daily && context &&
        context->directory_counter_indices[directory] == 0xff &&
        context->page_clusters[directory] != DATE_FOLDERS_ABSENT)
        context->directory_counter_indices[directory] = 0;
    return status;
}

/* Storage task: create the named folder before the stock write opens it. */
static int date_folders_open_write(const unsigned char *path, unsigned int mode,
                                   unsigned int handle, int lookup_option)
{
    struct StorageFileContext *context = storage_file_context_slot.context;
    unsigned int pending = date_folders_pending, directory;

    /* The opened path already carries its extension. */
    if (pending && context && path[1] == ':' && memcmp(path + 3, "DCIM\\", 5) == 0 &&
        path[16] == '\\' && date_folders_number((const char *)path + 8, 3, &directory) &&
        directory == pending) {
        if (context->page_clusters[directory] == DATE_FOLDERS_ABSENT) {
            date_folders_create_directory(directory, path + 11);
        }
        date_folders_pending = 0;
    }
    return fs_open_file_path(path, mode, handle, lookup_option);
}

/* Storage task, after every catalog rebuild (card mount, format): carry on
 * in the newest folder when it already has today's name. */
static int date_folders_rebuild(void)
{
    struct StorageFileContext *context;
    struct FsCatalogSearch search;
    char directory_path[16], name[9];
    unsigned int newest, date;
    int status = storage_rebuild_directory_catalog();

    date_folders_directory = 0;
    date_folders_pending = 0;
    context = storage_file_context_slot.context;
    date_folders_stock_suffix_known = status == 0 && context != 0;
    if (date_folders_stock_suffix_known)
        date_folders_stock_suffix_directory = context->largest_matching_directory;
    if (status != 0 || !context || !(date = date_folders_today())) return status;
    newest = context->maximum_directory;
    if (newest < DATE_FOLDERS_FIRST || newest > DATE_FOLDERS_LAST ||
        context->page_clusters[newest] == DATE_FOLDERS_ABSENT ||
        context->page_clusters[newest] == DATE_FOLDERS_CONFLICT)
        return status;
    storage_file_drive_prefix(directory_path);
    memcpy(directory_path + 2, "\\DCIM", 6);
    date_folders_digits(name, newest, 3);
    date_folders_suffix(name + 3, date);
    name[8] = 0;
    memset(&search, 0, sizeof search);
    search.entry.bytes = 0xffffffffu;
    if (fs_query_directory_path(directory_path, name, &search) == 0 &&
        (search.entry.attributes & DATE_FOLDERS_DIRECTORY_ATTRIBUTE)) {
        date_folders_date = date;
        date_folders_directory = newest;
    }
    return status;
}

static const struct FM_ActionChoiceDeclaration date_folders_choices[] = {{"ON", 1}, {"OFF", 0}};
FM_ACTION(date_folders, .label = "DATE FOLDERS", .value = &save_data_date_folders,
          FM_CHOICES(date_folders_choices), .settings = &save_data_settings);
FM_MENU(date_folders, VALUE(date_folders));
FM_MENU_ATTACH(date_folders, IN(save_data));

FM_HOOK_BL((unsigned int)&file_open_output + 0x34, date_folders_build_output_name);
FM_HOOK_BL((unsigned int)&file_open_output + 0x98, date_folders_build_output_name);
FM_HOOK_BL((unsigned int)&file_open_output + 0xfc, date_folders_build_output_name);
FM_HOOK_BL((unsigned int)&file_open_output + 0x160, date_folders_build_output_name);
FM_HOOK_BL((unsigned int)&file_open_output + 0x1e0, date_folders_build_output_name);
FM_HOOK_BL((unsigned int)&system_build_capture_basename + 8, date_folders_still_name);
FM_HOOK_BL((unsigned int)&storage_file_complete_create_named + 0xe4, date_folders_create_directory);
FM_HOOK_BL((unsigned int)&storage_execute_file_open + 0xb4, date_folders_open_write);
FM_HOOK_BL((unsigned int)&fs_catalog_rebuild + 0x130, date_folders_rebuild);

static void date_folders_features_changed(void) { date_folders_pending = 0; }
FM_ON(FM_FeaturesChanged, date_folders_features_changed);

FM_FEATURE("DATE FOLDERS");
