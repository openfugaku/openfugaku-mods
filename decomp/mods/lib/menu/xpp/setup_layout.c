/* Keep SAVE DATA SETTING and CONNECTION SETTING aligned with the top row. */
#include "x70mod.h"
#include "fm_hook.h"
#include "xpp_menu_context.h"
#include "xpp_menu_header.h"

extern volatile unsigned char ui_mode, menu_open;
extern char menu_node[], setup_save_table[], setup_connect_setting_table[];
extern char setup_short_list_first_return[], setup_short_list_last_return[];

static int top_aligned(unsigned int table)
{
    return table == (unsigned int)setup_save_table ||
           table == (unsigned int)setup_connect_setting_table;
}

int setup_rows_equal_hook(unsigned int *args)
{
    unsigned int caller = args[-1];
    const struct menu_table *table;
    if (caller < (unsigned int)setup_short_list_first_return ||
        caller > (unsigned int)setup_short_list_last_return ||
        args[0] < 1 || args[0] > XPP_SETUP_SHORT_LIST_MAX ||
        !xpp_menu_context_open(ui_mode, menu_open))
        return 0;
    table = *(const struct menu_table *volatile *)menu_node;
    if (!table || (!top_aligned((unsigned int)table) && !top_aligned(table->parent)))
        return 0;
    /* Only the compositor's positioning queries see false. It uses zero
     * vertical offset when none of its short-list predicates matches. */
    args[0] = 0;
    return 1;
}

FM_HOOK_ENTRY_ARGS(ui_list_rows_equal, setup_rows_equal_hook);
