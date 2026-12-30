/* The host platform owns settings persistence and the stock style write. */
#include "x70mod.h"
#include "fm_event.h"
#include "app.h"
#include "fm_focal_host.h"
#include "fm_focal_host_display.h"
#include "host_settings.h"
#include "session_internal.h"
#include "x70_menu_setup.h"
#include "x70_settings.h"
#include "../lib/settings/generated/ui.h"
#include <string.h>

extern const unsigned char x70_menu_style_focalized_only __attribute__((weak));

static X70_SHARED volatile unsigned int style_toggle_pending;
static X70_SHARED volatile unsigned int style_changed;

/* ---- Styles ------------------------------------------------------------- */

/* The apps a SETTINGS.JSN `ui.plugin` value selects. */
static const struct {
    const char *name;
    enum Focalized_AppChoice app;
} styles[] = {
    {"list", FOCALIZED_APP_MENU},
};

X70_SHARED static settings_ui_t ui_settings = {
    .plugin = "list",
};
X70_SHARED static enum Focalized_AppChoice volatile style_app;
static char settings_buffer[96];

static enum Focalized_AppChoice style_named(const char *name)
{
    for (unsigned int i = 0; name && i < sizeof styles / sizeof styles[0]; ++i)
        if (!strcmp(name, styles[i].name)) return styles[i].app;
    return FOCALIZED_APP_NONE;
}

static int decode_ui_settings(const char *text, int length)
{
    settings_ui_t candidate;
    if (json_parse_settings_ui_with_len(text, (size_t)length, &candidate))
        return -22;
    ui_settings = candidate;
    style_app = style_named(candidate.plugin);
    return 1;
}

static int encode_ui_settings(struct x70_json_writer *writer)
{
    return json_emit_settings_ui(&ui_settings, 0, writer);
}

X70_SHARED static struct x70_settings_file root_settings =
    X70_SETTINGS_SECTION("ui", decode_ui_settings, encode_ui_settings,
                         settings_buffer, sizeof settings_buffer, 0);

static void start_ui_settings(void)
{
    (void)x70_settings_start(&root_settings, 300);
}
FM_ON(FM_BootBackground, start_ui_settings);

enum Focalized_AppChoice Focalized_styleApp(void)
{
    return style_app ? style_app : styles[0].app;
}

/* Fn: switch styles in place. The stock driver positions stock's cursor at
 * the app's selection before the display goes back to stock, or restores
 * stock's root before the app opens at stock's selection. */
static void toggle_style(void)
{
    if (Focalized_fujimodStyle()) {
        x70_menu_style_set(X70_MENU_STYLE_STOCK);
        Focalized_sessionReleaseToStock();
    } else {
        x70_menu_style_set(X70_MENU_STYLE_FUJIMOD);
        Focalized_sessionOpenStock();
    }
}

/* A MENU STYLE choice in the open menu switches it as Fn does. */
static void follow_style(void)
{
    if (!Focalized_fujimodStyle()) {
        if (Focalized_sessionAppOpen()) Focalized_sessionReleaseToStock();
    } else if (READ(Focalized_sessionPhase) == FOCALIZED_SESSION_CLOSED &&
               Focalized_sessionStockActive()) {
        Focalized_sessionOpenStock();
    }
}

static void note_style_changed(void)
{
    WRITE(style_changed, 1);
    FM_FocalHost_schedule();
}
FM_ON(FM_MenuStyleChanged, note_style_changed);

void Focalized_requestStyle(void)
{
    if (&x70_menu_style_focalized_only) return;
    WRITE(style_toggle_pending, 1);
    FM_FocalHost_schedule();
}

void Focalized_stepStyle(void)
{
    if (__sync_lock_test_and_set(&style_toggle_pending, 0)) {
        toggle_style();
        WRITE(style_changed, 0);
    } else if (__sync_lock_test_and_set(&style_changed, 0)) {
        follow_style();
    }
}

int Focalized_fujimodStyle(void)
{
    return READ(x70_menu_style_selected) == X70_MENU_STYLE_FUJIMOD;
}

int Focalized_replacesStockMenu(void)
{
    return Focalized_fujimodStyle() && FM_FocalDisplay_owner() != FM_FOCAL_DISPLAY_STOCK;
}
