#include "fm_stock_settings_exr2.h"
#include "fm_stock_action_facts.h"
#include <string.h>

static const struct { uint32_t key; const char *name; } names[] = FM_STOCK_QUALITY_NAMES;

/* The generated target facts bind stock keys to checked composite meanings. */
const char *FM_StockSettingsExr2_qualityName(uint32_t key)
{
    const unsigned int count = FM_STOCK_QUALITY_NAME_COUNT;
    for (unsigned int i = 0; i < count; ++i)
        if (names[i].key == key) return names[i].name;
    return 0;
}

bool FM_StockSettingsExr2_qualityKey(const char *name, uint32_t *out)
{
    const unsigned int count = FM_STOCK_QUALITY_NAME_COUNT;
    if (!name || !out) return false;
    for (unsigned int i = 0; i < count; ++i) {
        if (!strcmp(names[i].name, name)) {
            *out = names[i].key;
            return true;
        }
    }
    return false;
}
