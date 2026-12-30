#ifndef FM_LUT_CATALOG_ACCESS_H
#define FM_LUT_CATALOG_ACCESS_H

#include "fm_event.h"
#include "../../../include/lut_catalog.h"

/* The engine can be built before a catalog provider is linked. */
const struct lut_entry *FM_LutCatalog_findEntry(const char *path);
int FM_LutCatalog_loading(void);

/* The engine is still loading its saved LUT at power-on. */
struct FM_LutEngineStartupLoadingAsked {
    int *loading;
    int *answered;
};
FM_EVENT(FM_LutEngineStartupLoadingAsked, FM_EVENT_TASK, "catalog scan task", 0, 0);

#endif
