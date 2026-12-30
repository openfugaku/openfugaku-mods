/* BOOT SETUP: MANUAL or AUTOMATIC, from the stage-1 blocks
 * (sd-boot-v2-stage1-internal-flash-install). AUTOMATIC backs up the
 * internal data first (backup/) and installs only after a complete backup. */
#include "../setup_internal.h"

#include "fm_nand_bootloader.h"
#include "fm_power_hold.h"
#include "fm_work.h"
#include "read_boot.h"
#include "x70mod.h"
#include "x70_lifetime.h"

/* BOOT's one published value: (generation << 2) | (boot + 1). Every change
 * (an install, a MANUAL, a failure that may have changed block 2) moves the
 * generation on; a read of stage 1 publishes what it read only while no
 * change has come since it began, so a read that finished just before a
 * MANUAL or an install cannot overwrite their result afterwards. Uncached:
 * the UI, the timer and the read's work all write it. */
X70_SHARED static volatile unsigned int boot_word;
/* lib/cardio: 1 while a mod's SD card job runs. */
extern int FM_Cardio_busy(void);

static unsigned int boot_code(enum FM_SetupBoot boot)
{
    return (unsigned int)((int)boot + 1) & 3u;
}

void FM_Setup__boot_sync(struct FM_SetupState *state)
{
    state->boot = (enum FM_SetupBoot)((int)(boot_word & 3u) - 1);
}

static void boot_set(enum FM_SetupBoot boot)
{
    unsigned int old, word;
    do {
        old = boot_word;
        word = (((old >> 2) + 1) << 2) | boot_code(boot);
    } while (!__sync_bool_compare_and_swap(&boot_word, old, word));
    FM_Setup__boot_sync(FM_Setup__edit());
    FM_Setup__changed();
}

/* A read that began at `seen` publishes `boot` unless a change came since. */
static void boot_read_publish(unsigned int seen, enum FM_SetupBoot boot)
{
    const unsigned int word = (((seen >> 2) + 1) << 2) | boot_code(boot);
    if (__sync_bool_compare_and_swap(&boot_word, seen, word)) {
        FM_Setup__boot_sync(FM_Setup__edit());
        FM_Setup__changed();
    }
}

/* Facts the page shows that take waiting to read: the stage-1 blocks tell
 * MANUAL from AUTOMATIC (reading them may first start the NAND driver). It
 * is read once after boot, on the mod worker, or as work on the timer task
 * (where the backup reads NAND too) on a body without the worker; never on
 * the UI task. A backup that holds the block buffer publishes the boot setup
 * itself. */
int FM_Setup__readBoot(void)
{
    const unsigned int seen = boot_word;
    int installed;

    /* A backup (its install) or a MANUAL owns the boot setup and publishes
     * it itself. */
    if (FM_Setup__backing_up())
        return 0;
    installed = FM_NandBootloader_installed();
    if (installed != FM_NAND_BUSY)
        boot_read_publish(seen, installed > 0 ? FM_SETUP_BOOT_AUTOMATIC
                                : installed == 0 ? FM_SETUP_BOOT_MANUAL
                                : FM_SETUP_BOOT_UNKNOWN);
    return installed;
}

/* Another job may hold the block buffer for a moment, or stock may have the
 * NAND driver up for a request of its own: try again, at most READ_TRIES
 * times a second apart. A mod's SD card job (lib/cardio: recipes read their
 * library after boot) is waited out first, a second at a time, for at most
 * CARD_WAITS seconds: this work runs on the timer task, which also advances
 * that job. */
enum { READ_TRIES = 10, READ_RETRY_MS = 1000, CARD_WAITS = 120 };
/* The page's refresh (UI) resets them while the read's work (timer) counts. */
X70_SHARED static unsigned int read_tries, card_waits;
static void read_boot_work(void);
FM_WORK_DEFINE(boot_read, read_boot_work, FM_PHASE_OVERLAYS);
static void read_boot_work(void)
{
    if (card_waits < CARD_WAITS && FM_Cardio_busy()) {
        ++card_waits;
        (void)FM_Work_scheduleAfter(&boot_read, READ_RETRY_MS);
        return;
    }
    if (FM_Setup__readBoot() == FM_NAND_BUSY && ++read_tries < READ_TRIES)
        (void)FM_Work_scheduleAfter(&boot_read, READ_RETRY_MS);
}

static void schedule_read(void)
{
    FM_Setup__scheduleBootRead(&boot_read);
}
FM_ON(FM_BootBackground, schedule_read);

/* An install or uninstall that ends with UNWRITTEN, WRITE, VERIFY or READ may
 * have erased or programmed block 2 before it failed: what stage 1 holds is
 * no longer known, so BOOT shows UNKNOWN (no SET row) until a read tells. */
static int stage1_may_have_changed(int result)
{
    return result == FM_NAND_UNWRITTEN || result == FM_NAND_WRITE || result == FM_NAND_VERIFY ||
           result == FM_NAND_READ;
}

static void boot_unknown(void)
{
    boot_set(FM_SETUP_BOOT_UNKNOWN);
}

/* A MANUAL or a retry that failed after it may have erased block 2, with no
 * bytes kept to try again from: the page says so (FM_SetupState.boot_error).
 * VERIFY is the installer's word for bytes that went wrong in memory. */
#define BOOT_NOT_WRITTEN "The boot block was not written. Do not switch the camera off."
static void boot_failed(int result)
{
    struct FM_SetupState *state = FM_Setup__edit();
    state->boot_job = FM_SETUP_BOOT_FAILED;
    FM_Setup__fail(&state->boot_error, FM_SETUP_FAILURE_BOOT, result,
                   result == FM_NAND_VERIFY ? BOOT_NOT_WRITTEN :
                                              "Could not read internal memory.", 0);
    FM_Setup__changed();
}

static void boot_failure_cleared(void)
{
    struct FM_SetupState *state = FM_Setup__edit();
    if (state->boot_job == FM_SETUP_BOOT_FAILED)
        state->boot_job = FM_SETUP_BOOT_IDLE;
}

/* UNWRITTEN: block 2 may hold neither version, and the installer keeps the
 * checked bytes until FM_Setup_retryBoot writes them or FM_Setup_giveUpBoot
 * lets them go. For as long, auto power-off is held off (the camera would
 * not start from internal memory again) and TEARDOWN is refused: it would
 * unload the code that can still write them. */
X70_SHARED static volatile unsigned int unwritten_held;
X70_SHARED static int unwritten_power, unwritten_lifetime;

static int unwritten_stop(void *context)
{
    (void)context;
    return X70_LIFETIME_BUSY;
}

static void unwritten_show(enum FM_SetupBootUnwritten shown)
{
    FM_Setup__edit()->boot_unwritten = (uint8_t)shown;
    FM_Setup__changed();
}

static void hold_unwritten(int result)
{
    if (result != FM_NAND_UNWRITTEN)
        return;
    if (__sync_bool_compare_and_swap(&unwritten_held, 0, 1)) {
        unwritten_power = FM_PowerHold_take() == 0;
        unwritten_lifetime = x70_lifetime_hold(unwritten_stop, 0);
    }
    unwritten_show(FM_SETUP_UNWRITTEN_ASKING);
}

static void release_unwritten(void)
{
    if (__sync_bool_compare_and_swap(&unwritten_held, 1, 0)) {
        if (unwritten_power)
            FM_PowerHold_give();
        if (unwritten_lifetime > 0)
            x70_lifetime_release(unwritten_lifetime);
        unwritten_power = unwritten_lifetime = 0;
    }
    unwritten_show(FM_SETUP_UNWRITTEN_NONE);
}

/* A retry that found stock's NAND driver up asks again by itself. */
enum { RETRY_WAITS = 60, RETRY_WAIT_MS = 1000 };
X70_SHARED static unsigned int retry_waits;
static void retry_boot_work(void);
FM_WORK_DEFINE(boot_retry, retry_boot_work, FM_PHASE_OVERLAYS);

static int retry_boot_now(void)
{
    const int result = FM_NandBootloader_retry();
    /* Both holds last exactly as long as the bytes are kept, whatever the
     * result says: a retry that could not start keeps them too. */
    if (FM_NandBootloader_unwritten()) {
        if (result == FM_NAND_BUSY && ++retry_waits <= RETRY_WAITS) {
            /* TRYING before the work is armed: the work runs on the timer
             * task and tries only in TRYING. Armed is 1 (newly pending) or
             * 0 (already pending); negative is refused, and the page asks. */
            unwritten_show(FM_SETUP_UNWRITTEN_TRYING);
            if (FM_Work_scheduleAfter(&boot_retry, RETRY_WAIT_MS) >= 0)
                return result;
        }
        unwritten_show(FM_SETUP_UNWRITTEN_ASKING);
        return result;
    }
    release_unwritten();
    /* Written: a read tells MANUAL from AUTOMATIC. Otherwise unknown. */
    if (result == FM_NAND_OK) {
        FM_Setup_refreshBoot();
    } else if (stage1_may_have_changed(result)) {
        boot_unknown();
        boot_failed(result);
    }
    return result;
}

static void retry_boot_work(void)
{
    if (FM_Setup_state()->boot_unwritten == FM_SETUP_UNWRITTEN_TRYING)
        (void)retry_boot_now();
}

int FM_Setup_retryBoot(void)
{
    if (FM_Setup_state()->boot_unwritten != FM_SETUP_UNWRITTEN_ASKING)
        return FM_NAND_BUSY;
    retry_waits = 0;
    return retry_boot_now();
}

void FM_Setup_giveUpBoot(void)
{
    if (FM_Setup_state()->boot_unwritten == FM_SETUP_UNWRITTEN_NONE)
        return;
    /* A retry is writing the bytes: they stay kept, and so do the holds. */
    if (!FM_NandBootloader_giveUp() && FM_NandBootloader_unwritten())
        return;
    FM_Work_cancel(&boot_retry);
    release_unwritten();
    FM_Setup_refreshBoot();
}

/* The backup's install: whether it ran tells a READ of the backup (nothing
 * written) from one of the install. */
X70_SHARED static volatile unsigned int install_ran;
static int install_after_backup(void)
{
    install_ran = 1;
    __sync_synchronize();
    return FM_NandBootloader_install();
}

static void installed_after_backup(int result)
{
    const unsigned int ran = install_ran;
    install_ran = 0;
    if (result == FM_NAND_OK)
        boot_set(FM_SETUP_BOOT_AUTOMATIC);
    else if (ran && stage1_may_have_changed(result))
        boot_unknown();
    /* Before the backup gives its own hold back. */
    hold_unwritten(result);
}

/* Reads stage 1 again (a page that shows UNKNOWN asks), unless a backup runs:
 * its install publishes the boot setup itself. */
void FM_Setup_refreshBoot(void)
{
    if (FM_Setup__backing_up())
        return;
    read_tries = 0;
    card_waits = 0;
    schedule_read();
}

int FM_Setup_setBoot(enum FM_SetupBoot boot)
{
    int installed, result;

    if (boot != FM_SETUP_BOOT_MANUAL && boot != FM_SETUP_BOOT_AUTOMATIC)
        return FM_NAND_ARGUMENT;
    if (FM_Setup__backing_up())
        return FM_NAND_BUSY;
    boot_failure_cleared();

    if (boot == FM_SETUP_BOOT_AUTOMATIC) {
        installed = FM_NandBootloader_installed();
        if (installed < 0)
            return installed;
        if (installed) {
            boot_set(FM_SETUP_BOOT_AUTOMATIC);
            return 0;
        }
        install_ran = 0;
        return FM_Setup__start_backup(install_after_backup, installed_after_backup);
    }
    /* MANUAL erases and programs block 2 within this call: it owns the setup
     * (no backup, install or read publishes meanwhile) and holds off auto
     * power-off until BOOT is published, or does not start. */
    if (!FM_Setup__claim())
        return FM_NAND_BUSY;
    if (FM_PowerHold_take() != 0) {
        FM_Setup__unclaim();
        return FM_SETUP_NO_POWER_HOLD;
    }
    installed = FM_NandBootloader_installed();
    result = installed;
    if (installed > 0) {
        /* BUSY, with nothing written, while stock has the NAND driver up
         * (the installer writes only on a driver it started): the page can
         * ask again. */
        result = FM_NandBootloader_uninstall();
        if (result >= 0) {
            installed = 0;
        } else if (stage1_may_have_changed(result)) {
            boot_unknown();
            if (result != FM_NAND_UNWRITTEN)
                boot_failed(result);
        }
        hold_unwritten(result);
    }
    if (installed == 0) {
        boot_set(FM_SETUP_BOOT_MANUAL);
        result = 0;
    }
    FM_PowerHold_give();
    FM_Setup__unclaim();
    return result;
}
