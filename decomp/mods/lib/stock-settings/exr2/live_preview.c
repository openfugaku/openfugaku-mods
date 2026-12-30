/* X70 1.10: FILM SIMULATION and WHITE BALANCE previewed over the live
 * image, as stock's own picker does. The first preview commits the choice
 * the picker opened with, each preview applies its option through the
 * record machine, ending the preview restores the opening choice, and an
 * apply commits the previewed one.
 *
 * The record machine carries one change at a time. A request made while a
 * change is pending is kept here, not refused: the newest request wins and
 * is carried out when the machine is free. The action reads busy until the
 * option it shows is the one asked for. */
#include "fm_stock_settings_exr2.h"
#include <stddef.h>
#include "fm_stock_action_facts.h"
#include "api.h"
#include "ui/dispatch/record_transition_state.h"
#include "ui/record/ui_input_settings.h"

/* menu_cursor_change_level calls ui_menu_update_input_state (0x01086a88)
 * with event 0x11 when the cursor leaves a picker node. */
#define FM_STOCK_ACTION_LIVE_LEAVE_EVENT 0x11u
/* ui_menu_update_input_state kind 0x1f (film OK, WB BACK) calls
 * ui_input_swap_state(0): the active image into the backup. */
#define FM_STOCK_ACTION_LIVE_COMMIT_KIND 0x1fu
/* kind 0x1c (film BACK, WBFINE BACK) calls ui_input_swap_state(1): the
 * backup over the active image. */
#define FM_STOCK_ACTION_LIVE_RESTORE_KIND 0x1cu

/* The preview the camera holds, and the request it owes. `shown` follows
 * the setting applications stock reports: it is the option the camera
 * actually holds, not the one asked for. `requested` is the newest one
 * asked for, or FM_STOCK_SETTINGS_EXR2_NO_KEY to end the preview. */
static struct FM_StockSettingsExr2Picker picker;
static const struct FM_StockSettingsExr2PreviewPort *port;
static uint32_t FM_StockSettingsExr2_liveOpening;
static uint32_t FM_StockSettingsExr2_liveShown;
static uint32_t FM_StockSettingsExr2_liveRequested;
static int FM_StockSettingsExr2_livePreviewing;
static int FM_StockSettingsExr2_liveApplying;
static int FM_StockSettingsExr2_liveCommitOwed;
static int FM_StockSettingsExr2_liveDraining;
static unsigned int FM_StockSettingsExr2_committedPending[2];
static int FM_StockSettingsExr2_committedValue[2];
extern int ui_setting_get_current_profile_value_forward(int, int);
extern unsigned int ui_setting_current_value(unsigned int setting);

bool FM_StockSettingsExr2_liveIsPreview(unsigned int setting)
{ return FM_StockSettingsExr2_livePreviewing && picker.setting == setting; }

static void FM_StockSettingsExr2_livePublished(void)
{
    unsigned int slot = picker.setting == FM_STOCK_SETTING_WB ? 1 : 0;
    FM_StockSettingsExr2_committedValue[slot] = ui_setting_get_current_profile_value_forward((int)picker.setting, 0);
    FM_StockSettingsExr2_committedPending[slot] = picker.setting;
    port->schedule(0);
}

static void FM_StockSettingsExr2_livePreviewEnded(void)
{
    FM_StockSettingsExr2_livePreviewing = 0;
    if (FM_StockSettingsExr2_committedPending[0] || FM_StockSettingsExr2_committedPending[1])
        port->schedule(0);
}
/* An option was asked for since the picker opened or was last restored, so
 * ending the preview has something to undo. */
static bool option_requested;
/* The preview was undone (the restore leave): what is applied from here is
 * the opening choice, no longer a preview. */
static bool restore_sent;

extern int ui_apply_record_params_after_avout(void);
extern unsigned int ui_translate_setting_value(int phase, unsigned int menu, int setting);
extern void ui_restore_menu_setting_context(int stage, unsigned int menu, int kind, int setting);

void FM_StockSettingsRefreshProcessing(void)
{
    (void)ui_apply_record_params_after_avout();
}

/* Stock's setting-code conversion (api.h has no prototype): with (1, 0) the
 * stored value of a setting row, with (0, 1) the value a row key stores. */
extern int uicom_map_setting_code(unsigned int setting, int value, int to_code, int unused);

#ifdef FM_STOCK_SETTINGS_TEST
/* Host checks start from no preview. */
void FM_StockSettingsExr2_liveReset(void)
{
    picker = (struct FM_StockSettingsExr2Picker){0};
    port = 0;
    FM_StockSettingsExr2_liveOpening = 0;
    FM_StockSettingsExr2_liveShown = 0;
    FM_StockSettingsExr2_liveRequested = 0;
    FM_StockSettingsExr2_livePreviewing = 0;
    FM_StockSettingsExr2_liveApplying = 0;
    FM_StockSettingsExr2_liveCommitOwed = 0;
    FM_StockSettingsExr2_liveDraining = 0;
    option_requested = restore_sent = false;
    FM_StockSettingsExr2_committedPending[0] = FM_StockSettingsExr2_committedPending[1] = 0;
}

#endif

/* The option key of `value`: a setting row need not store the key it is
 * listed under. A card film's picker key is its conversion row, while the
 * setting holds the film's ID, so the camera reports a value that is not
 * the key the preview asked for. Read the value back as its row key (only
 * when the table lists it and the conversion reads back to the value). */
static uint32_t FM_StockSettingsExr2_liveOptionKey(const void *node, unsigned int setting,
    uint32_t value, const struct FM_StockSettingsExr2PreviewPort *ops)
{
    uint32_t key;
    if (!node || !setting || value == FM_STOCK_SETTINGS_EXR2_NO_KEY ||
        ops->shown(node, value)) return value;
    key = (uint32_t)uicom_map_setting_code(setting, (int)value, 1, 0);
    if (key == value || !ops->shown(node, key)) return value;
    return (uint32_t)uicom_map_setting_code(setting, (int)key, 0, 1) == value ? key : value;
}

uint32_t FM_StockSettingsExr2_liveCurrent(const struct FM_StockSettingsExr2Picker *binding,
    const struct FM_StockSettingsExr2PreviewPort *ops)
{
    if (!binding->choice) return FM_STOCK_SETTINGS_EXR2_NO_KEY;
    if (binding->fn_role == 0x9a)
        return ui_translate_setting_value(0, binding->fn_role, (int)binding->setting);
    uint32_t value = ops->current(binding->choice);
    /* The Q/Fn catalog lists stock's own choices, so it can omit one this
     * picker offers: a film the shooting picker has, or a mod's added
     * choice (jpeg-max's ULTRAFINE). Resolve the live value against this
     * picker's own rows then: the film input, or the setting's current
     * value, which carries an added choice. */
    if (value == FM_STOCK_SETTINGS_EXR2_NO_KEY)
        value = binding->setting == FM_STOCK_SETTING_FILM_SIM ?
            (uint32_t)*(const volatile int *)((const unsigned char *)&ui_input_settings + FM_STOCK_FSIM_OFFSET) :
            ui_setting_current_value(binding->setting);
    return FM_StockSettingsExr2_liveOptionKey(binding->node, binding->setting, value, ops);
}

/* Only REC enters the live-view picker scenes. */
static int FM_StockSettingsExr2_inRecordMode(void)
{
    return *(const volatile unsigned int *)FM_STOCK_MODE_ADDRESS == FM_STOCK_MODE_REC;
}

/* The pending-change gate stock's own key handlers use (0x009050d0). */
static int FM_StockSettingsExr2_parameterChangePending(void)
{
    return ui_record_parameter_has_pending_change(0) != 0;
}

/* Machine 28 takes an apply only at rest (state 0: X70 1.10
 * ui_state_0038_event_2_state_0, 0x00f945e0, is its one handler for the
 * event). While it carries one out it holds the execution record the
 * request was written into, and a request written over that record is
 * neither taken nor harmless: the machine can stay in its applying state. */
static int FM_StockSettingsExr2_recordAtRest(void)
{
    return record_transition_state.field_0038 == 0;
}

/* 1 when the record machine took it; nothing is written while it is carrying
 * out another. */
static int FM_StockSettingsExr2_liveApplyKey(unsigned int setting, uint32_t key)
{
    if (!FM_StockSettingsExr2_recordAtRest()) return 0;
    if (!restore_sent) option_requested = true;
    return port->request(setting, key);
}

/* menu_cursor_change_level's leave from the picker node to its parent. */
static bool FM_StockSettingsExr2_liveLeave(unsigned int kind)
{
    unsigned int parent, setting;
    if (picker.fn_role) {
        if (picker.fn_role == 0x9a)
            ui_restore_menu_setting_context(2, picker.fn_role, (int)kind, (int)picker.setting);
        ui_menu_update_input_state(2, picker.fn_role, (int)kind, picker.setting);
        return true;
    }
    if (!port->location(picker.node, &parent, &setting)) return false;
    ui_menu_update_input_state(FM_STOCK_ACTION_LIVE_LEAVE_EVENT, parent, (int)kind, setting);
    return true;
}

static int FM_StockSettingsExr2_liveCommit(void)
{
    return !FM_StockSettingsExr2_parameterChangePending() &&
        FM_StockSettingsExr2_liveLeave(FM_STOCK_ACTION_LIVE_COMMIT_KIND);
}

static int FM_StockSettingsExr2_liveRestore(uint32_t key)
{
    if (!FM_StockSettingsExr2_inRecordMode() || FM_StockSettingsExr2_parameterChangePending())
        return 0;
    if (!picker.fn_role) {
        /* A previewed option still being applied would land after the restore. */
        if (!FM_StockSettingsExr2_recordAtRest() ||
            !FM_StockSettingsExr2_liveLeave(FM_STOCK_ACTION_LIVE_RESTORE_KIND))
            return 0;
        restore_sent = true;
        return FM_StockSettingsExr2_liveApplyKey(picker.setting, key);
    }
    /* A detached Fn picker republishes the restored snapshot. Applying the
     * opening option again would recall a custom slot over unsaved edits. */
    if (!restore_sent) {
        restore_sent = true;
        FM_StockSettingsExr2_liveLeave(FM_STOCK_ACTION_LIVE_RESTORE_KIND);
        FM_StockSettingsRefreshProcessing();
    }
    return 1;
}

static bool live_restored(uint32_t key)
{
    return key == FM_StockSettingsExr2_liveOpening &&
        (restore_sent || (!picker.fn_role && !option_requested));
}

static bool previewing(unsigned int setting)
{
    return FM_StockSettingsExr2_livePreviewing && picker.setting == setting &&
           !FM_StockSettingsExr2_liveApplying;
}

/* Whether applying `setting` now is a preview, which the leave that follows
 * keeps or undoes. The opening choice applied after the restore leave is not
 * one: no leave follows it, and the setting would stay a preview for good,
 * so what a recipe or C slot sets afterward would never be saved. */
bool FM_StockSettingsExr2_liveContext(unsigned int setting)
{
    return previewing(setting) && !restore_sent;
}

bool FM_StockSettingsExr2_filmPreviewing(void)
{
    return previewing(FM_STOCK_SETTING_FILM_SIM);
}

/* Carry out the newest request when the record machine can take it. */
static void FM_StockSettingsExr2_liveDrain(void)
{
    if (FM_StockSettingsExr2_liveDraining) return;
    if (!FM_StockSettingsExr2_livePreviewing || FM_StockSettingsExr2_parameterChangePending()) return;
    FM_StockSettingsExr2_liveDraining = 1;
    if (FM_StockSettingsExr2_liveCommitOwed) {
        FM_StockSettingsExr2_liveCommitOwed = 0;
        if (!FM_StockSettingsExr2_liveCommit()) {
            FM_StockSettingsExr2_liveCommitOwed = 1;
            FM_StockSettingsExr2_liveDraining = 0;
            return;
        }
        if (FM_StockSettingsExr2_liveRequested == FM_STOCK_SETTINGS_EXR2_NO_KEY &&
            live_restored(FM_StockSettingsExr2_liveShown)) {
            FM_StockSettingsExr2_livePreviewEnded();
            FM_StockSettingsExr2_liveDraining = 0;
            return;
        }
    }
    if (FM_StockSettingsExr2_liveApplying) {
        if (FM_StockSettingsExr2_liveShown != FM_StockSettingsExr2_liveRequested) {
            (void)FM_StockSettingsExr2_liveApplyKey(picker.setting,
                                           FM_StockSettingsExr2_liveRequested);
            FM_StockSettingsExr2_liveDraining = 0;
            return;
        }
        if (FM_StockSettingsExr2_liveCommit()) {
            FM_StockSettingsExr2_liveApplying = 0;
            FM_StockSettingsExr2_livePreviewing = 0;
            FM_StockSettingsExr2_livePublished();
            port->changed();
        }
        FM_StockSettingsExr2_liveDraining = 0;
        return;
    }
    if (FM_StockSettingsExr2_liveRequested == FM_StockSettingsExr2_liveShown) {
        if (FM_StockSettingsExr2_liveRequested == FM_STOCK_SETTINGS_EXR2_NO_KEY)
            FM_StockSettingsExr2_livePreviewEnded();
        FM_StockSettingsExr2_liveDraining = 0;
        return;
    }
    if (FM_StockSettingsExr2_liveRequested == FM_STOCK_SETTINGS_EXR2_NO_KEY)
        (void)FM_StockSettingsExr2_liveRestore(FM_StockSettingsExr2_liveOpening);
    else
        (void)FM_StockSettingsExr2_liveApplyKey(picker.setting,
                                       FM_StockSettingsExr2_liveRequested);
    FM_StockSettingsExr2_liveDraining = 0;
}

/* The record machine applies on its own task; this reads the setting it
 * now holds and carries out the newest request. It runs on the stock timer
 * task until the preview shows what was asked for. */
void FM_StockSettingsExr2_liveResume(void)
{
    uint32_t current;
    int pending = FM_StockSettingsExr2_parameterChangePending();
    if (!FM_StockSettingsExr2_livePreviewing) {
        for (unsigned int slot = 0; slot < 2; ++slot) {
            if (FM_StockSettingsExr2_livePreviewing) break;
            unsigned int committed = FM_StockSettingsExr2_committedPending[slot];
            int value = FM_StockSettingsExr2_committedValue[slot];
            FM_StockSettingsExr2_committedPending[slot] = 0;
            if (committed && port->committed) port->committed(committed, value);
        }
    }
    if (!FM_StockSettingsExr2_livePreviewing) return;
    if (!pending) {
        current = FM_StockSettingsExr2_liveCurrent(&picker, port);
        if (current != FM_StockSettingsExr2_liveShown) {
            FM_StockSettingsExr2_liveShown = current;
            port->changed();
        }
        if (FM_StockSettingsExr2_liveApplying && current == FM_StockSettingsExr2_liveRequested) {
            if (FM_StockSettingsExr2_liveCommit()) {
                FM_StockSettingsExr2_liveApplying = 0;
                FM_StockSettingsExr2_livePreviewing = 0;
                FM_StockSettingsExr2_livePublished();
                port->changed();
            }
        } else if (FM_StockSettingsExr2_liveRequested == FM_STOCK_SETTINGS_EXR2_NO_KEY) {
            if (live_restored(current))
                FM_StockSettingsExr2_livePreviewEnded();
            else
                (void)FM_StockSettingsExr2_liveRestore(FM_StockSettingsExr2_liveOpening);
        } else if (current != FM_StockSettingsExr2_liveRequested) {
            (void)FM_StockSettingsExr2_liveApplyKey(picker.setting,
                                           FM_StockSettingsExr2_liveRequested);
        }
    }
    if (FM_StockSettingsExr2_livePreviewing &&
        (pending || FM_StockSettingsExr2_liveRequested != FM_StockSettingsExr2_liveShown))
        port->schedule(10);
}
/* Stock applied a setting: the preview's shown option follows it, and what
 * was asked for meanwhile is carried out now. Also the host checks' way to
 * model the record machine finishing. */
void FM_StockSettingsExr2_liveApplied(unsigned int setting)
{
    if (!FM_StockSettingsExr2_livePreviewing || setting != picker.setting)
        return;
    /* Read the option back rather than taking the stored stock value: a
     * mod's added choice keeps a stock value underneath (ULTRAFINE stores
     * FINE), which would never match the option asked for. */
    const uint32_t shown = FM_StockSettingsExr2_liveCurrent(&picker, port);
    if (shown != FM_StockSettingsExr2_liveShown) {
        FM_StockSettingsExr2_liveShown = shown;
        port->changed();
    }
    if (FM_StockSettingsExr2_liveRequested == FM_STOCK_SETTINGS_EXR2_NO_KEY &&
        live_restored(FM_StockSettingsExr2_liveShown)) {
        FM_StockSettingsExr2_livePreviewEnded();
        FM_StockSettingsExr2_liveApplying = 0;
        return;
    }
    FM_StockSettingsExr2_liveDrain();
}

/* The action stays busy while the option it shows is not the one asked
 * for, or while stock carries out a change. */
bool FM_StockSettingsExr2_liveBusy(const struct FM_StockSettingsExr2Picker *binding)
{
    if (!FM_StockSettingsExr2_livePreviewing) return 0;
    if (FM_StockSettingsExr2_parameterChangePending()) return 1;
    if (FM_StockSettingsExr2_liveCommitOwed) return 1;
    if (FM_StockSettingsExr2_liveApplying) return 1;
    if (FM_StockSettingsExr2_liveRequested == FM_STOCK_SETTINGS_EXR2_NO_KEY) return 1;
    return FM_StockSettingsExr2_liveRequested != FM_StockSettingsExr2_liveCurrent(binding, port);
}

static void begin(const struct FM_StockSettingsExr2Picker *binding,
    const struct FM_StockSettingsExr2PreviewPort *ops, bool commit_opening)
{
    uint32_t opening = FM_StockSettingsExr2_liveCurrent(binding, ops);
    picker = *binding;
    port = ops;
    FM_StockSettingsExr2_liveOpening = opening;
    FM_StockSettingsExr2_liveShown = opening;
    FM_StockSettingsExr2_livePreviewing = 1;
    FM_StockSettingsExr2_liveCommitOwed = commit_opening;
    option_requested = restore_sent = false;
}

bool FM_StockSettingsExr2_livePreview(const struct FM_StockSettingsExr2Picker *binding,
    const struct FM_StockSettingsExr2PreviewPort *ops, uint32_t key)
{
    if (!binding->setting || (!binding->fn_role && !ops->location(binding->node, 0, 0))) return false;
    if (key == FM_STOCK_SETTINGS_EXR2_NO_KEY &&
        (!FM_StockSettingsExr2_livePreviewing || picker.setting != binding->setting))
        return true;
    if (key != FM_STOCK_SETTINGS_EXR2_NO_KEY &&
        (!FM_StockSettingsExr2_livePreviewing || picker.setting != binding->setting)) {
        if (!FM_StockSettingsExr2_inRecordMode()) return false;
        begin(binding, ops, true);
    }
    /* Another option while the restore runs is a preview again. */
    if (key != FM_STOCK_SETTINGS_EXR2_NO_KEY) restore_sent = false;
    FM_StockSettingsExr2_liveApplying = 0;
    FM_StockSettingsExr2_liveRequested = key;
    FM_StockSettingsExr2_liveDrain();
    if (FM_StockSettingsExr2_livePreviewing)
        port->schedule(0);
    return true;
}

/* The next row waits for the old live row's commit or restoration. */
bool FM_StockSettingsExr2_liveReady(unsigned int setting)
{
    if (!FM_StockSettingsExr2_livePreviewing || picker.setting == setting)
        return true;
    if (!FM_StockSettingsExr2_liveApplying && FM_StockSettingsExr2_liveRequested != FM_STOCK_SETTINGS_EXR2_NO_KEY)
        (void)FM_StockSettingsExr2_livePreview(&picker, port, FM_STOCK_SETTINGS_EXR2_NO_KEY);
    return !FM_StockSettingsExr2_livePreviewing;
}

/* OK commits the newest requested option once the camera shows it. A
 * preview asked for before that wins: it cancels the commit. */
bool FM_StockSettingsExr2_liveApply(const struct FM_StockSettingsExr2Picker *binding,
    const struct FM_StockSettingsExr2PreviewPort *ops, uint32_t key)
{
    if (!binding->setting || (FM_StockSettingsExr2_livePreviewing &&
        picker.setting != binding->setting)) return false;
    if (!FM_StockSettingsExr2_inRecordMode()) return false;
    if (!FM_StockSettingsExr2_livePreviewing)
        begin(binding, ops, false);
    FM_StockSettingsExr2_liveApplying = 1;
    FM_StockSettingsExr2_liveRequested = key;
    FM_StockSettingsExr2_liveDrain();
    if (FM_StockSettingsExr2_livePreviewing)
        port->schedule(0);
    return true;
}
