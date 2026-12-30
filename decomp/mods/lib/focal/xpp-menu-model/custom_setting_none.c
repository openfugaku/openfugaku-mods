/* focal/xpp-menu-model without a stock custom-setting dispatcher of the X-T3 shape
 * (the X-E4 2.01 locator finds no twin for custom_setting_command/slot; its target
 * records the copy without a hook), so the custom edit opens nothing, as on X-T4.
 * The lib.json "xpp" "target_sources" wiring builds this file on every body without
 * the dispatcher and custom_setting_dispatcher.c on the bodies with it; definitions
 * match include/focal_xt3_menu_model.h. */

void Focalized_xt3MenuCustomLoadCurrent(void) {}

int Focalized_xt3MenuCustomEditOpen(unsigned int slot) { (void)slot; return 0; }

void Focalized_xt3MenuCustomEditClose(int save) { (void)save; }

int Focalized_xt3MenuCustomName(unsigned int slot, char *text, unsigned int capacity)
{
    (void)slot; (void)text; (void)capacity;
    return 0;
}

void Focalized_xt3MenuCustomReset(void) {}
