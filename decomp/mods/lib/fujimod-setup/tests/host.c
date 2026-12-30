#include "setup_internal.h"
#include "fm_net_worker.h"
#include "fm_nuttx_net_platform.h"
#include "x70_lifetime.h"
#include "fm_nand_bootloader.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

struct FM_NandBackupProgress FM_NandBackup_progress;
struct FM_NandBackupSaved FM_NandBackup_saved;
static void (*timer_callback)(void);
static fm_net_worker_job worker_job;
extern void (*const FM_BootBackground_schedule_read)(void);
extern void (*const FM_BootBackground_publish)(void);
static unsigned int changed_count, backup_count, backup_install_count, uninstall_count;
static unsigned int scan_count;
static int installed, start_result, timer_result, uninstall_result, scan_result;

/* tick_in_changed: the setup timer fires again within the n-th change a
 * tick publishes. */
static int tick_in_changed;
static void tick(void);
void FM_SetupChanged_emit(void)
{
    ++changed_count;
    if (tick_in_changed && --tick_in_changed == 0)
        tick();
}
/* The clock comes with fujimod-setup/updates, which this test leaves out. */
void FM_Setup__refresh_clock(struct FM_SetupState *state) { (void)state; }

#ifdef WITHOUT_WORKER
/* The X-T10's stock SET-UP page defines it: the boot read never starts the worker. */
const int FM_Setup_bootReadWithoutWorker = 1;
#endif
static const FM_Work *scheduled_work;
static unsigned int scheduled_after;
/* As lib/work: 1 newly pending, 0 already pending, negative refused. */
static int schedule_refused;
static int schedule_fake(const FM_Work *work, unsigned int ms)
{
    const int fresh = scheduled_work != work;
    if (schedule_refused) return -1;
    scheduled_work = work;
    scheduled_after = ms;
    return fresh;
}
int FM_Work_schedule(const FM_Work *work) { return schedule_fake(work, 0); }
int FM_Work_scheduleAfter(const FM_Work *work, unsigned int ms) { return schedule_fake(work, ms); }
void FM_Work_cancel(const FM_Work *work) { if (scheduled_work == work) scheduled_work = 0; }
/* The one lifetime entry these jobs register: BOOT SETUP's kept bytes. */
static x70_lifetime_stop unwritten_stop_hook;
int x70_lifetime_hold(x70_lifetime_stop stop, void *context)
{
    assert(!unwritten_stop_hook && !context);
    unwritten_stop_hook = stop;
    return 7;
}
void x70_lifetime_release(int handle) { assert(handle == 7 && unwritten_stop_hook); unwritten_stop_hook = 0; }
static __attribute__((unused)) void run_work(void)
{
    const FM_Work *work = scheduled_work;
    assert(work != 0);
    scheduled_work = 0;
    work->fn();
}

int fm_net_worker_start(void)
{
#ifdef WITHOUT_WORKER
    assert(!"the boot read started the worker");
#endif
    return 0;
}
int fm_net_worker_submit(fm_net_worker_job job, void *context)
{
#ifdef WITHOUT_WORKER
    assert(!"the boot read used the worker");
#endif
    assert(!worker_job && !context);
    worker_job = job;
    return 0;
}

static __attribute__((unused)) void run_worker(void)
{
    fm_net_worker_job job = worker_job;
    assert(job != 0);
    worker_job = 0;
    assert(job(0) == 0);
}

/* Runs the stage-1 read a refresh asked for, on this build's task. */
static void read_boot_for_test(void)
{
#ifdef WITHOUT_WORKER
    run_work();
#else
    run_worker();
#endif
}

/* tick_at_timer_start: the setup timer fires as a start arms it, before the
 * start has published its backup (review 4: an active backup with nothing
 * pending yet). */
static int tick_at_timer_start, in_tick, timer_stopped_last;
static void tick(void);
int x70_timer_start(struct x70_timer *timer, unsigned int id, unsigned int ms,
                    void (*callback)(void))
{
    assert(ms == 10);
    assert(id == X70_TIMER_PERIODIC);
    timer_callback = callback;
    timer->running = timer_result == 0;
    timer_stopped_last = 0;
    /* Never armed again from its own callback (review 5). */
    assert(!in_tick);
    if (tick_at_timer_start && timer_result == 0) {
        tick_at_timer_start = 0;
        tick();
    }
    return timer_result;
}

int x70_timer_stop(struct x70_timer *timer)
{
    if (timer->running)
        timer_stopped_last = 1;
    timer->running = 0;
    return 0;
}

/* Auto power-off holds the backup and MANUAL take; zero whenever neither
 * runs. hold_result -1: the hold cannot start. */
static int power_holds, hold_result;
int FM_PowerHold_take(void) { if (hold_result) return hold_result; ++power_holds; return 0; }
void FM_PowerHold_give(void) { assert(power_holds > 0); --power_holds; }

/* card_busy: a mod's SD card job runs (lib/cardio). */
static int card_busy;
int FM_Cardio_busy(void) { return card_busy; }

/* during_read: runs inside a stage-1 read, after the blocks were read (a
 * MANUAL on the UI that preempts the read's work before it publishes). */
static void (*during_read)(void);
int FM_NandBootloader_installed(void)
{
    const int result = installed;
    void (*hook)(void) = during_read;
    during_read = 0;
    if (hook) hook();
    return result;
}
/* MANUAL writes the flash with auto power-off held off. */
/* The installer's kept bytes after UNWRITTEN, and its retry's result. */
static int kept, retry_result, retry_count, install_result;
/* The retry keeps the bytes whatever it returns; giving up is refused (a
 * retry is writing them). */
static int retry_keeps, give_up_refused;
int FM_NandBootloader_uninstall(void)
{
    assert(power_holds >= 1);
    ++uninstall_count;
    kept = uninstall_result == FM_NAND_UNWRITTEN;
    return uninstall_result;
}
static unsigned int install_count;
int FM_NandBootloader_install(void) { ++install_count; kept = install_result == FM_NAND_UNWRITTEN; return install_result; }
int FM_NandBootloader_unwritten(void) { return kept; }
int FM_NandBootloader_retry(void)
{
    assert(kept && power_holds >= 1);
    ++retry_count;
    if (retry_result != FM_NAND_UNWRITTEN && retry_result != FM_NAND_BUSY && !retry_keeps)
        kept = 0;
    return retry_result;
}
int FM_NandBootloader_giveUp(void)
{
    if (!kept || give_up_refused) return 0;
    kept = 0;
    return 1;
}
/* tick_in_start: the setup timer fires while a start runs (the UI's start
 * and the tick racing), before lib/nand-backup has published BUSY, as its
 * begin() allows; a start already running answers BUSY, as its gate does.
 * busy_starts: that many starts are refused BUSY first, accepting nothing
 * (another SD card job). An accepted start publishes BUSY, as begin() does
 * before it returns. */
static int tick_in_start, in_start, busy_starts;
static int (*last_then)(void);
static unsigned int refused_starts;
int FM_NandBackup_start(int (*then)(void))
{
    if (in_start)
        return FM_NAND_BUSY;
    if (tick_in_start) {
        tick_in_start = 0;
        in_start = 1;
        tick();
        in_start = 0;
    }
    if (busy_starts) {
        --busy_starts;
        ++refused_starts;
        return FM_NAND_BUSY;
    }
    if (then) {
        last_then = then;
        ++backup_install_count;
    } else {
        ++backup_count;
    }
    if (start_result == FM_NAND_OK)
        FM_NandBackup_progress.result = FM_NAND_BUSY;
    return start_result;
}

int FM_NandBackup_scan(void)
{
    ++scan_count;
    if (scan_result == FM_NAND_OK)
        FM_NandBackup_saved.result = FM_NAND_BUSY;
    return scan_result;
}

void FM_NandBackup_name(char name[13], unsigned int number)
{
    snprintf(name, 13, "X70_%03u.IMG", number);
}

/* The scan in flight ends with two complete backups listed. */
static void scan_lists_two(void)
{
    assert(FM_NandBackup_saved.result == FM_NAND_BUSY);
    FM_NandBackup_saved.count = 2;
    strcpy(FM_NandBackup_saved.names[0], "X70_002.IMG");
    strcpy(FM_NandBackup_saved.names[1], "X70_001.IMG");
    strcpy(FM_NandBackup_saved.next, "X70_003.IMG");
    FM_NandBackup_saved.result = FM_NAND_OK;
}

static void tick(void)
{
    assert(timer_callback != 0);
    ++in_tick;
    timer_callback();
    --in_tick;
}

#ifdef WITHOUT_WORKER
/* Without the worker the read runs as work, and tries again a second later
 * while another job holds the block buffer. */
static void test_boot_read_after_boot(void)
{
    installed = 1;
    FM_BootBackground_publish();
    FM_BootBackground_schedule_read();
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_UNKNOWN && scheduled_after == 0);
    run_work();
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_AUTOMATIC && !scheduled_work);
    installed = FM_NAND_BUSY;
    FM_BootBackground_schedule_read();
    run_work();
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_AUTOMATIC);
    assert(scheduled_work != 0 && scheduled_after == 1000);
    installed = 0;
    run_work();
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_MANUAL && !scheduled_work);
    /* While a mod's SD card job runs, the read waits (a second at a time)
     * and reads once the card is free. */
    installed = 1;
    card_busy = 1;
    FM_BootBackground_schedule_read();
    run_work();
    run_work();
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_MANUAL);
    assert(scheduled_work != 0 && scheduled_after == 1000);
    card_busy = 0;
    run_work();
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_AUTOMATIC && !scheduled_work);
    installed = 0;
    FM_BootBackground_schedule_read();
    run_work();
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_MANUAL);
}
#else
static void test_boot_read_after_boot(void)
{
    installed = 1;
    FM_BootBackground_publish();
    FM_BootBackground_schedule_read();
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_UNKNOWN);
    run_worker();
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_AUTOMATIC);
    installed = FM_NAND_BUSY;
    FM_BootBackground_schedule_read();
    run_worker();
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_AUTOMATIC);
    installed = 0;
    FM_BootBackground_schedule_read();
    run_worker();
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_MANUAL);
    assert(!scheduled_work && !scheduled_after);
}
#endif

static void test_boot_selection(void)
{
    installed = 1;
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_AUTOMATIC) == 0);
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_AUTOMATIC);
    assert(backup_install_count == 0);
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_MANUAL) == 0);
    assert(uninstall_count == 1);
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_MANUAL);
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_UNKNOWN) == FM_NAND_ARGUMENT);
}

static void test_backup_and_install_progress(void)
{
    unsigned int before = changed_count;
    installed = 0;
    FM_NandBackup_progress.result = FM_NAND_BUSY;
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_AUTOMATIC) == 0);
    assert(backup_install_count == 1);
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_RUNNING);
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_MANUAL);
    assert(changed_count == before + 1);
    /* Auto power-off waits for the backup and the install after it. */
    assert(power_holds == 1);

    strcpy(FM_NandBackup_progress.name, "X70_001.IMG");
    FM_NandBackup_progress.blocks_done = 4;
    FM_NandBackup_progress.blocks_total = 1000;
    tick();
    assert(FM_Setup_state()->backup_done == 4);
    assert(FM_Setup_state()->backup_total == 1000);
    assert(strcmp(FM_Setup_state()->backup_name, "X70_001.IMG") == 0);
    before = changed_count;
    tick();
    assert(changed_count == before);

    FM_NandBackup_progress.blocks_done = FM_NandBackup_progress.blocks_total;
    FM_NandBackup_progress.result = FM_NAND_OK;
    tick();
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_DONE);
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_AUTOMATIC);
    assert(power_holds == 0);
    /* The finished backup joins the list. */
    tick();
    assert(scan_count == 2);
    scan_lists_two();
    tick();
    assert(FM_Setup_state()->backups_listed);
    assert(FM_Setup_state()->backup_count == 2);
    tick();
}

/* Before the first listing ends, the page shows the body's first name. */
static void test_first_name_before_listing(void)
{
    assert(FM_Setup_state()->backup_next[0] == '\0');
    assert(FM_Setup_listBackups() == 0);
    assert(scan_count == 1);
    assert(!FM_Setup_state()->backups_listed);
    assert(strcmp(FM_Setup_state()->backup_next, "X70_001.IMG") == 0);
    scan_lists_two();
    tick();
    assert(FM_Setup_state()->backups_listed);
    assert(strcmp(FM_Setup_state()->backup_next, "X70_003.IMG") == 0);
    tick();
}

static void test_listing_holds_a_backup_until_it_ends(void)
{
    const unsigned int before = backup_count;
    assert(FM_Setup_listBackups() == 0);
    assert(scan_count == 3);
    /* A backup asked for during the listing waits for it. */
    FM_NandBackup_progress.result = FM_NAND_OK;
    assert(FM_Setup_backup() == 0);
    assert(backup_count == before);
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_RUNNING);
    tick();
    assert(backup_count == before);
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_RUNNING);
    FM_NandBackup_progress.result = FM_NAND_BUSY;
    scan_lists_two();
    tick();
    assert(backup_count == before + 1);
    assert(strcmp(FM_Setup_state()->backups[0], "X70_002.IMG") == 0);
    assert(strcmp(FM_Setup_state()->backup_next, "X70_003.IMG") == 0);
    FM_NandBackup_progress.result = FM_NAND_OK;
    tick();
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_DONE);
    tick();
    scan_lists_two();
    tick();
    tick();

    /* A listing that cannot start is not retried. */
    scan_result = FM_NAND_GEOMETRY;
    assert(FM_Setup_listBackups() == 0);
    tick();
    assert(scan_count == 5);
    scan_result = FM_NAND_OK;
    /* With nothing to poll the timer stops, and a start arms it again. */
    tick();
    assert(timer_stopped_last);
}

static void test_backup_failure(void)
{
    const unsigned int before = backup_count;
    FM_NandBackup_progress.result = FM_NAND_BUSY;
    start_result = FM_NAND_OK;
    assert(FM_Setup_backup() == 0);
    assert(backup_count == before + 1);
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_RUNNING);
    FM_NandBackup_progress.result = FM_NAND_MEMORY;
    tick();
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_FAILED);
    assert(power_holds == 0);
    /* The page shows the backup's own reason, not a generic failure. */
    assert(FM_Setup_state()->backup_error.code == FM_NAND_MEMORY);
    assert(strcmp(FM_Setup_state()->backup_error.text,
                  "Not enough free memory for the backup. Error -11.") == 0);
    /* A backup that ends because another job held the block buffer ends the
     * page's backup and gives back its power hold. */
    FM_NandBackup_progress.result = FM_NAND_BUSY;
    assert(FM_Setup_backup() == 0);
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_RUNNING && power_holds == 1);
    FM_NandBackup_progress.result = FM_NAND_IN_USE;
    tick();
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_FAILED);
    assert(power_holds == 0);
    assert(strcmp(FM_Setup_state()->backup_error.text,
                  "Internal memory was in use by another task. Error -14.") == 0);
    tick();
    scan_lists_two();
    tick();
    tick();
    start_result = FM_NAND_SD_CARD;
    assert(FM_Setup_backup() == FM_NAND_SD_CARD);
    assert(power_holds == 0);
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_FAILED);
    assert(strcmp(FM_Setup_state()->backup_error.text,
                  "Could not write to the SD card. Error -8.") == 0);
    /* The failed start lists the SD card again, then the timer stops. */
    tick();
    scan_lists_two();
    tick();
    tick();
    timer_result = -1;
    assert(FM_Setup_backup() == FM_NAND_TIMER);
    assert(FM_Setup_state()->backup_error.code == FM_NAND_TIMER);
    assert(power_holds == 0);
    timer_result = 0;
}

/* An install or uninstall that fails after it may have changed block 2
 * leaves BOOT UNKNOWN; one refused before any change leaves it as it was. */
static void test_install_failure_makes_boot_unknown(void)
{
    installed = 1;
    uninstall_result = FM_NAND_REFUSED;
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_MANUAL) == FM_NAND_REFUSED);
    assert(FM_Setup_state()->boot != FM_SETUP_BOOT_UNKNOWN);
    uninstall_result = FM_NAND_VERIFY;
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_MANUAL) == FM_NAND_VERIFY);
    /* The block may be erased with no bytes kept: the page says so. */
    assert(FM_Setup_state()->boot_job == FM_SETUP_BOOT_FAILED);
    assert(strstr(FM_Setup_state()->boot_error.text, "Do not switch the camera off."));
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_UNKNOWN);
    uninstall_result = 0;
}

/* The timer ticks while the UI starts the backup: one start, still running,
 * the hold kept; the tick does not start a second one and fail the first. */
static void test_tick_during_start(void)
{
    const unsigned int before = backup_count;
    FM_NandBackup_progress.result = FM_NAND_BUSY;
    start_result = FM_NAND_OK;
    tick_in_start = 1;
    assert(FM_Setup_backup() == 0);
    assert(!tick_in_start);
    assert(backup_count == before + 1);
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_RUNNING);
    assert(power_holds == 1);
    FM_NandBackup_progress.result = FM_NAND_OK;
    tick();
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_DONE);
    assert(power_holds == 0);
}

/* Review 4: the timer polls between the claim and lib/nand-backup's BUSY,
 * with the last job's result still there: zero after power on, a failure
 * after one. The backup stays RUNNING with its hold until its own result. */
static void test_stale_result_before_busy(int previous)
{
    const unsigned int installs = backup_install_count;
    installed = 0;
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_MANUAL) == 0);
    FM_NandBackup_progress.result = previous;
    start_result = FM_NAND_OK;
    tick_in_start = 1;
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_AUTOMATIC) == 0);
    assert(!tick_in_start && backup_install_count == installs + 1);
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_RUNNING);
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_MANUAL);
    assert(power_holds == 1);
    tick();
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_RUNNING && power_holds == 1);
    FM_NandBackup_progress.result = FM_NAND_OK;
    tick();
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_DONE);
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_AUTOMATIC);
    assert(power_holds == 0);
    tick();
    scan_lists_two();
    tick();
    tick();
}

/* Review 4: a tick as the start arms the timer, before it publishes the
 * backup, neither ends it nor stops the timer under it. */
static void test_tick_before_publication(void)
{
    const unsigned int installs = backup_install_count;
    installed = 0;
    FM_NandBackup_progress.result = FM_NAND_OK;
    start_result = FM_NAND_OK;
    tick_at_timer_start = 1;
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_AUTOMATIC) == 0);
    assert(!tick_at_timer_start && backup_install_count == installs + 1);
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_RUNNING && power_holds == 1);
    FM_NandBackup_progress.result = FM_NAND_OK;
    tick();
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_DONE && power_holds == 0);
    tick();
    scan_lists_two();
    tick();
    tick();
}

/* Review 4: no install without the power hold, and no MANUAL either: both
 * are refused before any flash write, and BOOT stays as it was. */
static void test_no_hold_no_write(void)
{
    const unsigned int installs = backup_install_count, uninstalls = uninstall_count;
    installed = 0;
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_MANUAL) == 0);
    hold_result = -1;
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_AUTOMATIC) == FM_SETUP_NO_POWER_HOLD);
    assert(backup_install_count == installs && power_holds == 0);
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_FAILED);
    assert(FM_Setup_state()->backup_error.code == FM_SETUP_NO_POWER_HOLD);
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_MANUAL && !FM_Setup__backing_up());
    installed = 1;
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_MANUAL) == FM_SETUP_NO_POWER_HOLD);
    assert(uninstall_count == uninstalls && power_holds == 0);
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_MANUAL && !FM_Setup__backing_up());
    hold_result = 0;
    /* With the hold, MANUAL writes (the uninstall asserts the hold) and gives it back. */
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_MANUAL) == 0);
    assert(uninstall_count == uninstalls + 1 && power_holds == 0);
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_MANUAL);
    assert(!FM_Setup__backing_up());
    installed = 0;
}

/* A start refused for now (another SD card job) accepted nothing: it waits
 * and tries again on the timer, still RUNNING with its hold. */
static void test_busy_start_waits(void)
{
    const unsigned int before = backup_count, refused = refused_starts;
    FM_NandBackup_progress.result = FM_NAND_OK;
    start_result = FM_NAND_OK;
    busy_starts = 2;
    assert(FM_Setup_backup() == 0);
    assert(refused_starts == refused + 1 && backup_count == before);
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_RUNNING && power_holds == 1);
    tick();
    assert(refused_starts == refused + 2 && backup_count == before);
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_RUNNING);
    tick();
    assert(backup_count == before + 1);
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_RUNNING && power_holds == 1);
    FM_NandBackup_progress.result = FM_NAND_OK;
    tick();
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_DONE && power_holds == 0);
    tick();
    scan_lists_two();
    tick();
    tick();
}

/* A tick that fires while another publishes the end of a backup returns at
 * once (without the lock it would start the listing the end asked for, from
 * inside the first tick). */
static void test_one_tick_at_a_time(void)
{
    const unsigned int scans = scan_count;
    FM_NandBackup_progress.result = FM_NAND_OK;
    start_result = FM_NAND_OK;
    assert(FM_Setup_backup() == 0);
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_RUNNING && power_holds == 1);
    FM_NandBackup_progress.result = FM_NAND_OK;
    tick_in_changed = 2;
    tick();
    assert(!tick_in_changed && scan_count == scans);
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_DONE && power_holds == 0);
    tick();
    scan_lists_two();
    tick();
    tick();
}

#ifdef WITHOUT_WORKER
/* Review 4: a read of stage 1 that read AUTOMATIC just before a MANUAL ran
 * does not publish it over the MANUAL's result. */
static void manual_now(void)
{
    installed = 1;
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_MANUAL) == 0);
}
static void test_stale_read_dropped(void)
{
    installed = 1;
    during_read = manual_now;
    FM_Setup_refreshBoot();
    run_work();
    assert(!during_read);
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_MANUAL);
    installed = 0;
}
#endif

/* Review 5: a backup that failed reading NAND wrote nothing: BOOT stays.
 * One whose install ran and failed VERIFY may have changed block 2: UNKNOWN. */
static void test_unknown_only_after_install(void)
{
    installed = 0;
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_MANUAL) == 0);
    start_result = FM_NAND_OK;
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_AUTOMATIC) == 0);
    FM_NandBackup_progress.result = FM_NAND_READ;
    tick();
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_FAILED);
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_MANUAL);
    tick();
    scan_lists_two();
    tick();
    tick();
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_AUTOMATIC) == 0);
    {
        const unsigned int installs = install_count;
        assert(last_then && last_then() == 0 && install_count == installs + 1);
    }
    FM_NandBackup_progress.result = FM_NAND_VERIFY;
    tick();
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_UNKNOWN);
    tick();
    scan_lists_two();
    tick();
    tick();
}

/* MANUAL ends UNWRITTEN: BOOT is unknown; while the installer keeps the
 * bytes auto power-off stays held off and TEARDOWN is refused. A retry that
 * again does not take asks again. One that finds stock's driver up tries by
 * itself a second apart, for a minute, then asks again. One that writes
 * gives both holds back and reads stage 1. */
static void test_unwritten_is_kept_for_a_retry(void)
{
    int waits;
    installed = 1;
    uninstall_result = FM_NAND_UNWRITTEN;
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_MANUAL) == FM_NAND_UNWRITTEN);
    uninstall_result = 0;
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_UNKNOWN);
    assert(FM_Setup_state()->boot_unwritten == FM_SETUP_UNWRITTEN_ASKING);
    assert(power_holds == 1 && !FM_Setup__backing_up());
    /* TEARDOWN while UNWRITTEN: refused, and the bytes stay kept. */
    assert(unwritten_stop_hook && unwritten_stop_hook(0) == X70_LIFETIME_BUSY && kept);
    /* Another job cannot start over them. */
    retry_result = FM_NAND_UNWRITTEN;
    assert(FM_Setup_retryBoot() == FM_NAND_UNWRITTEN && kept && power_holds == 1);
    assert(FM_Setup_state()->boot_unwritten == FM_SETUP_UNWRITTEN_ASKING);
    /* A retry that could not start for another reason keeps the bytes too:
     * both holds stay, whatever the result says. */
    retry_result = FM_NAND_GEOMETRY;
    retry_keeps = 1;
    assert(FM_Setup_retryBoot() == FM_NAND_GEOMETRY && kept && power_holds == 1);
    assert(unwritten_stop_hook && FM_Setup_state()->boot_unwritten == FM_SETUP_UNWRITTEN_ASKING);
    retry_keeps = 0;
    /* Giving up while a retry writes the bytes lets nothing go. */
    give_up_refused = 1;
    FM_Setup_giveUpBoot();
    assert(kept && power_holds == 1 && unwritten_stop_hook);
    assert(FM_Setup_state()->boot_unwritten == FM_SETUP_UNWRITTEN_ASKING);
    give_up_refused = 0;
    /* Stock has the driver up: sixty more tries, then the question again. */
    retry_result = FM_NAND_BUSY;
    retry_count = 0;
    scheduled_work = 0;
    assert(FM_Setup_retryBoot() == FM_NAND_BUSY && kept && power_holds == 1);
    for (waits = 0; waits < 60; ++waits) {
        assert(FM_Setup_state()->boot_unwritten == FM_SETUP_UNWRITTEN_TRYING);
        assert(FM_Setup_retryBoot() == FM_NAND_BUSY);
        assert(scheduled_after == 1000);
        run_work();
    }
    assert(retry_count == 61 && !scheduled_work && kept && power_holds == 1);
    assert(FM_Setup_state()->boot_unwritten == FM_SETUP_UNWRITTEN_ASKING);
    /* The retry's work is refused: no automatic tries, the question stays. */
    schedule_refused = 1;
    retry_count = 0;
    assert(FM_Setup_retryBoot() == FM_NAND_BUSY && retry_count == 1 && !scheduled_work);
    assert(FM_Setup_state()->boot_unwritten == FM_SETUP_UNWRITTEN_ASKING && kept && power_holds == 1);
    schedule_refused = 0;
    /* Stock lets go during the wait: the next try writes. The work is newly
     * pending (lib/work answers 1), and the page shows TRYING meanwhile. */
    assert(FM_Setup_retryBoot() == FM_NAND_BUSY);
    assert(FM_Setup_state()->boot_unwritten == FM_SETUP_UNWRITTEN_TRYING);
    assert(scheduled_work && scheduled_after == 1000);
    installed = 0;
    retry_result = 0;
    run_work();
    assert(!kept && power_holds == 0 && !unwritten_stop_hook);
    assert(FM_Setup_state()->boot_unwritten == FM_SETUP_UNWRITTEN_NONE);
    read_boot_for_test();
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_MANUAL);
    /* Again, and the user gives up: the bytes and both holds go. */
    installed = 1;
    uninstall_result = FM_NAND_UNWRITTEN;
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_MANUAL) == FM_NAND_UNWRITTEN && power_holds == 1);
    uninstall_result = 0;
    FM_Setup_giveUpBoot();
    assert(!kept && power_holds == 0 && !unwritten_stop_hook);
    assert(FM_Setup_state()->boot_unwritten == FM_SETUP_UNWRITTEN_NONE);
    installed = 0;
    read_boot_for_test();
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_MANUAL);
}

/* AUTOMATIC whose install ends UNWRITTEN: the backup itself is complete, so
 * the page shows no failed backup, during the question or after TRY AGAIN
 * wrote the block. The question, the kept bytes and the hold stay. */
static void test_unwritten_install_is_not_a_failed_backup(void)
{
    installed = 0;
    start_result = FM_NAND_OK;
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_AUTOMATIC) == 0);
    install_result = FM_NAND_UNWRITTEN;
    assert(last_then && last_then() == FM_NAND_UNWRITTEN && kept);
    FM_NandBackup_progress.result = FM_NAND_UNWRITTEN;
    tick();
    install_result = 0;
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_DONE);
    assert(FM_Setup_state()->backup_error.code == 0 && !FM_Setup_state()->backup_error.text[0]);
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_UNKNOWN);
    assert(FM_Setup_state()->boot_unwritten == FM_SETUP_UNWRITTEN_ASKING && kept && power_holds == 1);
    tick();
    scan_lists_two();
    tick();
    tick();
    retry_result = FM_NAND_OK;
    installed = 1;
    assert(FM_Setup_retryBoot() == FM_NAND_OK && !kept && power_holds == 0);
    assert(FM_Setup_state()->boot_unwritten == FM_SETUP_UNWRITTEN_NONE);
    assert(FM_Setup_state()->backup == FM_SETUP_BACKUP_DONE && !FM_Setup_state()->backup_error.text[0]);
    read_boot_for_test();
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_AUTOMATIC);
    installed = 0;
}

/* MANUAL while stock has the NAND driver up: the installer answers BUSY with
 * nothing written (it writes only on a driver it started), BOOT stays as it
 * was, and the page can ask again. A mod's SD card job does not hold it off:
 * the SD card path never uses the NAND driver. */
static void test_manual_waits_for_stock_nand(void)
{
    const unsigned int uninstalls = uninstall_count;
    const enum FM_SetupBoot before = FM_Setup_state()->boot;
    installed = 1;
    uninstall_result = FM_NAND_BUSY;
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_MANUAL) == FM_NAND_BUSY);
    assert(uninstall_count == uninstalls + 1 && power_holds == 0 && !FM_Setup__backing_up());
    assert(FM_Setup_state()->boot == before);
    uninstall_result = 0;
    card_busy = 1;
    assert(FM_Setup_setBoot(FM_SETUP_BOOT_MANUAL) == 0);
    card_busy = 0;
    assert(uninstall_count == uninstalls + 2);
    assert(FM_Setup_state()->boot == FM_SETUP_BOOT_MANUAL);
    installed = 0;
}

int main(void)
{
    memset(&FM_NandBackup_progress, 0, sizeof FM_NandBackup_progress);
    test_boot_read_after_boot();
    test_boot_selection();
    test_first_name_before_listing();
    test_backup_and_install_progress();
    test_listing_holds_a_backup_until_it_ends();
    test_backup_failure();
    test_tick_during_start();
    test_install_failure_makes_boot_unknown();
    test_stale_result_before_busy(0);
    test_stale_result_before_busy(FM_NAND_SD_CARD);
    test_tick_before_publication();
    test_no_hold_no_write();
    test_busy_start_waits();
    test_one_tick_at_a_time();
    test_unknown_only_after_install();
    test_manual_waits_for_stock_nand();
    test_unwritten_is_kept_for_a_retry();
    test_unwritten_install_is_not_a_failed_backup();
#ifdef WITHOUT_WORKER
    test_stale_read_dropped();
#endif
    return 0;
}
