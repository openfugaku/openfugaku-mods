/* Menu records over declared actions (fm_drive_mode_records.h). UI task. */
#include "fm_drive_mode_records.h"
#include "fm_action.h"

_Static_assert(FM_DRIVE_MODE_FILM_ROW == XPP_BKT_FILM_ROW_KEY, "FILM SIMULATION BKT's row");

FM_DRIVE_MODE_PAGE_ITEM(focus_bkt_setting_item, "FOCUS BKT SETTING");

static const struct FM_ActionRecord *of(const struct x70_menu_item *item)
{
    return (const struct FM_ActionRecord *)item->dynamic_choices;
}

unsigned int FM_ActionRecord_count(const struct x70_menu_item *item)
{
    struct FM_Action action;
    return FM_Action_get(FM_Action_find(of(item)->action), &action) == FM_Result_DONE ? (unsigned int)action.count : 0;
}

/* The menu copies each label before it asks for the next. */
const char *FM_ActionRecord_label(const struct x70_menu_item *item, unsigned int index)
{
    static struct FM_ActionOption option;
    if (FM_Action_getOption(FM_Action_find(of(item)->action), (int)index, &option) != FM_Result_DONE) return "";
    return option.caption.utf8;
}

int FM_ActionRecord_current(const struct x70_menu_item *item)
{
    FM_ActionId id = FM_Action_find(of(item)->action);
    struct FM_Action action;
    return FM_Action_get(id, &action) == FM_Result_DONE ? FM_Action_optionIndex(id, action.current) : -1;
}

void FM_ActionRecord_apply(const struct x70_menu_item *item, unsigned int index)
{
    FM_ActionId id = FM_Action_find(of(item)->action);
    struct FM_ActionOption option;
    if (FM_Action_getOption(id, (int)index, &option) == FM_Result_DONE) (void)FM_Action_apply(id, option.key);
}

int FM_ActionRecord_visible(const struct x70_menu_item *item)
{
    return !of(item)->shown || of(item)->shown();
}
