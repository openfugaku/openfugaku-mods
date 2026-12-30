/* Date folders, X-T20 2.11 prototype (research).

 * With DATE FOLDERS ON, the still-name doorway of the capture path is hooked
 * before stock builds the name. The hook sets the per-drive suffix of the
 * storage context to the camera day's _MMDD and, on the first ON still of the
 * session and on a day change, takes the next folder number (so the day opens a new dated folder
 * instead of continuing a plain _FUJI folder that shares the number). Stock
 * then builds X:\DCIM\NNN_MMDD\PPPPFFFF with its own numbering, registers and
 * creates the folder through its own storage request. OFF restores the suffix
 * stock had when the hook first ran.

 * After a mount, today's folder carries on: stock's name selection keeps a
 * folder only when it is the largest whose suffix is the drive's, so the hook
 * records the mounted newest folder's own number there. It is not restored:
 * stock records the folder it creates in the same field, so a carried-on
 * folder leaves the context as a stock-created one would, for every later
 * name build (movies included). The newest folder's name is the 8.3 name the
 * card's catalog walk left in RAM; an earlier day's folder or a plain _FUJI
 * folder keeps stock's rollover.

 * Stock names (decomp/mods/targets/xt20-211.json):
 *   still_name_door         still basename doorway (handle, path_out, a, stem);
 *                           loads the interface object from the pointer table and
 *                           calls its +0x104 slot, which builds the basename.
 *                           One call per still.
 *   calendar_read           current calendar fields (year, month, day, hour,
 *                           minute, second) into the buffer, time-zone and
 *                           summer-time adjustment applied.
 *   storage_file_context    pointer to the per-drive storage context.
 *   next_folder_number      the volume's next folder number (u16), and
 *   next_file_number        its next file number (u16): the FRAME NO. counters,
 *                           initialized from the settings and persisted by stock
 *                           (adjacent on the X-T20, 4 bytes apart on the X-T2).
 *   newest_directory_name   the mounted newest folder's 8.3 name, as the card's
 *                           catalog walk left it (11 bytes, space padded).

 * The context's member offsets are layout constants from graph-board traces;
 * the framework has no header or ledger row for this object (it lives in
 * unmapped BSS, so fwledger cannot hash it). */
#include "fm_hook.h"
#ifdef FM_XT20_STOCK_MENU
#include "xpp_stock_feel_icons.h"
#endif
#include "x70_menu.h"
#include "x70_menu_save_data.h"
#include "x70_save_data.h"

extern void calendar_read(unsigned char *fields);
extern unsigned char *storage_file_context;
extern unsigned short next_folder_number, next_file_number;
#ifndef XPP_DATE_FOLDERS_NO_RESUME
extern unsigned char newest_directory_name[];
#endif
#ifdef XPP_DATE_FOLDERS_CATALOG_QUEUE_HEAD
/* Target switch (x100f-212.h): stock's name builder (0x954d68) replaces the folder and file digits
 * with the catalog task's cached next pair while the catalog job queue is not empty and the frame
 * number mode is CONTINUOUS. A folder switch made then lands the dated suffix on the old number. */
static int date_folders_catalog_pending(void)
{
    const volatile unsigned int *head = (const volatile unsigned int *)XPP_DATE_FOLDERS_CATALOG_QUEUE_HEAD;
    const volatile unsigned int *tail = (const volatile unsigned int *)XPP_DATE_FOLDERS_CATALOG_QUEUE_TAIL;
    const volatile unsigned char *mode = (const volatile unsigned char *)XPP_DATE_FOLDERS_FRAME_MODE;
    return *mode == 1 && *head != *tail;
}
#else
#define date_folders_catalog_pending() 0
#endif

enum {
    /* Per-drive blocks, 16 bytes apart; the still uses drive 0 (card A:). */
    STORAGE_DRIVE_STRIDE = 0x10,
    STORAGE_DRIVE_FOLDER = 0x2168,        /* unsigned short: the drive's last folder */
    STORAGE_DRIVE_SUFFIX = 0x216e,        /* five characters, e.g. "_FUJI" */
    STORAGE_MAX_FOLDER = 0x20fc,          /* unsigned short */
    STORAGE_MAX_FILE = 0x2100,            /* unsigned short */
    STORAGE_LARGEST_MATCHING = 0x214c,    /* unsigned int: largest folder with the drive's suffix */
    STORAGE_SUFFIX_LENGTH = 5,
    DATE_FOLDERS_DRIVE = 0,
    DATE_FOLDERS_FIRST = 100,             /* DCF folder numbers */
    DATE_FOLDERS_LAST = 999,
};

/* The setting's value: RAM only, exported so tests can read it. */
/* Prototype diagnostics. */
volatile unsigned int date_folders_calls;
volatile unsigned int date_folders_day_seen;
volatile unsigned int date_folders_decision[2];   /* max folder, max file seen */
volatile unsigned int date_folders_written[2];    /* counters written, 0 = none */
volatile unsigned int date_folders_deferred;      /* switches postponed (catalog queue busy) */
volatile unsigned int date_folders_continued;     /* folder continued, 0 = none */

static unsigned char date_folders_stock_suffix[STORAGE_SUFFIX_LENGTH];
static unsigned int date_folders_stock_suffix_known;

static unsigned char *date_folders_context(void)
{
    return storage_file_context;
}

static unsigned short date_folders_u16(const unsigned char *context, unsigned int offset)
{
    return (unsigned short)(context[offset] | context[offset + 1] << 8);
}

static void date_folders_write_u32(unsigned char *context, unsigned int offset, unsigned int value)
{
    unsigned int index;
    for (index = 0; index < 4; index++)
        context[offset + index] = (unsigned char)(value >> (8 * index));
}

/* (month << 8) | day of the camera day, 0 when the calendar is invalid. */
static unsigned short date_folders_today(void)
{
    unsigned char fields[6] = {0};
    calendar_read(fields);
    if (fields[0] > 99 || fields[1] < 1 || fields[1] > 12 || fields[2] < 1 || fields[2] > 31)
        return 0;
    return (unsigned short)((unsigned int)fields[1] << 8 | fields[2]);
}

static void date_folders_suffix(unsigned char *suffix, unsigned short day)
{
    unsigned int month = day >> 8, day_of_month = day & 0xff;
    suffix[0] = '_';
    suffix[1] = (unsigned char)('0' + month / 10);
    suffix[2] = (unsigned char)('0' + month % 10);
    suffix[3] = (unsigned char)('0' + day_of_month / 10);
    suffix[4] = (unsigned char)('0' + day_of_month % 10);
}

/* The suffix stock had before this mod wrote it: captured on the first hook
 * call of the session, before any write of ours. */
static void date_folders_capture_stock_suffix(unsigned char *context)
{
    unsigned int index, offset = STORAGE_DRIVE_SUFFIX + DATE_FOLDERS_DRIVE * STORAGE_DRIVE_STRIDE;
    if (date_folders_stock_suffix_known) return;
    for (index = 0; index < STORAGE_SUFFIX_LENGTH; index++)
        date_folders_stock_suffix[index] = context[offset + index];
    date_folders_stock_suffix_known = 1;
}

static void date_folders_write_suffix(unsigned char *context, const unsigned char *suffix)
{
    unsigned int index, offset = STORAGE_DRIVE_SUFFIX + DATE_FOLDERS_DRIVE * STORAGE_DRIVE_STRIDE;
    for (index = 0; index < STORAGE_SUFFIX_LENGTH; index++)
        context[offset + index] = suffix[index];
}

#ifndef XPP_DATE_FOLDERS_NO_RESUME
/* The mounted newest folder's number when its 8.3 name is NNN_MMDD for the
 * camera day, 0 otherwise. */
static unsigned short date_folders_dated_folder(unsigned short day)
{
    unsigned int index, number = 0;
    unsigned char month = (unsigned char)(day >> 8), day_of_month = (unsigned char)day;
    if (!day) return 0;
    for (index = 0; index < 3; index++) {
        unsigned char digit = newest_directory_name[index];
        if (digit < '0' || digit > '9') return 0;
        number = number * 10 + (digit - '0');
    }
    if (newest_directory_name[3] != '_') return 0;
    if (newest_directory_name[4] != '0' + month / 10 || newest_directory_name[5] != '0' + month % 10 ||
        newest_directory_name[6] != '0' + day_of_month / 10 || newest_directory_name[7] != '0' + day_of_month % 10)
        return 0;
    if (number < DATE_FOLDERS_FIRST || number > DATE_FOLDERS_LAST) return 0;
    return (unsigned short)number;
}

/* Today's folder to carry on, 0 when stock should roll over. The drive is
 * still on the mounted newest folder (its pair names that folder), so the
 * day's name is today's and the name build may keep it. */
static unsigned int date_folders_continue(const unsigned char *context, unsigned short day)
{
    unsigned short folder = date_folders_dated_folder(day);
    if (!folder) return 0;
    if (date_folders_u16(context, STORAGE_DRIVE_FOLDER + DATE_FOLDERS_DRIVE * STORAGE_DRIVE_STRIDE) != folder)
        return 0;
    return folder;
}
#else
/* XPP_DATE_FOLDERS_NO_RESUME (a target header sets it; off by default): the target has no
 * located newest_directory_name, so a mounted folder of today is never carried on. The first
 * ON still of each session opens a new dated folder; the rest is unchanged. */
static unsigned int date_folders_continue(const unsigned char *context, unsigned short day)
{
    (void)context;
    (void)day;
    return 0;
}
#endif

/* First ON still of the session: take the next folder number, so a day always
 * starts in a new dated folder (a plain _FUJI folder would otherwise continue
 * and gain a second folder with its number). Stock increments the file number,
 * rolls over and creates the folder. */
static void date_folders_next_folder(const unsigned char *context)
{
    unsigned short folder = date_folders_u16(context, STORAGE_MAX_FOLDER);
    unsigned short file = date_folders_u16(context, STORAGE_MAX_FILE);
    unsigned int next;
    date_folders_decision[0] = folder;
    date_folders_decision[1] = file;
    if (folder < DATE_FOLDERS_FIRST || folder >= DATE_FOLDERS_LAST) return;
    /* An empty card reports folder 100 with no file: stock's own first-folder
     * branch names 100, which is what the day should get. */
    if (folder == DATE_FOLDERS_FIRST && file == 0) return;
    next = (unsigned int)folder + 1;
    next_folder_number = (unsigned short)next;
    next_file_number = (unsigned short)(1000 * (next % 10));
    date_folders_written[0] = next;
    date_folders_written[1] = 1000 * (next % 10);
}

/* The still's basename is built inside the door this hook wraps; stock copies
 * the drive suffix from the context into the name and, before that, resolves
 * the folder and file numbers from the counters and the drive's last pair.
 * Stock keeps a folder only when it is the largest whose suffix is the drive's,
 * so today's folder is recorded there, as stock records a folder it creates;
 * the stock value (computed at the mount for the stock suffix) is not put back. */
int date_folders_still_name(unsigned int *args)
{
    unsigned char *context;
    unsigned char today_suffix[STORAGE_SUFFIX_LENGTH];
    unsigned int continuing = 0;
    unsigned short day;
    (void)args;
    date_folders_calls++;
    context = date_folders_context();
    if (!context) return 0;
    date_folders_capture_stock_suffix(context);
    day = save_data_date_folders ? date_folders_today() : 0;
    /* A switch of folder (ON, a day change, or OFF after ON) while the catalog task still has jobs
     * queued would be overwritten with the cache's stale number (a dated folder sharing NNN with
     * a _FUJI one). Leave everything as it is for this still; the switch is made at the first
     * still after the queue has emptied. */
    if (((day && day != date_folders_day_seen) || (!day && date_folders_day_seen)) &&
        date_folders_catalog_pending()) {
        date_folders_deferred++;
        return 0;
    }
    if (!day) {
        /* OFF (or an invalid date): put the stock suffix back; if ours was in
         * use, open a fresh stock folder so the next _FUJI folder cannot share
         * a number with the dated one. */
        if (date_folders_day_seen) date_folders_next_folder(context);
        date_folders_day_seen = 0;
        date_folders_write_suffix(context, date_folders_stock_suffix);
        return 0;
    }
    date_folders_suffix(today_suffix, day);
    date_folders_write_suffix(context, today_suffix);
    continuing = date_folders_continue(context, day);
    date_folders_continued = continuing;
    /* A new folder on the first ON still of the session and whenever the
     * camera day changes: the day's suffix must never land on a folder number
     * that another suffix already uses. Today's own folder is kept instead. */
    if (!continuing && day != date_folders_day_seen)
        date_folders_next_folder(context);
    date_folders_day_seen = day;
    if (continuing)
        date_folders_write_u32(context, STORAGE_LARGEST_MATCHING, continuing);
    return 0;
}

/* SET UP > SAVE DATA SET-UP > DATE FOLDERS, declared as on X70 (../../date_folders.c):
 * lib/menu-save-data's X-T20 side puts it on that page. The value is
 * save_data.date_folders of FUJIMOD/SETTINGS.JSN (lib/save-data), loaded once the card
 * is ready after the start in REC; choosing a new value stores it and requests the
 * section's save, which lib/settings performs once the camera is idle in REC, after the
 * menu has closed, with the value live then (a DISP/BACK restore included). The
 * still-name hook applies the suffix and the folder choice. */
#ifdef FM_XT20_STOCK_MENU
static const struct x70_setting_choice date_folders_choices[] = {{"off", 0}, {"on", 1}, {0, 0}};
static const char *const date_folders_labels[] = {"OFF", "ON"};
#define DATE_FOLDERS_TITLE "FOLDER BY DATE"
#else
static const struct x70_setting_choice date_folders_choices[] = {{"on", 1}, {"off", 0}, {0, 0}};
static const char *const date_folders_labels[] = {"ON", "OFF"};
#define DATE_FOLDERS_TITLE "DATE FOLDERS"
#endif
X70_MENU_ITEM(date_folders_item, VALUE) = {
#ifdef FM_XT20_STOCK_MENU
    .icon_resource = FM_STOCK_ICON(folder_by_date),
#endif
    .parent = &ui_save_data_menu_node, .key = X70_SAVE_DATA_MENU_KEY(0), .label = DATE_FOLDERS_TITLE,
    .file = &save_data_settings, .value = &save_data_date_folders,
    .changed = FM_saveData_dateFoldersChanged,
    .choices = date_folders_choices, .choice_labels = date_folders_labels,
};

FM_HOOK_ENTRY_ARGS(still_name_door, date_folders_still_name);
