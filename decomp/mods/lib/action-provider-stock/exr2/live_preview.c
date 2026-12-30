#include "../include/fm_stock_action.h"
#include "fm_menu_events.h"
#include "fm_setting_applied.h"
#include "live_port.h"
#include "fm_work.h"
#include "fujimod_actions.h"
#include "x70_menu_rows.h"
#include "x70_menu_types.h"

static void resume(void)
{
    FM_StockSettingsExr2_liveResume();
    FM_StockSettingsExr2_resumeRestore(&FM_StockAction_livePort);
}

#ifdef FM_STOCK_SETTINGS_TEST
/* The host check links no work section. */
static const FM_Work resume_work = {
    resume, 0, "stock-preview", FM_PHASE_MAIN,
};
#else
FM_WORK_DEFINE(resume_work, resume, FM_PHASE_MAIN);
#endif

static void schedule(unsigned int delay_ms)
{
    if (delay_ms)
        (void)FM_Work_scheduleAfter(&resume_work, delay_ms);
    else
        (void)FM_Work_schedule(&resume_work);
}

static bool location(const void *raw, unsigned int *parent, unsigned int *setting)
{
    const struct x70_menu_node *node = raw;
    if (!node || !node->parent_14) return false;
    if (parent) *parent = (unsigned int)node->parent_14->index_0;
    if (setting) *setting = x70_menu_node_setting(node);
    return true;
}

static bool shown(const void *node, uint32_t key)
{
    return x70_menu_node_option_shown(node, key) >= 0;
}

static uint32_t current(const void *choice)
{
    return action_current(choice);
}

const struct FM_StockSettingsExr2PreviewPort FM_StockAction_livePort = {
    .location = location, .shown = shown, .current = current, .changed = FM_MenuChanged_emit, .schedule = schedule,
    .request = FM_StockAction_liveRequest,
};

/* Whoever applied it (a dial, a button, stock's own screens), a row that
 * shows the setting reads it again. */
static void setting_applied(const struct FM_SettingApplied *applied)
{
    FM_StockSettingsExr2_liveApplied(applied->setting);
    FM_MenuChanged_emit();
}
FM_ON(FM_SettingApplied, setting_applied);

/* The Fn picker has no stock cursor or parent. Its detached node carries
 * the native Fn role used when stock closes the setting transaction. */
static struct FM_StockSettingsExr2Picker bound_picker(const struct x70_menu_row *row)
{
    const struct x70_menu_node *node = row->node ? row->node : row->child;
    return (struct FM_StockSettingsExr2Picker){
        .node = node, .choice = row->choice, .setting = x70_menu_node_setting(row->child),
        .fn_role = node && !node->parent_14 ? (unsigned int)node->index_0 : 0,
    };
}

uint32_t FM_StockAction_liveCurrent(const struct x70_menu_row *row)
{
    const struct FM_StockSettingsExr2Picker picker = bound_picker(row);
    return FM_StockSettingsExr2_liveCurrent(&picker, &FM_StockAction_livePort);
}

bool FM_StockAction_liveChange(const struct x70_menu_row *row, uint32_t key, bool commit)
{
    const struct FM_StockSettingsExr2Picker picker = bound_picker(row);
    return commit ? FM_StockSettingsExr2_liveApply(&picker, &FM_StockAction_livePort, key) :
                    FM_StockSettingsExr2_livePreview(&picker, &FM_StockAction_livePort, key);
}

bool FM_StockAction_liveBusy(const struct x70_menu_row *row)
{
    const struct FM_StockSettingsExr2Picker picker = bound_picker(row);
    return FM_StockSettingsExr2_liveBusy(&picker);
}

int FM_StockAction_livePreviewContext(unsigned int setting)
{
    return FM_StockSettingsExr2_liveContext(setting);
}
