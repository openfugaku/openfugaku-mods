/* Whether any feature is hidden, for every reader of the menu. */
#include "x70_menu.h"

/* lib/features' count of hidden features. That library links this one for
 * its page, so the word is optional here and declared nowhere else: another
 * library asks FM_Menu_anyFeatureHidden. */
extern volatile unsigned int fm_features_hidden_count __attribute__((weak));

int FM_Menu_anyFeatureHidden(void)
{
    return &fm_features_hidden_count && fm_features_hidden_count;
}
