/* Keep the selected focal length across power cycles.
 *
 * Stock saves the teleconverter step in the profile tail (0x1638..0x170b of
 * each profile image), which ui_backup_load_three_images resets from its
 * defaults at every boot. The choice is therefore also saved here, in the
 * teleconverter section of FUJIMOD/SETTINGS.JSN, only when it changes, and
 * applied through the stock setting once the file is read.
 *
 * Every read is a load from the inserted card: at boot and after lib/settings
 * reloads the document for another card. A user choice made while no card's
 * document is decoded, or one whose save the removed card never received
 * (-19), wins over the new card's value and is saved to it. A missing section
 * keeps the camera's current focal length. An invalid section is kept byte
 * for byte (reformatted with the rest of the document) until the user
 * chooses; another card never receives it. */
#include "fm_crop_enlargement.h"
#include "fm_event.h"
#include "fm_features.h"
#include "fm_json.h"
#include "fm_settings_teleconverter.h"
#include "fm_stock_focal_length.h"
#include "fm_tasks.h"
#include "fm_work.h"
#include "x70_json.h"
#include "x70_settings.h"
#include <string.h>

#if FM_STOCK_FOCAL_LENGTH_FORGOTTEN
#define UNKNOWN_CAPACITY 512

/* The remembered step: read from the card or chosen since. */
X70_SHARED volatile int focal_length_choice;
/* 0 until the saved choice has been read and applied; changes stock makes
 * before then (boot defaults) are not the user's. */
X70_SHARED volatile int focal_length_loaded;
X70_SHARED volatile int focal_length_restore_status;
X70_SHARED volatile int focal_length_pending;
/* A user choice made before the file was read: 1 + step, or 0. */
X70_SHARED volatile int focal_length_early;
/* 1 while the card holds an invalid section that is kept as read. */
X70_SHARED volatile int focal_length_unknown;
/* lib/settings error count when this card's section failed to decode; the
 * reset decode of "{}" that follows it on a reload keeps that section. */
static int failed_errors = -1;
static int restoring;
static char focal_length_buffer[128];
X70_SHARED volatile int FM_teleconverter_remember;
X70_SHARED volatile int FM_teleconverter_upscale;

static bool remembers(void) { return !FM_FEATURE_HIDDEN() && FM_teleconverter_remember; }
static bool upscales(void) { return FM_FEATURE_HIDDEN() || FM_teleconverter_upscale; }
static char unknown_text[UNKNOWN_CAPACITY];
static int unknown_length;
extern struct x70_settings_file focal_length_settings;

static void remember(int step)
{
    focal_length_choice = step;
    focal_length_unknown = 0;
    FM_NativeSettingsRequestSave(&focal_length_settings,0);
}

/* No card's document is decoded into this owner (lib/settings). */
static int unloaded(void)
{
    return !focal_length_loaded || !x70_settings_loaded(&focal_length_settings);
}

/* The user chose a step through one of stock's own controls. */
static void chosen(int step)
{
    if (restoring) return;
    if (unloaded()) {
        focal_length_early = 1 + step;
        return;
    }
    /* An invalid section stays as read until the user chooses. */
    focal_length_pending = 0;
    if (focal_length_unknown || step != focal_length_choice) remember(step);
}

/* An early user choice replaces the read one and is saved. */
static void adopt_early(void)
{
    int early = focal_length_early;
    if (!early) return;
    focal_length_early = 0;
    focal_length_pending = 1;
    focal_length_loaded = 1;
    remember(early - 1);
}

/* UI task: save the read choice in the profile only. Stock mode entry and
 * reconciliation apply it when the teleconverter is available. */
static void store_saved(void)
{
    if (!remembers()) return;
    /* Before a decode has queued a restore, keep the early marker for that
     * decode. A reconciliation can run inside the selection itself. */
    if (!focal_length_pending && focal_length_early) return;
    adopt_early();
    if (!focal_length_pending && (!focal_length_loaded || focal_length_unknown)) return;
    int step = focal_length_choice;
    if (step < 0 || step > 2) return;
    focal_length_pending = 0;
    restoring = 1;
    if (FM_StockFocalLength_saved() != step) {
        enum FM_SettingSyncResult result = FM_StockSettingsRestoreFocalLength(step);
        if (result != FM_SETTING_SYNC_COMMITTED) {
            focal_length_pending = 1;
            focal_length_restore_status = result == FM_SETTING_SYNC_BUSY ? -16 : -5;
        }
    }
    restoring = 0;
    focal_length_loaded = 1;
}

/* UI task. A load can finish before boot reaches idle REC. Preserve the
 * profile choice then, and apply it when shooting becomes ready. */
static void apply_saved(void *context)
{
    int step;
    (void)context;
    if (!remembers() || focal_length_unknown ||
        (!focal_length_pending && !focal_length_loaded)) return;
    adopt_early();
    step = focal_length_choice;
    if (step < 0 || step > 2) return;
    if (!FM_StockFocalLength_shootingIdle() ||
        !FM_StockFocalLength_allows((unsigned int)step) ||
        (FM_StockFocalLength_saved() == step && FM_StockFocalLength_applied() == step)) {
        store_saved();
        if (!focal_length_pending) focal_length_restore_status = 2;
        return;
    }
    focal_length_pending = 0;
    restoring = 1;
    const enum FM_SettingSyncResult result = FM_StockFocalLength_apply((unsigned int)step);
    restoring = 0;
    if (result != FM_SETTING_SYNC_COMMITTED) {
        focal_length_pending = 1;
        focal_length_restore_status = result == FM_SETTING_SYNC_BUSY ? -16 : -5;
        return;
    }
    focal_length_loaded = 1;
    focal_length_restore_status = 1;
}

/* Timer task, once main is loaded: hand the restore to the UI task. A full
 * UI queue leaves the choice pending for the next reconciliation. */
static void post_apply_run(void)
{
    if (!FM_Tasks_onUi(apply_saved, 0)) focal_length_restore_status = -16;
}
FM_WORK_DEFINE(post_apply_work, post_apply_run, FM_PHASE_MAIN);

static void post_apply(void)
{
    if (FM_Work_schedule(&post_apply_work) < 0) focal_length_restore_status = -16;
}

static void camera_mode_changed(void)
{
    if ((focal_length_pending || focal_length_loaded) && remembers())
        post_apply();
}

/* Settings timer, for every card load. */
static int focal_length_decode(const char *text, int length)
{
    settings_teleconverter_t next;
    int step, valid, empty = length == 2 && text[0] == '{' && text[1] == '}';
    /* lib/settings resets a section it rejected on a reload by decoding {}
     * right after the failure; that card's invalid bytes stay. */
    if (empty && focal_length_unknown && focal_length_settings.registered == 2 &&
        focal_length_settings.io.errors == failed_errors + 1) {
        failed_errors = -1;
        return 1;
    }
    failed_errors = -1;
    focal_length_unknown = 0;
    focal_length_pending = 0;
    valid = !json_parse_settings_teleconverter_with_len(text, length, &next);
    step = valid ? (int)next.focal_length - (int)SETTINGS_TELECONVERTER_FOCAL_LENGTH_28_MM : -1;
    if (step < 0 || step > 2) valid = 0;
    if (valid) {
        FM_teleconverter_remember = next.remember_zoom;
        FM_teleconverter_upscale = next.upscale_jpeg;
        if (!FM_teleconverter_remember) {
            focal_length_early = 0;
            focal_length_choice = FM_StockFocalLength_saved();
            focal_length_loaded = 1;
            return 1;
        }
    }
    if (focal_length_early) {
        int early = focal_length_early;
        focal_length_early = 0;
        focal_length_loaded = 1;
        remember(early - 1);
        /* Stock may have restored defaults since the selection. Apply the
         * remembered choice as well as saving it. The explicit choice also
         * replaces invalid bytes, so lib/settings must not reset it to {}. */
        focal_length_pending = 1;
        post_apply();
        return 1;
    }
    if (!valid) {
        if (length > 0 && length < UNKNOWN_CAPACITY) {
            memcpy(unknown_text, text, (unsigned int)length);
            unknown_text[length] = 0;
            unknown_length = length;
            focal_length_unknown = 1;
            failed_errors = focal_length_settings.io.errors;
        }
        focal_length_choice = -1;
        focal_length_loaded = 1;
        return -22;
    }
    if (empty) {
        /* No section on this card: keep the camera's focal length. */
        step = FM_StockFocalLength_saved();
        focal_length_choice = step >= 0 && step <= 2 ? step : 0;
        focal_length_loaded = 1;
        return 1;
    }
    focal_length_choice = step;
    focal_length_pending = 1;
    post_apply();
    return 1;
}

static int focal_length_encode(struct x70_json_writer *writer)
{
    settings_teleconverter_t current;
    int step = focal_length_choice;
    if (focal_length_unknown) {
        x70_json_raw(writer, unknown_text, unknown_length);
        return 0;
    }
    if (step < 0 || step > 2) step = FM_StockFocalLength_saved();
    if (step < 0 || step > 2) step = 0;
    if (!FM_teleconverter_remember) step = 0;
    current.remember_zoom = FM_teleconverter_remember;
    current.upscale_jpeg = FM_teleconverter_upscale;
    current.focal_length = (settings_teleconverter_focal_length_t)
        (SETTINGS_TELECONVERTER_FOCAL_LENGTH_28_MM + step);
    return json_emit_settings_teleconverter(&current, 0, writer);
}

FM_NATIVE_SETTINGS_SECTION(focal_length_settings, WHEN_READY, "teleconverter",
                           focal_length_decode, focal_length_encode,
                           focal_length_buffer, sizeof focal_length_buffer, 0);

static const struct FM_StockFocalLengthKeeper keeper = {remembers, chosen, store_saved, camera_mode_changed};
static void keep(void)
{
    FM_StockFocalLength_setKeeper(&keeper);
    FM_PictureShape_setCropEnlarged(upscales);
}
FM_ON(FM_BootSettings, keep);

#endif
