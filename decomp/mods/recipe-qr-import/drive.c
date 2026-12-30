#include "fm_action.h"
#include "fm_camera_state.h"
#include "fm_work.h"
#include "fm_qr_action.h"
#include "capture.h"
#include "fujimod_actions.h"
#include "live_view.h"
#include "x70_drive_modes.h"
#include "x70_menu.h"
#include "x70_lifetime.h"
#include "x70_stock_actions.h"
#include "x70mod.h"
#include "fm_projection_keys.h"

extern void x70_settings_apply_stock(unsigned int setting, unsigned int key);
extern struct x70_menu_node ui_shooting_menu_node;
extern int ui_record_parameter_has_pending_change(int setting);
extern void ui_input_swap_state(int index);
extern int ui_apply_record_params_after_avout(void);

#define ADVANCED_SETTING 0x275
#define ADVANCED_MULTIPLE_EXPOSURE 1
#define DRIVE_LAST_STOCK_KEY 13

enum scan_request { NORMAL, ENTERING, ONE_SHOT, RETURNING };
static X70_SHARED enum scan_request request;
static X70_SHARED int selected;
static X70_SHARED int detection = FM_QR_CONTINUOUS;
static X70_SHARED struct x70_drive_mode scanner_mode;
static const char *const labels[] = { "ON" };
static const char *const names[] = { "qr-code-scanner" };

static unsigned int count(const struct x70_menu_item *item)
{
    (void)item;
    return 1;
}

static const char *label(const struct x70_menu_item *item, unsigned int index)
{
    (void)item;
    return index ? "" : labels[0];
}

static int current(const struct x70_menu_item *item)
{
    (void)item;
    return READ(selected) != 0;
}

static void enter_record_mode(void)
{
    if (READ(selected))
        FM_RecipeQr_liveViewEnable(1);
    x70_callback_returned();
}

static void activate(void)
{
    if (READ(selected))
        return;
    /* ADV.'s stock apply sets both the drive profile and the new mode.
     * Let the native DRIVE close dispatch the associated record transition. */
    x70_settings_apply_stock(ADVANCED_SETTING, ADVANCED_MULTIPLE_EXPOSURE);
    WRITE(selected, 1);
    x70_callback_issued();
    if (x70_menu_post(enter_record_mode)) {
        WRITE(selected, 0);
        WRITE(request, NORMAL);
        x70_callback_returned();
    }
}

static void apply(const struct x70_menu_item *item, unsigned int index)
{
    (void)item;
    (void)index;
    activate();
}

static int visible(const struct x70_menu_item *item)
{
    (void)item;
    return x70_drive_active();
}

static const struct x70_menu_choices choices = {count, label, current, apply, 0};

X70_MENU_ITEM(recipe_qr_scan_item, VALUE) = {
    .parent = &ui_shooting_menu_node,
    .key = 0x1b4,
    .after = FM_PROJECTION_AFTER_film_simulation_bkt,
    .visible = visible,
    .label = "QR CODE SCANNER",
    .short_label = "QR CODE SCANNER",
    .dynamic_choices = &choices,
    .choice_capacity = 1,
    .option_names = names,
};

static const char *const detection_labels[] = {
    "FOCUS LOCK", "FULL PRESS", "CONTINUOUS",
};
static const char *const detection_names[] = {
    "focus_lock", "full_press", "continuous",
};

enum FM_RecipeQrDetection FM_RecipeQr_detectWhen(void)
{
    return READ(request) == NORMAL ? READ(detection) : FM_QR_FULL_PRESS;
}

static unsigned int detection_count(const struct x70_menu_item *item)
{
    (void)item;
    return sizeof detection_labels / sizeof detection_labels[0];
}

static const char *detection_label(const struct x70_menu_item *item, unsigned int index)
{
    return index < detection_count(item) ? detection_labels[index] : "";
}

static int detection_current(const struct x70_menu_item *item)
{
    (void)item;
    return READ(detection);
}

static void detection_apply(const struct x70_menu_item *item, unsigned int index)
{
    if (index < detection_count(item))
        WRITE(detection, (int)index);
}

static int detection_visible(const struct x70_menu_item *item)
{
    (void)item;
    return READ(selected) && READ(request) == NORMAL;
}

static const struct x70_menu_choices detection_choices = {
    detection_count, detection_label, detection_current, detection_apply, 0,
};

X70_MENU_ITEM(recipe_qr_detect_when_item, VALUE) = {
    .parent = &ui_shooting_menu_node,
    .key = 0x1b5,
    .after = FM_PROJECTION_AFTER_film_simulation_bkt,
    .visible = detection_visible,
    .label = "DETECT WHEN",
    .dynamic_choices = &detection_choices,
    .choice_capacity = 3,
    .option_names = detection_names,
};

static void tile_value(unsigned int index, struct x70_menu_qtile_value *value)
{
    (void)index;
    value->primary = value->secondary = 0;
}

static int is_selected(void)
{
    return READ(selected) != 0;
}

static void stock_selected(void)
{
    /* Applying our own ADV. backing setting notifies every virtual owner
     * before activate() claims the scanner. Only release a mode we own. */
    if (!READ(selected)) return;
    int stopped = READ(request) == RETURNING;
    WRITE(request, NORMAL);
    WRITE(selected, 0);
    if (!stopped) FM_RecipeQr_liveViewEnable(0);
}

static void request_stock(const struct fujimod_action *action, unsigned int key)
{
    stock_selected();
    x70_stock_action_native_ops.apply(action, key);
}

/* Use the same action as the Focal DRIVE picker. It resolves the native
 * profile, releases other virtual owners and drains Software ND if needed.
 * The menu and the held-image key both finish asynchronously. Only commit
 * from the UI task after stock has returned to a free shooting display. */
enum { STILL_IMAGE = 0, RECORD_REQUEST_GATE = 0x56, RETRY_MS = 50, MAX_ATTEMPTS = 100 };
static X70_SHARED unsigned attempts;
static void post_drive(void);
FM_WORK_DEFINE(drive_work, post_drive, FM_PHASE_OVERLAYS);

static void retry_drive(void)
{
    if (++attempts < MAX_ATTEMPTS && FM_Work_scheduleAfter(&drive_work, RETRY_MS) >= 0)
        return;
    /* Never start a delayed scan after the owner has left SET-UP. A
     * completed shot stays disarmed until REC can accept STILL IMAGE. */
    if (READ(request) == ENTERING) WRITE(request, NORMAL);
    attempts = MAX_ATTEMPTS;
}

static void resume_return(void)
{
    if (READ(request) == RETURNING && READ(attempts) == MAX_ATTEMPTS &&
        FM_CameraState_recIdle()) {
        WRITE(attempts, 0);
        (void)FM_Work_schedule(&drive_work);
    }
}
FM_ON(FM_CameraStateChanged, resume_return);

static void change_drive(void)
{
    enum scan_request pending = READ(request);
    if (pending != ENTERING && pending != RETURNING) goto done;
    if (!FM_CameraState_recIdle() || !x70_menu_rec_without_active_menu() ||
        (x70_menu_presenter_open && x70_menu_presenter_open()) ||
        FM_RecipeQr_captureHeld() || ui_record_parameter_has_pending_change(RECORD_REQUEST_GATE)) {
        retry_drive();
        goto done;
    }

    FM_ActionId drive = FM_Action_find("focalized_drive_mode");
    if (pending == ENTERING) {
        unsigned key = x70_drive_virtual_key(&scanner_mode);
        WRITE(request, ONE_SHOT);
        if (READ(selected)) goto done;
        if (!key || FM_Action_apply(drive, (key << 16) | scanner_mode.first_key) != FM_Result_DONE) {
            WRITE(request, NORMAL);
            goto done;
        }
        /* An asynchronous Software ND handoff publishes its own settings. */
        if (!READ(selected)) goto done;
    } else {
        if (FM_Action_apply(drive, STILL_IMAGE) != FM_Result_DONE) {
            retry_drive();
            goto done;
        }
        /* The picker activates and snapshots a plain mode itself. For
         * stock STILL IMAGE, commit its profile before publishing REC. */
        ui_input_swap_state(0);
    }
    (void)ui_apply_record_params_after_avout();
done:
    x70_callback_returned();
}

static void post_drive(void)
{
    x70_callback_issued();
    if (x70_menu_post(change_drive)) {
        x70_callback_returned();
        retry_drive();
    }
}

static void scan_once(void)
{
    if (READ(request) != NORMAL || !x70_drive_virtual_key(&scanner_mode) ||
        FM_Action_find("focalized_drive_mode") == FM_ACTION_NONE) return;
    if (x70_menu_close()) return;
    attempts = 0;
    WRITE(request, ENTERING);
    if (FM_Work_schedule(&drive_work) < 0) WRITE(request, NORMAL);
}

FM_ON(FM_QrActionScanRequested, scan_once);

int FM_RecipeQr_finishOnce(void)
{
    if (READ(request) != ONE_SHOT) return 0;
    attempts = 0;
    WRITE(request, RETURNING);
    FM_RecipeQr_liveViewEnable(0);
    retry_drive();
    return 1;
}

static void initialize(void)
{
    scanner_mode = (struct x70_drive_mode){
        .icon = x70_menu_artwork_icon(&recipe_qr_scan_item, -1, X70_MENU_ICON),
        .label = "QR CODE SCANNER",
        .after = DRIVE_LAST_STOCK_KEY,
        .setting = x70_menu_item_setting(&recipe_qr_scan_item),
        .first_key = 1,
        .count = 1,
        .plain = 1,
        .labels = labels,
        .value_names = names,
        .tile_value = tile_value,
        .selected = is_selected,
        .stock_selected = stock_selected,
        .request_stock = request_stock,
        .activate = activate,
    };
    (void)x70_drive_mode_register(&scanner_mode);
}
FM_ON(FM_BootScreenOn, initialize);
