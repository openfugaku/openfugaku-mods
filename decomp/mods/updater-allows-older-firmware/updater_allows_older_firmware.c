#include "x70mod.h"

/* The SD updater calls these predicates after parsing the file header.
 * The updater must accept older, equal and arbitrary version words. Keep the
 * surrounding file, model, power and payload validation in stock code. */
int ui_selected_state_pair_is_valid_bcd_or_unset(void)
{
    return 1;
}
FM_OVERRIDE(ui_selected_state_pair_is_valid_bcd_or_unset);

int ui_selected_state_pair_meets_reference_or_unset(void)
{
    return 1;
}
FM_OVERRIDE(ui_selected_state_pair_meets_reference_or_unset);
