#include "fm_work.h"
#include "review.h"
#include "review_keys.h"
#include "fm_qr_action.h"
#include "settings_qr.h"
#include "x70_vectors.h"
#include "capture.h"
#include "live_view.h"
#include "../recipes/recipes.h"
#include "fm_recipe_names.h"
#include "fm_camera_state.h"
#include "../focalized-ui/assets.h"
#include "../focalized-ui/overlay.h"
#include "../focalized-ui/session.h"
#include "Confirmation.h"
#include "focal_components.h"
#include "focal_ui.h"
#include "fm_focal_host.h"
#include "x70_resources.h"
#include "fm_event.h"
#include "x70_menu.h"
#include "x70_screen_overlay.h"
#include "x70mod.h"
#include "x70_lifetime.h"
#include <string.h>


static X70_SHARED char document[RECIPES_TEXT_SIZE];
static X70_SHARED struct recipe recipe;
static X70_SHARED int document_length;
X70_SHARED volatile unsigned int FM_RecipeQr_reviewOpen;
static X70_SHARED volatile unsigned int posted;
static X70_SHARED volatile unsigned int enabled;
static X70_SHARED int held_review;

enum action_state { NO_ACTION, CONFIRM_ACTION, RUNNING_ACTION, ACTION_DONE, ACTION_FAILED };
static X70_SHARED enum action_state action_state;
static X70_SHARED struct FM_QrAction action;
static X70_SHARED unsigned int action_dismissed;
static X70_SHARED unsigned int action_result;
static unsigned int review_serial;
static const char *error;
static int registered;
static X70_SHARED char settings_id[65];
static X70_SHARED unsigned int absent_frames;

/* Sampled from the X70's stock SETTINGS LOCK alert. */
static const Clay_Color settings_alert = {225, 190, 0, 255};
static const Clay_Color alert_ink = {16, 16, 16, 255};

enum settings_review { SETTINGS_NONE, SETTINGS_CONFIRM, SETTINGS_HELD, SETTINGS_NOTICE };
static enum settings_review settings_review;

enum review_action { CANCEL, DISCARD, SAVE_IMAGE, IMPORT_RECIPE };

static int shown(void)
{
    return READ(FM_RecipeQr_reviewOpen) != 0;
}

static void clear_action(void)
{
    if (action_state == CONFIRM_ACTION) FM_QrAction_answer(&action, 0, 1, 0);
    action_state = NO_ACTION;
    memset(&action, 0, sizeof action);
}

static void close_review(void)
{
    clear_action();
    settings_review = SETTINGS_NONE;
    WRITE(FM_RecipeQr_reviewOpen, 0);
    if (!held_review || !FM_RecipeQr_finishOnce())
        FM_RecipeQr_resumeAfterReview();
    FM_FocalHost_changed();
    x70_menu_redraw();
}

static void activate(enum review_action action)
{
    if (action == IMPORT_RECIPE && FM_Recipes_importDocument(document, document_length) < 0)
        error = "IMPORT FAILED";
    else if (held_review && FM_RecipeQr_finishCapture(action == SAVE_IMAGE) < 0)
        error = "IMAGE ACTION FAILED";
    else {
        close_review();
        return;
    }
    FM_FocalHost_changed();
}

static void finish_settings_notice(void)
{
    if (held_review && FM_RecipeQr_captureHeld()) {
        settings_review = SETTINGS_NONE;
        document_length = 0;
        ++review_serial;
        FM_FocalHost_changed();
    } else {
        close_review();
    }
}

static void settings_notice_close(void)
{
    if (shown() && settings_review == SETTINGS_NOTICE)
        finish_settings_notice();
    x70_callback_returned();
}

static void post_notice_close(void)
{
    x70_callback_issued();
    if (x70_screen_overlay_post(settings_notice_close))
        x70_callback_returned();
}
FM_WORK_DEFINE(notice_work, post_notice_close, FM_PHASE_OVERLAYS);

static void show_settings_notice(void)
{
    settings_review = SETTINGS_NOTICE;
    ++review_serial;
    FM_FocalHost_changed();
    (void)FM_Work_scheduleAfter(&notice_work, 1200);
}

/* Storage completion arrives off the UI task. Keep the confirmation
 * modal until its owner has a result, even if the shutter is pressed. */
static void show_result(void)
{
    if (shown() && action_state == RUNNING_ACTION) {
        action_state = READ(action_result) ? ACTION_DONE : ACTION_FAILED;
        ++review_serial;
        FM_FocalHost_changed();
    }
    x70_callback_returned();
}

static void post_result(void);
FM_WORK_DEFINE(result_work, post_result, FM_PHASE_OVERLAYS);
static void post_result(void)
{
    x70_callback_issued();
    if (x70_screen_overlay_post(show_result)) {
        x70_callback_returned();
        (void)FM_Work_scheduleAfter(&result_work, 100);
    }
}

static void action_completed(int success)
{
    WRITE(action_result, success != 0);
    (void)FM_Work_schedule(&result_work);
}

static void answer(void *context, int accepted, int dismissed)
{
    (void)context;
    if (!shown()) return;
    if (action_state != NO_ACTION) {
        if (action_state == RUNNING_ACTION) return;
        if (action_state == CONFIRM_ACTION && accepted && !dismissed) {
            action_state = RUNNING_ACTION;
            ++review_serial;
            FM_FocalHost_changed();
            FM_QrAction_answer(&action, accepted, dismissed, action_completed);
        } else {
            /* An invitation can contain credentials. Never offer to save
             * its held still as a photograph. */
            action_dismissed = 1;
            activate(held_review ? DISCARD : CANCEL);
        }
        return;
    }
    if (settings_review == SETTINGS_NOTICE) {
        finish_settings_notice();
        return;
    }
    if (settings_review == SETTINGS_CONFIRM) {
        if (dismissed) {
            if (!held_review) close_review();
            else {
                settings_review = SETTINGS_HELD;
                ++review_serial;
                FM_FocalHost_changed();
            }
            return;
        }
        if (FM_SettingsQr_apply(!accepted) < 0) {
            error = "SETTINGS CHANGED. SCAN AGAIN.";
            FM_FocalHost_changed();
        } else if (held_review) {
            activate(DISCARD);
        } else {
            show_settings_notice();
        }
        return;
    }
    if (dismissed && held_review) return;
    if (accepted) activate(document_length > 0 && settings_review == SETTINGS_NONE ?
                           IMPORT_RECIPE : SAVE_IMAGE);
    else activate(held_review ? DISCARD : CANCEL);
}

static void alternate_action(void *context)
{
    (void)context;
    if (!shown()) return;
    if (settings_review == SETTINGS_HELD) {
        settings_review = SETTINGS_CONFIRM;
        ++review_serial;
        FM_FocalHost_changed();
    } else {
        activate(SAVE_IMAGE);
    }
}

static const struct Focal_ConfirmationDelegate delegate = {
    .answered = answer, .alternate = alternate_action,
};

static size_t append(char *out, size_t used, size_t capacity, const char *text)
{
    while (*text && used + 1 < capacity) out[used++] = *text++;
    out[used] = 0;
    return used;
}

static void review_title(struct Focal_Text *title, const char *heading,
                         const char *name)
{
    const struct Focal_Theme *theme = Focal_theme();
    float width = Focal_screenSize().width - 2 * theme->confirmation_margin_horizontal;
    unsigned int left = theme->confirmation_title_left;
    unsigned int right = theme->popup_label_right;
    if (theme->title_alignment == FOCAL_TITLE_ALIGN_CENTER)
        left = right = left > right ? left : right;
    width -= left + right;

    Clay_TextElementConfig text = {
        .fontSize = theme->text_size, .letterSpacing = theme->confirmation_title_tracking,
    };
    char *out = title->utf8;
    size_t capacity = sizeof title->utf8;
    size_t prefix = append(out, 0, capacity, heading);
    size_t end = append(out, prefix, capacity - sizeof "...”" + 1, name);
    while (((unsigned char)name[end - prefix] & 0xc0) == 0x80) --end;
    const char *suffix = "”";
    for (;;) {
        size_t length = append(out, end, capacity, suffix);
        Clay_StringSlice label = {.chars = out, .baseChars = out, .length = length};
        if (Focal_measureText(label, &text).width <= width || end == prefix)
            return;
        do {
            --end;
        } while (end > prefix && ((unsigned char)out[end] & 0xc0) == 0x80);
        suffix = "...”";
    }
}

/* Use playback abbreviations with the recipe editor's value format. */
static const char *const recipe_labels[RECIPE_KEYS] = {
    [RECIPE_FILM] = "FILM", [RECIPE_DR] = "DR", [RECIPE_ISO] = "ISO",
    [RECIPE_WB] = "WB", [RECIPE_RED] = "SHIFT R", [RECIPE_BLUE] = "SHIFT B", [RECIPE_COLOR] = "COL",
    [RECIPE_SHARPNESS] = "SH", [RECIPE_HIGHLIGHT] = "H-Tn",
    [RECIPE_SHADOW] = "S-Tn", [RECIPE_NR] = "NR",
    [RECIPE_AUTO1_BASE] = "A1 MIN", [RECIPE_AUTO1_MAX] = "A1 MAX",
    [RECIPE_AUTO1_SHUTTER] = "A1 S.S.",
    [RECIPE_AUTO2_BASE] = "A2 MIN", [RECIPE_AUTO2_MAX] = "A2 MAX",
    [RECIPE_AUTO2_SHUTTER] = "A2 S.S.",
    [RECIPE_AUTO3_BASE] = "A3 MIN", [RECIPE_AUTO3_MAX] = "A3 MAX",
    [RECIPE_AUTO3_SHUTTER] = "A3 S.S.",
};

/* Keep the stock tile geometry and use white glyphs on the gray key plate. */
static const struct x70_vector_paints playback_paints = {
    .black = {255, 255, 255, 255}, .white = {255, 255, 255, 255},
    .red = {255, 255, 255, 255},
};

static const unsigned int playback_labels[RECIPE_KEYS] = {
    [RECIPE_DR] = X70_VECTOR_ID(0x19c), [RECIPE_WB] = X70_VECTOR_ID(0x19d),
    [RECIPE_FILM] = X70_VECTOR_ID(0x19e), [RECIPE_HIGHLIGHT] = X70_VECTOR_ID(0x19f),
    [RECIPE_SHADOW] = X70_VECTOR_ID(0x1a0), [RECIPE_COLOR] = X70_VECTOR_ID(0x1a1),
    [RECIPE_SHARPNESS] = X70_VECTOR_ID(0x1a2), [RECIPE_NR] = X70_VECTOR_ID(0x1a3),
};

struct recipe_chip {
    const char *label;
    unsigned char field;
};

static unsigned int recipe_chips(struct recipe_chip chips[])
{
    unsigned int count = 0, row = 0;
    for (; row < RECIPES_VALUE_ROWS && recipes_fields[row].key < RECIPE_AUTO1_BASE; ++row) {
        unsigned int key = recipes_fields[row].key;
        chips[count++] = (struct recipe_chip){recipe_labels[key], row};
    }
    for (unsigned int id = 0; id < FM_CUSTOM_SETTINGS; ++id) {
        if (!FM_CustomSetting_controlled(id)) continue;
        const struct FM_CustomSetting *owner = FM_CustomSetting_owner(id);
        const struct fm_custom_setting_format *format = &fm_custom_setting_formats[id];
        for (unsigned int i = 0; i < format->count; ++i) {
            const struct FM_CustomValue *value = &owner->values[i];
            chips[count++] = (struct recipe_chip){value->short_label ? value->short_label : value->label,
                                                  RECIPES_VALUE_ROWS + format->first + i};
        }
    }
    for (; row < RECIPES_VALUE_ROWS; ++row)
        chips[count++] = (struct recipe_chip){recipe_labels[recipes_fields[row].key], row};
    return count;
}

static void recipe_chip(const void *context, unsigned int index,
                        struct Focal_SettingsSummaryEntry *entry)
{
    const struct recipe_chip *chips = context;
    unsigned int field = chips[index].field;
    Focal_textSet(&entry->label, chips[index].label);
    if (field >= RECIPES_VALUE_ROWS) {
        char number[16];
        unsigned int value = field - RECIPES_VALUE_ROWS;
        Focal_textSet(&entry->value, recipes_custom_text(value, recipe.custom.value[value], number));
        return;
    }
    static const char *const ranges[] = {"AUTO", "100%", "200%", "400%"};
    unsigned int key = recipes_fields[field].key;
    entry->playback_label = playback_labels[key];
    struct recipes_page_row row;
    const char *value;
    recipes_recipe_row(&recipe, field, &row);
    if (key == RECIPE_FILM) value = recipe.film;
    else if (key == RECIPE_DR && (unsigned int)recipe.values[key] < sizeof ranges / sizeof ranges[0])
        value = ranges[recipe.values[key]];
    else value = row.value[0] || !row.value_resource ? row.value : x70_resource_caption(row.value_resource, 1);
    Focal_textSet(&entry->value, value);
}

/* All confirmations stay inside the scanner overlay. Attaching a panel
 * to the root puts its buttons outside the active input scope. */
static void settings_component(void)
{
    int notice = settings_review == SETTINGS_NOTICE;
    int confirm = settings_review == SETTINGS_CONFIRM;
    struct Focal_Confirmation dialog = {0};
    char *title = dialog.title.label.utf8;
    size_t title_capacity = sizeof dialog.title.label.utf8;
    const char *name = confirm ? FM_SettingsQr_name() : "";
    if (name[0]) {
        review_title(&dialog.title.label, "SETTINGS QR “", name);
    } else {
        append(title, 0, title_capacity,
               notice ? "SETTINGS QR APPLIED" : confirm ? "SETTINGS QR CODE" : "QR CODE SCANNER");
    }
    append(dialog.accept.utf8, 0, sizeof dialog.accept.utf8,
           notice ? "OK" : confirm ? "APPLY ONCE" : "SAVE IMAGE");
    if (confirm) {
        append(dialog.cancel.utf8, 0, sizeof dialog.cancel.utf8, "ALWAYS APPLY WITHOUT ASKING");
    } else if (!notice) {
        append(dialog.cancel.utf8, 0, sizeof dialog.cancel.utf8, "DISCARD");
        append(dialog.alternate.utf8, 0, sizeof dialog.alternate.utf8, "APPLY SETTINGS");
    }
    if (confirm) {
        if (error)
            append(dialog.lines[dialog.line_count++].utf8, 0, sizeof dialog.lines[0].utf8, error);
        if (!dialog.line_count && !FM_SettingsQr_changes())
            Focal_textSet(&dialog.lines[dialog.line_count++], "NO CHANGES");
    }
    if (confirm)
        Focal_Confirmation_setSummary(&dialog, (struct Focal_SettingsSummary){
            .count = FM_SettingsQr_changes(), .read = FM_SettingsQr_change, .changes = 1,
        });
    FOCAL_CONFIRMATION(.dialog = &dialog, .delegate = &delegate, .presented = 1,
                       .single = notice,
                       .alert_color = settings_alert, .alert_ink = alert_ink,
                       .focus = {.index = notice || confirm ? 0 : 2, .serial = review_serial});
}

static void component(void)
{
    if (action_state != NO_ACTION) {
        struct Focal_Confirmation panel = {0};
        int confirm = action_state == CONFIRM_ACTION;
        Focal_textSet(&panel.title.label, confirm ? action.title :
            action_state == RUNNING_ACTION ? "SAVING" :
            action_state == ACTION_DONE ? action.success : action.failure);
        Focal_textSet(&panel.accept, confirm ? action.accept : "OK");
        if (confirm) {
            Focal_textSet(&panel.lines[panel.line_count++], action.detail);
            Focal_textSet(&panel.lines[panel.line_count++], action.message);
            Focal_textSet(&panel.cancel, "CANCEL");
        }
        /* The scanner overlay already covers the screen. Keep the panel
         * under it so its focused actions receive overlay-only input. */
        FOCAL_CONFIRMATION(.dialog = &panel, .delegate = &delegate, .presented = 1,
                           .single = !confirm,
                           .alert_color = settings_alert, .alert_ink = alert_ink,
                           .focus = {.index = confirm ? 1 : 0, .serial = review_serial});
        return;
    }
    if (settings_review != SETTINGS_NONE) {
        settings_component();
        return;
    }
    struct Focal_Confirmation dialog = {0};
    const int has_recipe = document_length > 0;
    if (has_recipe) review_title(&dialog.title.label, "RECIPE QR “", recipe.name);
    else Focal_textSet(&dialog.title.label, "QR CODE SCANNER");
    append(dialog.accept.utf8, 0, sizeof dialog.accept.utf8,
           has_recipe ? "ADD TO LIBRARY" : "SAVE IMAGE");
    append(dialog.cancel.utf8, 0, sizeof dialog.cancel.utf8,
           held_review ? "DISCARD" : "CANCEL");
    if (held_review && has_recipe)
        append(dialog.alternate.utf8, 0, sizeof dialog.alternate.utf8, "SAVE IMAGE");
    if (error) Focal_textSet(&dialog.lines[dialog.line_count++], error);
    struct recipe_chip chips[RECIPES_VALUE_ROWS + FM_CUSTOM_VALUES];
    if (has_recipe)
        Focal_Confirmation_setSummary(&dialog, (struct Focal_SettingsSummary){
            .count = recipe_chips(chips), .read = recipe_chip, .context = chips,
            .playback_paint = Focalized_stockPaintSet(&playback_paints),
        });
    FOCAL_CONFIRMATION(.dialog = &dialog, .delegate = &delegate, .presented = 1,
                       .alert_color = has_recipe ? Focal_theme()->custom_setting : (Clay_Color){0},
                       .alert_ink = has_recipe ? alert_ink : (Clay_Color){0},
                       .focus = {.index = has_recipe ? 0 : 1,
                                 .serial = review_serial});
}

static int covers_record_screen(void)
{
    return held_review ? FM_RecipeQr_captureHeld() : FM_CameraState_mode() == FM_CAMERA_STATE_REC;
}

static struct FM_RecipeQrKeys review_keys;

static int review_key(unsigned int key, unsigned int phase)
{
    return shown() && FM_RecipeQr_filterRepeat(&review_keys, key, phase);
}

static const struct Focalized_Overlay overlay = {
    .key = review_key,
    .shown = shown, .component = component,
    .covers_record_screen = covers_record_screen,
};

static void init(void)
{
    registered = Focalized_overlayRegister(&overlay) == 0;
}
FM_ON(FM_BootScreenOn, init);

static void present_review(void)
{
    if (!READ(enabled)) {
        if (shown()) close_review();
        else clear_action();
        action_dismissed = 0;
        document_length = 0;
        settings_id[0] = 0;
    } else if (registered && !shown() && !Focalized_overlayShown() &&
               Focalized_SessionState() == FOCALIZED_SESSION_CLOSED && !x70_menu_overlay_active() &&
               (held_review ? FM_RecipeQr_captureHeld() : FM_CameraState_recIdle())) {
        ++review_serial;
        error = 0;
        settings_review = SETTINGS_NONE;
        if (settings_id[0]) {
            if (FM_SettingsQr_prepare(settings_id, document, document_length) < 0) {
                document_length = 0;
                settings_id[0] = 0;
                if (!held_review) goto done;
            } else {
                settings_review = held_review ? SETTINGS_HELD : SETTINGS_CONFIRM;
            }
        }
        if (held_review)
            FM_RecipeQr_reviewPresented();
        review_keys = (struct FM_RecipeQrKeys){0};
        WRITE(FM_RecipeQr_reviewOpen, 1);
        if (settings_review != SETTINGS_NONE && FM_SettingsQr_approved() &&
            FM_SettingsQr_apply(0) == 0)
            show_settings_notice();
        x70_menu_redraw();
        FM_FocalHost_changed();
    } else if (!shown()) {
        clear_action();
        document_length = 0;
    }
done:
    __sync_lock_release(&posted);
    x70_callback_returned();
}

static int post_review(void)
{
    x70_callback_issued();
    if (!x70_screen_overlay_post(present_review))
        return 1;
    __sync_lock_release(&posted);
    x70_callback_returned();
    return 0;
}

int FM_RecipeQr_offerAction(const unsigned char *code, unsigned int length, int held)
{
    if (!code || !length || !READ(enabled) || shown() || (!held && action_dismissed) ||
        !__sync_bool_compare_and_swap(&posted, 0, 1)) return 0;
    struct FM_QrActionOffered offer = {code, length, &action};
    FM_QrActionOffered_emit(&offer);
    if (!action.decide) {
        __sync_lock_release(&posted);
        return 0;
    }
    settings_id[0] = 0;
    document_length = 0;
    held_review = held;
    absent_frames = 0;
    action_state = CONFIRM_ACTION;
    if (post_review()) return 1;
    clear_action();
    return 0;
}

int FM_RecipeQr_offer(const char *json, int length, int held, const char *id)
{
    if (!READ(enabled) || READ(FM_RecipeQr_reviewOpen) || (!held && length <= 0) || length >= RECIPES_TEXT_SIZE ||
        !__sync_bool_compare_and_swap(&posted, 0, 1))
        return 0;

    if (!id) id = "";
    if (!held && document_length == length && !memcmp(document, json, (size_t)length) &&
        !strcmp(settings_id, id)) {
        absent_frames = 0;
        __sync_lock_release(&posted);
        return 0;
    }
    if (json && !id[0]) {
        char name[RECIPES_NAME_MAX + 1];
        if (recipes_parse(&recipe, json, length, 0) < 0 ||
            !FM_RecipeName_copy(name,recipe.name,RECIPES_NAME_MAX+1)) {
            __sync_lock_release(&posted);
            return 0;
        }
    }
    if (json) memcpy(document, json, (size_t)length + 1);
    strcpy(settings_id, id);
    absent_frames = 0;
    held_review = held;
    document_length = json ? length : 0;
    if (post_review())
        return 1;
    document_length = 0;
    return 0;
}

void FM_RecipeQr_noDetection(void)
{
    if (READ(FM_RecipeQr_reviewOpen) || !__sync_bool_compare_and_swap(&posted, 0, 1))
        return;
    if ((settings_id[0] || action_dismissed) && ++absent_frames >= 2) {
        action_dismissed = 0;
        document_length = 0;
        settings_id[0] = 0;
    }
    __sync_lock_release(&posted);
}

int FM_RecipeQr_reviewBlocksScan(void)
{
    return READ(posted) || READ(FM_RecipeQr_reviewOpen) || READ(recipes_status.busy);
}

void FM_RecipeQr_reviewEnable(int enable)
{
    __sync_lock_test_and_set(&enabled, enable != 0);
    if (!enable && __sync_bool_compare_and_swap(&posted, 0, 1))
        (void)post_review();
}
