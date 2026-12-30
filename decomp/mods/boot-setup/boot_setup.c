/* BOOT SETUP on the FUJIMOD page, for bodies whose menus stock draws (no
 * FUJIMOD SET-UP page): the row shows MANUAL or AUTOMATIC and opens a page
 * with both. Choosing the other one asks for a confirmation, then runs
 * FUJIMOD SET-UP's boot job (lib/fujimod-setup/boot): AUTOMATIC backs up the
 * internal data to the SD card and installs the NAND bootloader only after a
 * complete backup; MANUAL restores the stock stage-1 blocks. While the backup
 * runs, both rows show its progress. */
#include "x70mod.h"
#include "fm_event.h"
#include "fm_nand_backup.h"
#include "fm_setup.h"
#include "fm_setup_boot_dialog.h"
#include "x70_dialog.h"
#include "x70_menu.h"

/* FUJIMOD page: after FAST PROCESSING (10), before HIDE FEATURES (0x1a4). */
#define ROW_KEY 0x1a2
enum { MANUAL_KEY, AUTOMATIC_KEY };

extern const struct x70_menu_item fujimod_page_item;
extern const struct x70_menu_item boot_setup_page;

/* Emulator evidence: confirmations opened and accepted, the mode the last
 * accepted one asked for, and what starting its job returned. */
volatile unsigned int boot_setup_confirmations, boot_setup_accepted;
volatile int boot_setup_requested = FM_SETUP_BOOT_UNKNOWN, boot_setup_result;

/* The mode the open confirmation asks for; UNKNOWN while none is open. */
static enum FM_SetupBoot confirming = FM_SETUP_BOOT_UNKNOWN;
/* A confirmation or notice of this page may be open. */
static int dialog_opened;
static char row_text[12], mode_text[8];

static int backing_up(const struct FM_SetupState *s)
{
    return s->backup == FM_SETUP_BACKUP_RUNNING;
}

static unsigned int percent(const struct FM_SetupState *s)
{
    return s->backup_total ? s->backup_done * 100u / s->backup_total : 0u;
}

/* `prefix` and a percentage, in `out` ("BACKUP 37%"). */
static const char *with_percent(char *out, const char *prefix, unsigned int value)
{
    char digits[3];
    unsigned int count = 0, at = 0;
    while (*prefix) out[at++] = *prefix++;
    do digits[count++] = (char)('0' + value % 10u); while ((value /= 10u) && count < sizeof digits);
    while (count) out[at++] = digits[--count];
    out[at++] = '%';
    out[at] = 0;
    return out;
}

/* What went wrong, in at most X70_DIALOG_TEXT_MAX characters. */
static const char *failure_text(int code)
{
    switch (code) {
    case FM_NAND_SD_CARD: return "SD CARD ERROR";
    case FM_NAND_NAMES_FULL: return "BACKUP FOLDER IS FULL";
    case FM_NAND_MEMORY: return "NOT ENOUGH MEMORY";
    case FM_NAND_REFUSED: return "UNKNOWN BOOTLOADER";
    case FM_NAND_READ: return "INTERNAL MEMORY READ ERROR";
    case FM_NAND_WRITE: return "WRITE ERROR";
    case FM_NAND_VERIFY: return FM_SETUP_BOOT_DIALOG_NOT_WRITTEN;
    case FM_NAND_CANCELED: return "BACKUP CANCELED";
    case FM_NAND_BUSY: return "BACKUP IS RUNNING";
    default: return "BOOT SETUP FAILED";
    }
}

/* FUJIMOD > BOOT SETUP: the mode in use, or the backup's progress. */
static const char *row_value(const struct x70_menu_item *item)
{
    const struct FM_SetupState *s = FM_Setup_state();
    (void)item;
    if (backing_up(s)) return with_percent(row_text, "BACKUP ", percent(s));
    return s->boot == FM_SETUP_BOOT_AUTOMATIC ? "AUTOMATIC" :
           s->boot == FM_SETUP_BOOT_MANUAL ? "MANUAL" : "---";
}

/* MANUAL or AUTOMATIC: CURRENT on the mode in use; on AUTOMATIC the
 * backup's progress while it runs, and FAILED after a failed one. */
static const char *mode_value(const struct x70_menu_item *item)
{
    const struct FM_SetupState *s = FM_Setup_state();
    const int automatic = item->key == AUTOMATIC_KEY;
    if (automatic && backing_up(s)) return with_percent(mode_text, "", percent(s));
    if (s->boot == (automatic ? FM_SETUP_BOOT_AUTOMATIC : FM_SETUP_BOOT_MANUAL)) return "CURRENT";
    if (automatic && s->backup == FM_SETUP_BACKUP_FAILED) return "FAILED";
    return "";
}

static void changed(void);

/* The question about a boot block no attempt wrote, when one is due. */
static int unwritten(void)
{
    if (!FM_SetupBootDialog_show(changed)) return 0;
    dialog_opened = 1;
    return 1;
}

static void notice(const char *text)
{
    if (x70_dialog_message(text)) dialog_opened = 1;
}

static void confirmed(int ok)
{
    const enum FM_SetupBoot mode = confirming;
    int result;
    confirming = FM_SETUP_BOOT_UNKNOWN;
    if (!ok || mode == FM_SETUP_BOOT_UNKNOWN) return;
    ++boot_setup_accepted;
    boot_setup_requested = mode;
    result = FM_Setup_setBoot(mode);
    boot_setup_result = result;
    /* UNWRITTEN brings its own question (refresh). */
    if (result < 0 && result != FM_NAND_UNWRITTEN) notice(failure_text(result));
}

/* Ask before changing the mode. A running backup ends in AUTOMATIC or
 * fails; the mode in use needs no change. */
static int choose(enum FM_SetupBoot mode)
{
    const struct FM_SetupState *s = FM_Setup_state();
    int opened;
    if (unwritten() || backing_up(s) || s->boot == mode) return 1;
    confirming = mode;
    opened = mode == FM_SETUP_BOOT_AUTOMATIC ?
        x70_dialog_confirm2("BOOT SETUP", "SET AUTOMATIC?", "BACKS UP INTERNAL DATA FIRST", confirmed) :
        x70_dialog_confirm2("BOOT SETUP", "SET MANUAL?", 0, confirmed);
    if (!opened) {
        confirming = FM_SETUP_BOOT_UNKNOWN;
        return 1;
    }
    dialog_opened = 1;
    ++boot_setup_confirmations;
    return 1;
}

static int manual_activate(const struct x70_menu_item *item, int event)
{
    (void)item;
    (void)event;
    return choose(FM_SETUP_BOOT_MANUAL);
}

static int automatic_activate(const struct x70_menu_item *item, int event)
{
    (void)item;
    (void)event;
    return choose(FM_SETUP_BOOT_AUTOMATIC);
}

/* The open confirmation or notice takes the page's keys. */
static int page_input(const struct x70_menu_item *item, unsigned int key, unsigned int phase)
{
    (void)item;
    return x70_dialog_input(key, phase);
}

/* The menu closed under an open confirmation or notice: cancel it. */
static int page_event(const struct x70_menu_item *item, int event)
{
    (void)item;
    if (event == X70_MENU_INACTIVE)
        FM_SetupBootDialog_closed();
    if (event == X70_MENU_INACTIVE && dialog_opened) {
        dialog_opened = 0;
        x70_dialog_cancel();
    }
    return -1;
}

/* The cursor starts on the mode in use. */
static int initial_key(const struct x70_menu_item *item)
{
    (void)item;
    return FM_Setup_state()->boot == FM_SETUP_BOOT_AUTOMATIC ? AUTOMATIC_KEY : MANUAL_KEY;
}

static const struct x70_menu_page page = {.title = "BOOT SETUP", .initial_key = initial_key};
X70_MENU_ITEM(boot_setup_page, PAGE) = {
    .label = "BOOT SETUP", .page = &page, .input = page_input, .event = page_event,
};
X70_MENU_ITEM(boot_setup_row, PAGE) = {
    .parent_item = &fujimod_page_item, .key = ROW_KEY, .label = "BOOT SETUP",
    .open_page = &boot_setup_page, .value_text = row_value,
};
X70_MENU_ITEM(boot_setup_manual, COMMAND) = {
    .parent_item = &boot_setup_page, .key = MANUAL_KEY, .label = "MANUAL",
    .activate = manual_activate, .value_text = mode_value,
};
X70_MENU_ITEM(boot_setup_automatic, COMMAND) = {
    .parent_item = &boot_setup_page, .key = AUTOMATIC_KEY, .label = "AUTOMATIC",
    .activate = automatic_activate, .value_text = mode_value,
};

/* Redraw a shown BOOT SETUP when the job's state changes (the backup's
 * percentage, the mode), and say why a backup the page waits on failed.
 * FM_SetupChanged comes from the UI task's backup timer and once from the
 * mod worker that reads the boot mode, so the UI task does the drawing. */
static volatile unsigned int refresh_posted;
static enum FM_SetupBackup seen_backup = FM_SETUP_BACKUP_NONE;
static int shown = -1;

static void refresh(void)
{
    const struct FM_SetupState *s = FM_Setup_state();
    const int ended = seen_backup == FM_SETUP_BACKUP_RUNNING && !backing_up(s);
    const int now = backing_up(s) ? (int)percent(s) : 1000 + (int)s->boot * 8 + (int)s->backup;
    refresh_posted = 0;
    seen_backup = s->backup;
    if (!x70_menu_item_active(&boot_setup_page) && !x70_menu_item_active(&fujimod_page_item))
        return;
    if (x70_menu_item_active(&boot_setup_page) && unwritten()) {}
    else if (ended && s->backup == FM_SETUP_BACKUP_FAILED && x70_menu_item_active(&boot_setup_page) &&
            !x70_dialog_active())
        notice(failure_text(s->backup_error.code));
    if (now != shown) {
        shown = now;
        x70_menu_redraw();
    }
}

static void changed(void)
{
    if (refresh_posted) return;
    refresh_posted = 1;
    if (x70_menu_post(refresh) != 0) refresh_posted = 0;
}
FM_ON(FM_SetupChanged, changed);
