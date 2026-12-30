#ifndef FM_STOCK_FOCAL_LENGTH_H
#define FM_STOCK_FOCAL_LENGTH_H

#include <stdbool.h>
#include "fm_stock_settings.h"
/* The digital teleconverter of a fixed-lens body, by step: 0 the lens's own angle.
 * FM_STOCK_FOCAL_LENGTH_STEPS: its steps; 0 where the body has none.
 * FM_STOCK_FOCAL_LENGTH_NAMES: their 35 mm-equivalent focal lengths.
 * FM_STOCK_FOCAL_LENGTH_FORGOTTEN: 1 where stock loses the step at power-off and in modes
 *   without the teleconverter. */
#include <target/fm_stock_focal_length_facts.h>

/* The step stock saved, or -1; and the step in use, or -1 while its parts disagree. */
int FM_StockFocalLength_saved(void);
int FM_StockFocalLength_applied(void);
/* Whether stock lets the teleconverter be used now, and lets it take `step`. */
bool FM_StockFocalLength_available(void);
bool FM_StockFocalLength_allows(unsigned int step);
/* UI task: choose a step as stock's own row does, with every effect of that. */
#if FM_STOCK_FOCAL_LENGTH_FORGOTTEN
static inline enum FM_SettingSyncResult FM_StockFocalLength_apply(unsigned int step)
{
    static const char *const names[] = {FM_STOCK_FOCAL_LENGTH_NAMES};
    if (step >= FM_STOCK_FOCAL_LENGTH_STEPS) return FM_SETTING_SYNC_FAILED;
    return FM_StockSettingsCommitName(FM_StockSettingsBody(), FM_SETTING(DigitalFocalLength), names[step]);
}
#else
enum FM_SettingSyncResult FM_StockFocalLength_apply(unsigned int step);
#endif

#if FM_STOCK_FOCAL_LENGTH_FORGOTTEN
/* Stock's shooting screen accepts a setting now. */
bool FM_StockFocalLength_shootingIdle(void);

/* The owner that keeps the step stock loses. `keeps` is asked first, each time. */
struct FM_StockFocalLengthKeeper {
    bool (*keeps)(void);
    /* The user chose a step: a menu, Q or Fn picker, the control ring or the shooting reset. */
    void (*chosen)(int step);
    /* Stock is about to use the saved step again: save the kept one first. */
    void (*restore)(void);
    /* The camera changed mode, so shootingIdle can have changed. */
    void (*mode_changed)(void);
};
void FM_StockFocalLength_setKeeper(const struct FM_StockFocalLengthKeeper *keeper);
#endif

#endif
