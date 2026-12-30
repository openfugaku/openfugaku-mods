#include "fm_lut_catalog_access.h"

const struct lut_entry *FM_LutCatalog_findEntry(const char *path)
{
    int index = lut_catalog_find(path);
    return index < 0 ? 0 : lut_catalog_entry((unsigned int)index);
}

int FM_LutCatalog_loading(void)
{
    return lut_catalog_state() == LUT_CATALOG_LOADING;
}
