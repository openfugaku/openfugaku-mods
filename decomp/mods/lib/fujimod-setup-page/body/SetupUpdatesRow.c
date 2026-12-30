/* CHECK FOR UPDATES on FUJIMOD SET-UP: its title above how old the build
 * is and when it last checked. */
#include "setup_page_parts.h"

/* "Built 3 weeks ago · Checked 2 days ago" */
static void SetupUpdatesRow_summary(struct FM_SetupPage_Line *line, const struct FM_SetupState *s)
{
    FM_SetupPage_put(line, "Built ");
    if (s->build_days) FM_SetupPage_putAgo(line, s->build_days * 24u * 60u);
    else FM_SetupPage_put(line, "today");
    FM_SetupPage_put(line, " \xc2\xb7 ");
    if (!s->last_checked) { FM_SetupPage_put(line, "Never checked"); return; }
    const uint32_t now = s->now >= s->last_checked ? s->now : s->last_checked;
    FM_SetupPage_put(line, "Checked ");
    FM_SetupPage_putAgo(line, (now - s->last_checked) / 60u);
}

static void SetupUpdatesRow(const struct FM_MenuView *view)
{
    struct FM_SetupPage_Line summary = {0};
    SetupUpdatesRow_summary(&summary, FM_Setup_state());
    FM_SetupPage_row(view, (struct Focal_GroupRowProps){
        .title = view->node->label.utf8, .detail = summary.text, .opens = 1});
}
FM_MENU_VIEW(SetupUpdatesRow);
