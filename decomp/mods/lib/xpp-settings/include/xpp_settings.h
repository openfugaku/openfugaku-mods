/* lib/xpp-settings: card-backed mod settings on X-Processor Pro bodies.
 *
 * A mod declares its section with the shared lib/settings API and registers it:
 *
 *     static char buffer[256];
 *     X70_SHARED struct x70_settings_file my_settings =
 *         X70_SETTINGS_SECTION("my_mod", decode, encode, buffer, sizeof buffer, 0);
 *     XPP_SETTINGS_FILE(my_settings);
 *
 * After a committed change: FM_NativeSettingsRequestSave(&my_settings, 0).
 *
 * The library owns the single late-start hook of the body (target symbol
 * ui_display_off_policy on X-T20 2.11: REC only, never in the updater). On
 * its first call it starts every registered section, which loads
 * FUJIMOD/SETTINGS.JSN once the card is ready, then runs every XPP_LATE_START
 * function once. No mod hooks the start function itself. */
#ifndef XPP_SETTINGS_H
#define XPP_SETTINGS_H

#include "x70_settings.h"

#define XPP_SETTINGS_PERIOD_MS 300

/* Mach-O needs a segment and section; host checks keep the entries in the
 * __DATA segment. */
#if defined(__APPLE__)
#define XPP_LATE_START_SECTION_(name) "__DATA,__xpp_late"
#else
#define XPP_LATE_START_SECTION_(name) ".xpp.late_start." #name
#endif

/* fn: void (*)(void), called once on the UI thread after the sections start. */
#define XPP_LATE_START(fn)                                                       \
    static void (*const xpp_late_start_entry_##fn)(void)                         \
        __attribute__((used, section(XPP_LATE_START_SECTION_(fn)))) = (fn)

/* 1 once the late-start hook has run. */
int xpp_settings_started(void);
/* 1 once ui_mode has reached REC, PLAY, SETUP_REC or SETUP_PLAY, latched. A start that never
 * reaches one (JIG, updater, before the start mode is decided) reads 0: hooks that must run stock
 * alone there decline. */
int FM_XppUi_started(void);
/* 1 once every X70_INIT has run (registrations made there, such as X70_STOCK_CHOICE enrollment, are
 * complete). Stock may run menu-mode code before the late-start hook: the first REC setp_effective_get
 * can come before the first ui_display_off_policy (lib/menu-stock-choices waits for this). */
int xpp_settings_inits_done(void);

#endif
