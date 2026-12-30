/* Selected on targets without a settings service.
 * Keep the registry immutable. A caller requiring editable preferences must
 * link the full service, including its menu and storage providers. */
#include "fm_features.h"

extern const struct fm_feature_registration __fm_feature_registry_start[];
extern const struct fm_feature_registration __fm_feature_registry_end[];

int fm_feature_hidden(unsigned int key)
{
    for (const struct fm_feature_registration *row = __fm_feature_registry_start;
         row < __fm_feature_registry_end; ++row) {
        if ((row->key & ~FM_FEATURE_HIDDEN_BY_DEFAULT) == key)
            return !!(row->key & FM_FEATURE_HIDDEN_BY_DEFAULT);
    }
    return 0;
}

/* No preferences to read: the profile's defaults are already in the registry. */
void fm_features_start(void)
{
}
