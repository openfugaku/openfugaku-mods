#ifndef FM_STOCK_SETTINGS_READY_H
#define FM_STOCK_SETTINGS_READY_H

#include "fm_event.h"

struct FM_StockSettings;

/* The service is ready on the UI task, before it answers its first request.
 * Delivered once. A subscriber enrolls the choices it adds, so stock can
 * restore a saved added choice. */
struct FM_StockSettingsReady {
    struct FM_StockSettings *settings;
};
FM_EVENT(FM_StockSettingsReady, FM_EVENT_TASK, "emitter locks", 0, 0);

#endif
