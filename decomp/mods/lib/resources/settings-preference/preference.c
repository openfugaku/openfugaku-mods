#include "x70_mod_settings.h"
unsigned int x70_stock_choice_profile_value(unsigned int setting);
unsigned int x70_settings_preference_stock(unsigned int setting,int image);
unsigned int x70_settings_preference(unsigned int setting,int image)
{
    unsigned int value=image ? X70_MOD_VALUE_NONE : x70_stock_choice_profile_value(setting);
    return value==X70_MOD_VALUE_NONE ? x70_settings_preference_stock(setting,image) : value;
}
