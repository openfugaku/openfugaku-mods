/* BACK UP INTERNAL DATA: lib/nand-backup's progress and its listing of the
 * SD card's backups in the state, read on the UI task's 10 ms timer while
 * either runs. */
#include "../setup_internal.h"

#include "fm_nand_backup.h"
#include "fm_power_hold.h"
#include "x70_lifetime.h"

#include <string.h>
#include "x70mod.h"

/* The page's backup has one owner at a time, the caller that moved `phase`
 * into its current value; only that caller moves it on:
 *   IDLE      no backup (a MANUAL may claim it too: FM_Setup__claim);
 *   CLAIMED   a start or a MANUAL owns it while it sets up;
 *   PENDING   set up, waiting for the SD card listing to end, or for
 *             lib/nand-backup or the SD card to be free;
 *   STARTING  one caller, the UI's start or the timer's tick, is in
 *             FM_NandBackup_start;
 *   RUNNING   lib/nand-backup accepted it: only from now on is its result
 *             this backup's (before, it is the last job's, or zero);
 *   ENDING    the caller that ends it publishes the result, BOOT, then gives
 *             the power hold back, then sets IDLE.
 * Uncached (X70_SHARED), like lib/nand-backup's: nothing here proves the UI
 * and the timer run on one core, whose caches would then agree. */
enum { PHASE_IDLE, PHASE_CLAIMED, PHASE_PENDING, PHASE_STARTING, PHASE_RUNNING, PHASE_ENDING };
X70_SHARED static volatile int phase;
X70_SHARED static struct x70_timer backup_timer;
/* listing: a scan runs; list_again: one is wanted once nothing else runs. */
X70_SHARED static volatile unsigned int listing, list_again;
/* held: this backup holds off auto power-off until it ends. */
X70_SHARED static unsigned int held;
X70_SHARED static int (*backup_then)(void);
X70_SHARED static void (*backup_done)(int result);
/* Starts lib/nand-backup or the SD card refused for now (BUSY, IN_USE):
 * nothing was accepted, so the tick tries again, for at most a minute. */
X70_SHARED static unsigned int start_retries;
enum { START_RETRIES = 6000 };

/* What a backup result means (FM_NAND_*), in the page's words. */
static const char *result_text(int result)
{
    switch (result) {
    case FM_NAND_NO_DRIVER: return "Internal memory did not start.";
    case FM_NAND_GEOMETRY: return "Internal memory has an unknown layout.";
    case FM_NAND_READ: return "Some of internal memory could not be read.";
    case FM_NAND_SD_CARD: return "Could not write to the SD card.";
    case FM_NAND_NAMES_FULL: return "/BACKUP already holds 999 backups.";
    case FM_NAND_MEMORY: return "Not enough free memory for the backup.";
    case FM_NAND_BUSY: return "A backup is already running.";
    case FM_NAND_CANCELED: return "The backup was canceled.";
    case FM_NAND_TIMER: return "The backup's timer did not start.";
    case FM_NAND_IN_USE: return "Internal memory was in use by another task.";
    case FM_NAND_REFUSED: return "Internal memory holds an unknown bootloader.";
    case FM_NAND_WRITE: return "Could not write the bootloader.";
    case FM_NAND_VERIFY: return "The boot block was not written. Do not switch the camera off.";
    case FM_SETUP_NO_POWER_HOLD: return "Could not hold off auto power-off.";
    case FM_SETUP_CARD_BUSY: return "The SD card stayed busy. Try again.";
    default: return "The backup failed.";
    }
}

static void fail(struct FM_SetupState *state, int result)
{
    state->backup = FM_SETUP_BACKUP_FAILED;
    FM_Setup__fail(&state->backup_error, FM_SETUP_FAILURE_BACKUP, result, result_text(result), 0);
}

static void backup_tick(void);

static int timer_on(void)
{
    if (backup_timer.running)
        return 0;
    return x70_timer_start(&backup_timer, X70_TIMER_PERIODIC, 10, backup_tick);
}

int FM_Setup__claim(void)
{
    return __sync_bool_compare_and_swap(&phase, PHASE_IDLE, PHASE_CLAIMED);
}

void FM_Setup__unclaim(void)
{
    __sync_synchronize();
    (void)__sync_bool_compare_and_swap(&phase, PHASE_CLAIMED, PHASE_IDLE);
}

/* The owner of phase `from` (STARTING or RUNNING) ends the backup with
 * `result`. BOOT (the install's outcome, through `done`) is published with
 * the result, before the power hold is given back; IDLE comes last, so no
 * new start can begin while this one still finishes. The SD card is listed
 * again, so the new backup joins the list. */
static void end(int from, int result)
{
    struct FM_SetupState *state;
    void (*done)(int result);
    if (!__sync_bool_compare_and_swap(&phase, from, PHASE_ENDING))
        return;
    state = FM_Setup__edit();
    done = backup_done;
    backup_done = 0;
    /* UNWRITTEN is the install's: the backup is complete on the SD card, and
     * the boot setup asks about the block (FM_SetupState.boot_unwritten). */
    if (result == FM_NAND_OK || result == FM_NAND_UNWRITTEN) {
        state->backup = FM_SETUP_BACKUP_DONE;
        state->backup_error = (struct FM_SetupError){0};
    } else {
        fail(state, result);
    }
    if (done)
        done(result);
    list_again = 1;
    FM_Setup__changed();
    if (held) {
        held = 0;
        FM_PowerHold_give();
    }
    __sync_synchronize();
    phase = PHASE_IDLE;
}

/* The UI's start and the timer's tick can both find the backup PENDING; the
 * one that moves it to STARTING starts lib/nand-backup. OK when it started
 * (RUNNING), waits again (PENDING), or another caller has it; the result
 * when the backup ended here. */
static int launch(void)
{
    int result;
    if (!__sync_bool_compare_and_swap(&phase, PHASE_PENDING, PHASE_STARTING))
        return FM_NAND_OK;
    result = FM_NandBackup_start(backup_then);
    if (result == FM_NAND_OK) {
        start_retries = 0;
        __sync_synchronize();
        phase = PHASE_RUNNING;
        return FM_NAND_OK;
    }
    if ((result == FM_NAND_BUSY || result == FM_NAND_IN_USE) && ++start_retries < START_RETRIES) {
        __sync_synchronize();
        phase = PHASE_PENDING;
        return FM_NAND_OK;
    }
    if (result == FM_NAND_BUSY)
        result = FM_SETUP_CARD_BUSY;
    end(PHASE_STARTING, result);
    return result;
}

static void list_tick(void)
{
    const struct FM_NandBackupSaved *saved = &FM_NandBackup_saved;
    struct FM_SetupState *state;

    if (!listing) {
        /* BUSY: another SD card job; the next tick tries again. */
        if (list_again && phase == PHASE_IDLE) {
            const int result = FM_NandBackup_scan();
            if (result != FM_NAND_BUSY)
                list_again = 0;
            listing = result == FM_NAND_OK;
        }
        return;
    }
    if (saved->result == FM_NAND_BUSY)
        return;
    listing = 0;
    state = FM_Setup__edit();
    if (saved->result == FM_NAND_OK) {
        memcpy(state->backups, saved->names, sizeof state->backups);
        state->backup_count = (uint16_t)saved->count;
        memcpy(state->backup_next, saved->next, sizeof state->backup_next);
        state->backups_listed = 1;
    }
    FM_Setup__changed();
}

/* One tick at a time (the timer's, or FM_Setup_listBackups' on the UI): the
 * tick that read a backup's result is the one that ends it, so a tick held
 * up after reading a result cannot end a later backup with it. */
X70_SHARED static volatile unsigned int ticking;
static void backup_poll(void);
static void backup_tick(void)
{
    if (!__sync_bool_compare_and_swap(&ticking, 0, 1))
        return;
    backup_poll();
    __sync_lock_release(&ticking);
}

static void backup_poll(void)
{
    const struct FM_NandBackupProgress *progress = &FM_NandBackup_progress;
    struct FM_SetupState *state;
    int changed = 0;

    list_tick();
    if (phase == PHASE_PENDING && !listing) {
        (void)launch();
        FM_Setup__changed();
    }
    if (phase != PHASE_RUNNING) {
        /* Nothing left to poll: the timer stops, under the claim, so no
         * start or listing can find it still running and rely on it while
         * it stops (a start that meets the claim is refused BUSY and can be
         * asked again). It is never restarted from here, its own callback. */
        if (phase == PHASE_IDLE && !listing && !list_again && FM_Setup__claim()) {
            if (!listing && !list_again)
                (void)x70_timer_stop(&backup_timer);
            FM_Setup__unclaim();
        }
        return;
    }
    state = FM_Setup__edit();
    if (state->backup_done != progress->blocks_done) {
        state->backup_done = progress->blocks_done;
        changed = 1;
    }
    if (state->backup_total != progress->blocks_total) {
        state->backup_total = progress->blocks_total;
        changed = 1;
    }
    if (strncmp(state->backup_name, progress->name, sizeof state->backup_name) != 0) {
        memcpy(state->backup_name, progress->name, sizeof state->backup_name);
        state->backup_name[sizeof state->backup_name - 1] = '\0';
        changed = 1;
    }
    if (progress->result != FM_NAND_BUSY) {
        end(PHASE_RUNNING, progress->result);
        changed = 1;
    }
    if (changed)
        FM_Setup__changed();
}

/* A backup asked for while the SD card is being listed starts when the
 * listing ends; the state shows it running from the request on. One that
 * writes the internal flash afterwards (`then`: the install) does not start
 * without the power hold: auto power-off during the erase or program could
 * leave the camera unable to start. */
int FM_Setup__start_backup(int (*then)(void), void (*done)(int result))
{
    struct FM_SetupState *state;
    int result;

    if (!FM_Setup__claim())
        return FM_NAND_BUSY;
    state = FM_Setup__edit();
    if (timer_on() != 0) {
        fail(state, FM_NAND_TIMER);
        FM_Setup__changed();
        FM_Setup__unclaim();
        return FM_NAND_TIMER;
    }
    held = FM_PowerHold_take() == 0;
    if (!held && then) {
        fail(state, FM_SETUP_NO_POWER_HOLD);
        FM_Setup__changed();
        FM_Setup__unclaim();
        return FM_SETUP_NO_POWER_HOLD;
    }
    state->backup_name[0] = '\0';
    state->backup_done = 0;
    state->backup_total = 0;
    backup_then = then;
    backup_done = done;
    start_retries = 0;
    state->backup = FM_SETUP_BACKUP_RUNNING;
    __sync_synchronize();
    phase = PHASE_PENDING;
    result = listing ? FM_NAND_OK : launch();
    FM_Setup__changed();
    return result;
}

int FM_Setup__backing_up(void)
{
    return phase != PHASE_IDLE;
}

int FM_Setup_backup(void)
{
    return FM_Setup__start_backup(0, 0);
}

/* A listing is wanted. Until the first one ends, the next backup's name is
 * this body's first, as lib/nand-backup names it. Under the claim the timer
 * is armed for it, as a start arms it. While a backup or MANUAL owns the
 * setup, the listing waits for the timer that backup runs (MANUAL's end
 * lists nothing: the next backup's end does). */
int FM_Setup_listBackups(void)
{
    int result = 0;
    if (!FM_Setup_state()->backups_listed && !FM_Setup_state()->backup_next[0]) {
        FM_NandBackup_name(FM_Setup__edit()->backup_next, 1);
        FM_Setup__changed();
    }
    list_again = 1;
    __sync_synchronize();
    if (FM_Setup__claim()) {
        result = timer_on() != 0 ? FM_NAND_TIMER : 0;
        FM_Setup__unclaim();
    }
    if (result == 0)
        backup_tick();
    return result;
}
