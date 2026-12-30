/* Current values, including the direct translate read on parent return.
 * translate_hooks.S hooks the translate entry here; a body on the C
 * settings gates (settings/gates.c) carries this read in its translate gate. */
extern unsigned int x70_resources_translate_stock(int phase, unsigned int menu_key, int setting);
extern int x70_menu_setting_return_value(int phase, unsigned int menu_key, int setting,
                                         unsigned int *value) __attribute__((weak));
unsigned int x70_resources_translate_setting(int phase, unsigned int menu_key, int setting)
{
    unsigned int value;
    if (x70_menu_setting_return_value &&
        x70_menu_setting_return_value(phase, menu_key, setting, &value)) return value;
    return x70_resources_translate_stock(phase, menu_key, setting);
}
