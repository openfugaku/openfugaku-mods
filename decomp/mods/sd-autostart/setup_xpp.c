/* X-Processor Pro BOOT SETUP. Backup and card I/O are asynchronous. Only the native
 * UI task runs the stock flash driver, after the warning has been shown. */
#include "../internal-data-backup/xpp/backup.h"
#include "../lib/fujimod-setup/setup_internal.h"
#include "fm_camera_state.h"
#include "sd_autostart.h"
#include "fm_cardio.h"
#include "x70_checksum.h"
#include "x70_lifetime.h"
#include "xpp_stock_entry.h"
#include "x70_menu.h"

extern volatile unsigned char ui_mode;

enum { POLL_MS = 100, WARN_TICKS = 8, MAX_START_POLLS = 50, CHUNK = 8192, DMA_LINE = 64 };
static struct x70_timer timer;
static unsigned int epoch, posted, warning_ticks;
#if !FM_SD_AUTOSTART_RECOVERY_ONLY
static struct FM_CardioJob card;
static unsigned char buffer[CHUNK + DMA_LINE] __attribute__((aligned(DMA_LINE)));
static unsigned int wanted, file_length, file_crc, offset, crc;
static unsigned int start_polls;
static int read_pending, card_retired;
#endif

static void changed(void)
{
    FM_Setup__changed();
    x70_menu_redraw();
}

static int allowed(void)
{
    return !x70_lifetime_stopping() && (ui_mode == 3 || ui_mode == 5 || ui_mode == 6);
}

static void finish(int code, const char *message)
{
    struct FM_SetupState *state = FM_Setup__edit();
    (void)x70_timer_stop(&timer);
    state->boot_job = code ? FM_SETUP_BOOT_FAILED : FM_SETUP_BOOT_IDLE;
    if (code) FM_Setup__fail(&state->boot_error, FM_SETUP_FAILURE_BOOT, code, message, 0);
    changed();
}

static int same_card(void)
{
    return FM_Cardio_ready() && FM_Cardio_mediaEpoch() == epoch;
}

static void start_warning(void)
{
    warning_ticks = 0;
    FM_Setup__edit()->boot_job = FM_SETUP_BOOT_WRITING;
    changed();
}

#if !FM_SD_AUTOSTART_RECOVERY_ONLY
static enum FM_SetupBoot mode_from_flash(void)
{
    int state;
    if (SdAutostart_settled(&SdAutostart_image, 1, &state)) return FM_SETUP_BOOT_AUTOMATIC;
    if (SdAutostart_settled(&SdAutostart_image, 0, &state)) return FM_SETUP_BOOT_MANUAL;
    return FM_SETUP_BOOT_UNKNOWN;
}

void FM_Setup_refreshBoot(void)
{
    if (!allowed() || timer.running || __atomic_load_n(&posted, __ATOMIC_ACQUIRE)) return;
    struct FM_SetupState *state = FM_Setup__edit();
    const enum FM_SetupBoot boot = mode_from_flash();
    if (state->boot != boot) {
        state->boot = boot;
        changed();
    }
}

static void refresh_in_setup(void)
{
    if (FM_CameraState_setupMode(FM_CameraState_mode())) FM_Setup_refreshBoot();
}
FM_ON(FM_CameraStateChanged, refresh_in_setup);

static void backup_done(int result)
{
    struct FM_SetupState *state = FM_Setup__edit();
    state->backup_done = FM_InternalBackup_status.blocks;
    state->backup = result ? FM_SETUP_BACKUP_FAILED : FM_SETUP_BACKUP_DONE;
    if (result || state->backup_done != state->backup_total) {
        finish(result ? result : -5, "The internal data backup did not finish.");
        return;
    }
    start_warning();
}

static void start_backup(void)
{
    struct FM_SetupState *state = FM_Setup__edit();
    int result = FM_InternalBackup_start_notify(backup_done);
    if (result == FM_BACKUP_BUSY && ++start_polls < MAX_START_POLLS) return;
    if (result) {
        finish(result, "Could not start the internal data backup.");
        return;
    }
    state->backup_done = 0;
    state->backup_total = FM_INTERNAL_STORAGE_BYTES / FM_BACKUP_BLOCK_BYTES;
    state->backup = FM_SETUP_BACKUP_RUNNING;
    state->boot_job = FM_SETUP_BOOT_BACKING_UP;
    changed();
}

static unsigned int word(const unsigned char *at)
{
    return at[0] | (unsigned int)at[1] << 8 | (unsigned int)at[2] << 16 | (unsigned int)at[3] << 24;
}

static int start_read(const char *name, unsigned int position, unsigned int bytes)
{
    /* Cardio lends full cache lines. At EOF the returned count still
     * distinguishes the exact file length from an overlong file. */
    unsigned int request = (bytes + DMA_LINE - 1u) & ~(DMA_LINE - 1u);
    return FM_Cardio_readAt(&card, "", name, (char *)buffer, (int)request, position);
}

static void checked_chunk(void)
{
    if (card.state == FM_CARDIO_BUSY) return;
    if (card.lost) card_retired = 1;
    if (!allowed() || !same_card() || card_retired) {
        finish(-5, "Could not verify the SD boot files.");
        return;
    }
    if (!read_pending) {
        if (file_length && offset == file_length) {
            start_backup();
            return;
        }
        unsigned int remaining = file_length - offset;
        int result = file_length
            ? start_read("FFBOOT.BIN", offset, remaining > CHUNK ? CHUNK : remaining + 1u)
            : start_read("FFAUTO.BIN", 0, 17);
        if (!result) {
            read_pending = 1;
            start_polls = 0;
        } else if (++start_polls == MAX_START_POLLS) {
            finish(-16, "The SD card did not become ready for the boot-file check.");
        }
        return;
    }
    read_pending = 0;
    if (card.state != FM_CARDIO_DONE) {
        finish(-5, "Could not read the SD boot files.");
        return;
    }
    if (!file_length) {
        if (card.length != 16 || word(buffer) != 0x53414d46u || word(buffer + 4) != 1u) {
            finish(-22, "This card is missing a valid FFAUTO.BIN.");
            return;
        }
        file_length = word(buffer + 8);
        file_crc = word(buffer + 12);
        if (file_length < 0x120u || file_length > 0x04000000u || file_length % 4u) {
            finish(-22, "The SD autostart marker has an invalid loader size.");
            return;
        }
    } else {
        unsigned int expected = file_length - offset;
        if (expected > CHUNK) expected = CHUNK;
        if ((unsigned int)card.length != expected) {
            finish(-22, "FFBOOT.BIN does not match the SD autostart marker.");
            return;
        }
        crc = x70_crc32_update(crc, buffer, expected);
        offset += expected;
        if (offset == file_length) {
            if (crc != file_crc) finish(-22, "FFBOOT.BIN does not match the SD autostart marker.");
        }
    }
}
#endif

static void write_boot(struct FM_SetupState *state)
{
    if (!allowed() || !same_card() || FM_Cardio_busy()) {
        finish(-16, "The camera or SD card is busy. Try again.");
        return;
    }
#if FM_SD_AUTOSTART_RECOVERY_ONLY
    int result = SdAutostart_restoreStock(&SdAutostart_image, SdAutostart_stockSector);
    state->boot = result ? FM_SETUP_BOOT_UNKNOWN : FM_SETUP_BOOT_MANUAL;
    finish(result, "The stock boot sector could not be restored.");
#else
    int before, after;
    int result = SdAutostart_apply(&SdAutostart_image, (int)wanted, &before, &after);
    state->boot = after == SdAutostart_State_PATCHED ? FM_SETUP_BOOT_AUTOMATIC :
        after == SdAutostart_State_STOCK || after == SdAutostart_State_UNINSTALLED ||
        after == SdAutostart_State_LEGACY_UNINSTALLED ?
        FM_SETUP_BOOT_MANUAL : FM_SETUP_BOOT_UNKNOWN;
    finish(result, "The boot setting could not be verified.");
#endif
}

static void poll_ui(void)
{
    struct FM_SetupState *state = FM_Setup__edit();
#if !FM_SD_AUTOSTART_RECOVERY_ONLY
    if (state->boot_job == FM_SETUP_BOOT_CHECKING) {
        checked_chunk();
    } else if (state->boot_job == FM_SETUP_BOOT_BACKING_UP) {
        if (state->backup_done != FM_InternalBackup_status.blocks) {
            state->backup_done = FM_InternalBackup_status.blocks;
            changed();
        }
    }
#endif
    if (state->boot_job == FM_SETUP_BOOT_WRITING && ++warning_ticks == WARN_TICKS)
        write_boot(state);
    __atomic_store_n(&posted, 0u, __ATOMIC_RELEASE);
    x70_callback_returned();
}

static void poll(void)
{
    if (__atomic_exchange_n(&posted, 1u, __ATOMIC_ACQ_REL)) return;
    x70_callback_issued();
    if (x70_menu_post(poll_ui)) {
        __atomic_store_n(&posted, 0u, __ATOMIC_RELEASE);
        x70_callback_returned();
    }
}
XPP_STOCK_CALLBACK(poll);

#if !FM_SD_AUTOSTART_RECOVERY_ONLY
int FM_Setup_setBoot(enum FM_SetupBoot boot)
{
    struct FM_SetupState *state = FM_Setup__edit();
    if (boot != FM_SETUP_BOOT_MANUAL && boot != FM_SETUP_BOOT_AUTOMATIC) return -22;
    if (!allowed() || timer.running || __atomic_load_n(&posted, __ATOMIC_ACQUIRE)) return -16;
    if (!FM_Cardio_supports(FM_CARDIO_SENSED_PRESENCE) || !FM_Cardio_ready() || card_retired) {
        finish(-5, "Insert the SD boot card or restart the camera.");
        return -5;
    }
    epoch = FM_Cardio_mediaEpoch();
    wanted = boot == FM_SETUP_BOOT_AUTOMATIC;
    state->boot = mode_from_flash();
    if (boot == state->boot) {
        finish(0, 0);
        return 0;
    }
    if (state->boot == FM_SETUP_BOOT_UNKNOWN) {
        finish(-5, "The current boot setting could not be read.");
        return -5;
    }
    if (x70_timer_start(&timer, X70_TIMER_PERIODIC, POLL_MS, poll)) {
        finish(-16, "Could not start the boot setup job.");
        return -16;
    }
    if (!wanted) {
        start_warning();
        return 0;
    }
    file_length = offset = crc = start_polls = 0;
    read_pending = 0;
    state->boot_job = FM_SETUP_BOOT_CHECKING;
    changed();
    return 0;
}

static int select_boot(const struct x70_menu_item *item, int event)
{
    if (event == 0x10)
        (void)FM_Setup_setBoot(item->context ? FM_SETUP_BOOT_AUTOMATIC : FM_SETUP_BOOT_MANUAL);
    return 0;
}

#else
static int select_restore(const struct x70_menu_item *item, int event)
{
    (void)item;
    if (event != 0x10 || !allowed() || timer.running ||
        __atomic_load_n(&posted, __ATOMIC_ACQUIRE)) return 0;
    if (!FM_Cardio_supports(FM_CARDIO_SENSED_PRESENCE) || !FM_Cardio_ready()) {
        finish(-5, "Keep the recovery card inserted.");
        return 0;
    }
    epoch = FM_Cardio_mediaEpoch();
    if (x70_timer_start(&timer, X70_TIMER_PERIODIC, POLL_MS, poll)) {
        finish(-16, "Could not start the stock boot restore.");
        return 0;
    }
    start_warning();
    return 0;
}
#endif

#if FM_SD_AUTOSTART_RECOVERY_ONLY
static const char boot_prompt[] = "KEEP RECOVERY CARD INSERTED";
#else
static const char boot_prompt[] = "SELECT BOOT MODE";
#endif

static const char *status_text(const struct x70_menu_item *item)
{
    const struct FM_SetupState *state = FM_Setup_state();
    static char progress[] = "BACKING UP 00%";
    (void)item;
    switch (state->boot_job) {
    case FM_SETUP_BOOT_CHECKING: return "CHECKING SD BOOT FILES";
    case FM_SETUP_BOOT_BACKING_UP: {
        unsigned int percent = state->backup_total ? state->backup_done * 100u / state->backup_total : 0;
        if (percent >= 100u) return "BACKING UP 100%";
        progress[11] = '0' + percent / 10u;
        progress[12] = '0' + percent % 10u;
        return progress;
    }
    case FM_SETUP_BOOT_WRITING: return "DO NOT TURN OFF THE CAMERA";
    case FM_SETUP_BOOT_FAILED: return state->boot_error.text;
    default:
#if FM_SD_AUTOSTART_RECOVERY_ONLY
        return state->boot == FM_SETUP_BOOT_MANUAL ? "STOCK BOOT RESTORED" : boot_prompt;
#else
        return state->boot == FM_SETUP_BOOT_AUTOMATIC ? "CURRENT: AUTOMATIC" :
            state->boot == FM_SETUP_BOOT_MANUAL ? "CURRENT: MANUAL" : boot_prompt;
#endif
    }
}

extern const struct x70_menu_item fujimod_page_item;
#if FM_SD_AUTOSTART_RECOVERY_ONLY
static const struct x70_menu_page boot_page = {.title = "BOOT RECOVERY"};
X70_MENU_ITEM(xpp_autostart_menu, PAGE) = {
    .parent_item = &fujimod_page_item, .key = 201, .label = "BOOT RECOVERY", .page = &boot_page,
};
X70_MENU_ITEM(xpp_autostart_restore, COMMAND) = {
    .parent_item = &xpp_autostart_menu, .key = 1, .label = "RESTORE STOCK BOOT", .activate = select_restore,
};
#else
static const struct x70_menu_page boot_page = {.title = "BOOT SETUP"};
X70_MENU_ITEM(xpp_autostart_menu, PAGE) = {
    .parent_item = &fujimod_page_item, .key = 201, .label = "BOOT SETUP", .page = &boot_page,
};
X70_MENU_ITEM(xpp_autostart_manual, COMMAND) = {
    .parent_item = &xpp_autostart_menu, .key = 1, .label = "MANUAL", .activate = select_boot,
};
X70_MENU_ITEM(xpp_autostart_automatic, COMMAND) = {
    .parent_item = &xpp_autostart_menu, .key = 2, .label = "AUTOMATIC", .activate = select_boot, .context = 1,
};
#endif
X70_MENU_ITEM(xpp_autostart_status, INFO) = {
    .parent_item = &xpp_autostart_menu, .key = 3, .label = boot_prompt,
    .label_text = status_text, .heading = 1,
};
