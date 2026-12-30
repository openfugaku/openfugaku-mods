/* Menu report queries of stock drawing code: the option range check and the
 * presentation index. Only the option picker and the Fn frontend answer them
 * differently from stock. The X-T1 has neither routine and builds neither
 * frontend, so its wiring omits this file. */
#include "api.h"
#include "x70mod.h"
#include "ui/panels/panel_menu_query_layouts.h"

extern int x70_picker_report(struct state_info *) __attribute__((weak));

/* The stock range query summarizes the whole menu into an unused stack
 * record. Range checks need only the current report's offset and limit. */
unsigned int x70_menu_offset_is_in_range(int steps)
{
    struct state_info context = {0};
    unsigned int target;
    if (x70_picker_report) x70_picker_report(&context);
    else ui_menu_collect_current_report(&context);
    target = (steps + context.unknown_1c) & 0xffU;
    /* Preserve both stock signed-byte comparisons, including wrap at 128. */
    return (unsigned int)((signed char)target < (signed char)context.unknown_20) &
           (~target >> 7);
}
FM_HOOK_INSN((unsigned int)&menu_offset_is_in_range, x70_menu_offset_is_in_range, 0xe92d4810);

/* One shared presentation read: picker paint and declaration-owned Fn views
 * can answer it without changing the native cursor/header or backend root. */
static int presentation_mode(void)
{
    extern int x70_picker_mode(void) __attribute__((weak));
    extern int x70_qfn_fn_frontend_index(int index) __attribute__((weak));
    int index = x70_picker_mode ? x70_picker_mode() : ui_menu_get_report_field_04();
    return x70_qfn_fn_frontend_index ? x70_qfn_fn_frontend_index(index) : index;
}
FM_HOOK_CALL(get_current_overlay_mode, ui_menu_get_report_field_04, 1, presentation_mode);
