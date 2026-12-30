/* BOOT SETUP in the stock SET-UP menu, for a body whose build has no
 * Focalized UI and so no FUJIMOD SET-UP page (the X-T10). It runs the same
 * job as that page's BOOT SETUP (lib/fujimod-setup/boot): SET AUTOMATIC backs
 * up the internal flash to /BACKUP on the SD card, then installs the stage-1
 * bootloader only after a complete backup; SET MANUAL restores stock stage 1.
 * Both write the internal flash, so each asks first, with CANCEL selected.
 * The rows show the boot in use and the backup's progress, and the page
 * redraws as they change. */
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_dialog.h"
#include "fm_setup_boot_dialog.h"
#include "fm_event.h"
#include "fm_work.h"
#include "fm_setup.h"

extern struct x70_menu_node ui_setup_menu_node;

/* lib/fujimod-setup/boot reads stage 1 at boot as work, not on lib/net-worker's
 * task: its stock channel (0x62) is not free on this body. */
const int FM_Setup_bootReadWithoutWorker = 1;

/* A start the job refused (FM_NAND_* or FM_Setup's), shown until the next try,
 * and which job: MANUAL runs its whole uninstall in the call, so its error may
 * come after block 2 changed (BOOT then shows UNKNOWN). */
static int start_error;
static int start_was_manual;
static char backup_text[28];

static char *put(char *at, char *end, const char *text)
{
    while (*text && at < end)
        *at++ = *text++;
    return at;
}

static char *put_number(char *at, char *end, int number)
{
    char digits[11];
    unsigned int value = number < 0 ? 0u - (unsigned int)number : (unsigned int)number;
    int count = 0;
    if (number < 0 && at < end)
        *at++ = '-';
    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && count < (int)sizeof digits);
    while (count && at < end)
        *at++ = digits[--count];
    return at;
}

static int backing_up(const struct FM_SetupState *s)
{
    return s->backup == FM_SETUP_BACKUP_RUNNING;
}

static const char *boot_value(const struct x70_menu_item *item)
{
    const struct FM_SetupState *s = FM_Setup_state();
    (void)item;
    if (s->boot == FM_SETUP_BOOT_AUTOMATIC)
        return "AUTOMATIC";
    if (s->boot == FM_SETUP_BOOT_MANUAL)
        return "MANUAL";
    /* The read at boot has not finished, or it could not read stage 1. */
    return "UNKNOWN";
}

static const char *backup_value(const struct x70_menu_item *item)
{
    const struct FM_SetupState *s = FM_Setup_state();
    char *at = backup_text, *end = backup_text + sizeof backup_text - 1;
    (void)item;
    if (start_error) {
        at = put(at, end, start_was_manual ? "MANUAL FAILED " : "NOT STARTED ");
        at = put_number(at, end, start_error);
    } else if (backing_up(s)) {
        at = put_number(at, end, (int)s->backup_done);
        at = put(at, end, "/");
        at = put_number(at, end, (int)s->backup_total);
    } else if (s->backup == FM_SETUP_BACKUP_DONE) {
        at = put(at, end, s->backup_name[0] ? s->backup_name : "DONE");
    } else if (s->backup == FM_SETUP_BACKUP_FAILED) {
        at = put(at, end, "FAILED ");
        at = put_number(at, end, s->backup_error.code);
    } else {
        at = put(at, end, "NONE");
    }
    *at = '\0';
    return backup_text;
}

/* AUTOMATIC only from a known MANUAL, MANUAL only from AUTOMATIC, and
 * neither while a backup runs. The row that does not apply is hidden, not
 * shown disabled: stock decides which rows the cursor skips when it rebuilds
 * the page's rows, and lib/menu rebuilds them when a row's visibility
 * changes, not when it becomes disabled. A disabled row that became usable
 * (SET MANUAL after an install) stayed skipped until the page was reopened,
 * and a usable one that became disabled kept the cursor. The activate and
 * confirm callbacks check the same rule again. */
static int automatic_disabled(const struct x70_menu_item *item)
{
    const struct FM_SetupState *s = FM_Setup_state();
    (void)item;
    return backing_up(s) || s->boot != FM_SETUP_BOOT_MANUAL;
}

static int manual_disabled(const struct x70_menu_item *item)
{
    const struct FM_SetupState *s = FM_Setup_state();
    (void)item;
    return backing_up(s) || s->boot != FM_SETUP_BOOT_AUTOMATIC;
}

static int automatic_shown(const struct x70_menu_item *item)
{
    return !automatic_disabled(item);
}

static int manual_shown(const struct x70_menu_item *item)
{
    return !manual_disabled(item);
}

static void post_redraw(void);

static void start(enum FM_SetupBoot boot)
{
    const int result = FM_Setup_setBoot(boot);
    start_was_manual = boot == FM_SETUP_BOOT_MANUAL;
    start_error = result < 0 ? result : 0;
    x70_menu_redraw();
}

static void automatic_confirmed(int ok)
{
    if (ok && !automatic_disabled(0))
        start(FM_SETUP_BOOT_AUTOMATIC);
}

static void manual_confirmed(int ok)
{
    if (ok && !manual_disabled(0))
        start(FM_SETUP_BOOT_MANUAL);
}

static int ask_automatic(const struct x70_menu_item *item, int event)
{
    (void)event;
    if (FM_SetupBootDialog_show(post_redraw)) return 1;
    if (!automatic_disabled(item)) {
        start_error = 0;
        (void)x70_dialog_confirm2("BOOT SETUP", "BACK UP, THEN INSTALL?", "KEEP THE CAMERA ON",
                                  automatic_confirmed);
    }
    return 1;
}

static int ask_manual(const struct x70_menu_item *item, int event)
{
    (void)event;
    if (FM_SetupBootDialog_show(post_redraw)) return 1;
    if (!manual_disabled(item)) {
        start_error = 0;
        (void)x70_dialog_confirm2("BOOT SETUP", "RESTORE STOCK BOOT?", "KEEP THE CAMERA ON",
                                  manual_confirmed);
    }
    return 1;
}

/* lib/menu-dialog takes keys only through the page that shows it: while a
 * confirmation is open, every key goes to it first. */
static int dialog_input(const struct x70_menu_item *item, unsigned int key, unsigned int phase)
{
    (void)item;
    return x70_dialog_input(key, phase) != -1 ? 0 : -1;
}

/* The menu closed under the question about an unwritten boot block. */
static int page_event(const struct x70_menu_item *item, int event)
{
    (void)item;
    if (event == X70_MENU_INACTIVE)
        FM_SetupBootDialog_closed();
    return -1;
}

/* Display rows take OK and do nothing. */
static int shown_only(const struct x70_menu_item *item, int event)
{
    (void)item;
    (void)event;
    return 1;
}

/* The state changes on every backed-up block. Its work (the timer task,
 * off the event's small stack) only posts the redraw to the UI task, once
 * until it runs: there the redraw, and the rebuild of the rows a SET row's
 * visibility change brings, run where stock moves the cursor, and only while
 * BOOT SETUP is open: never over live view, playback or another menu. The
 * page reads the state when it opens. */
extern const struct x70_menu_item FM_boot_setup_page;
X70_SHARED static volatile unsigned int redraw_posted;
static void redraw_page(void)
{
    redraw_posted = 0;
    __sync_synchronize();
    if (x70_menu_item_active(&FM_boot_setup_page)) {
        /* A boot block no attempt wrote: its question, over the page. */
        (void)FM_SetupBootDialog_show(post_redraw);
        x70_menu_redraw();
    }
}
static void post_redraw(void)
{
    if (!x70_menu_item_active(&FM_boot_setup_page))
        return;
    if (__sync_bool_compare_and_swap(&redraw_posted, 0, 1) && x70_menu_post(redraw_page) != 0)
        redraw_posted = 0;
}
FM_WORK_DEFINE(boot_setup_redraw, post_redraw, FM_PHASE_OVERLAYS);
FM_ON_WORK(FM_SetupChanged, boot_setup_redraw);

/* Opening the page reads stage 1 again while BOOT is UNKNOWN (a read at boot
 * that failed, or a failed write), so the SET rows can come back. */
static int boot_setup_opened(const struct x70_menu_item *item)
{
    (void)item;
    /* A redraw posted and never run (the UI's queue lost it) would block
     * every later one; opening the page draws it anyway. */
    redraw_posted = 0;
    if (FM_Setup_state()->boot == FM_SETUP_BOOT_UNKNOWN && FM_Setup_refreshBoot)
        FM_Setup_refreshBoot();
    return -1;
}

static const struct x70_menu_page FM_boot_setup = {.title = "BOOT SETUP", .initial_key = boot_setup_opened};
X70_MENU_ITEM(FM_boot_setup_page, PAGE) = {
    .parent = &ui_setup_menu_node, .key = 0x171, .label = "BOOT SETUP", .page = &FM_boot_setup,
    .input = dialog_input, .event = page_event,
};
X70_MENU_ITEM(FM_boot_setup_current, INFO) = {
    .parent_item = &FM_boot_setup_page, .key = 1, .label = "BOOT", .value_text = boot_value,
    .activate = shown_only,
};
X70_MENU_ITEM(FM_boot_setup_automatic, COMMAND) = {
    .parent_item = &FM_boot_setup_page, .key = 2, .label = "SET AUTOMATIC", .activate = ask_automatic,
    .visible = automatic_shown,
};
X70_MENU_ITEM(FM_boot_setup_manual, COMMAND) = {
    .parent_item = &FM_boot_setup_page, .key = 3, .label = "SET MANUAL", .activate = ask_manual,
    .visible = manual_shown,
};
X70_MENU_ITEM(FM_boot_setup_backup, INFO) = {
    .parent_item = &FM_boot_setup_page, .key = 4, .label = "BACKUP", .value_text = backup_value,
    .activate = shown_only,
};
