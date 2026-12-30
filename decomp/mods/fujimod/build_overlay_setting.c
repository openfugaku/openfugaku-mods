/* The saved BUILD OVERLAY preference and its Dev Tools menu item. The
 * drawing that honors the preference is build_overlay.c. */
#include "fm_action_declare.h"
#include "fm_dev_tools.h"
#include "fm_event.h"
#include "fm_menu_declare.h"
#include "fm_quick_start.h"
#include "fm_screen_note.h"
#include "fm_settings_dev_tools.h"
#include "x70_settings.h"
#if FM_BUILD_OVERLAY_DEFAULT
#include "build_overlay_saved.h"
#endif

/* Saved preference, shared by settings, menu and render tasks. */
volatile int build_overlay_enabled = FM_BUILD_OVERLAY_DEFAULT;
static char build_overlay_settings_buffer[128];

/* The section also holds the OVERLAY RENDERING row's value (lib/screen-cache). */
static int overlay_settings_decode(const char *text, int length)
{
    struct FM_DevToolsSaved saved;
    if (!FM_DevToolsDecode(text, (size_t)length, &saved)) return -22;
    build_overlay_enabled = saved.build_overlay
#if FM_BUILD_OVERLAY_DEFAULT
        || !overlay_saved(text, length)
#endif
        ;
    FM_ScreenNote_setRendering(saved.overlay_rendering);
    return 1;
}

static int overlay_settings_encode(struct x70_json_writer *writer)
{
    struct FM_DevToolsSaved saved = {build_overlay_enabled != 0, FM_ScreenNote_rendering()};
    return FM_DevToolsEncode(&saved, FM_BUILD_OVERLAY_DEFAULT, writer);
}

static void overlay_settings_applied(int status)
{
    if (status > 0) FM_ScreenNote_changed();
}

static FM_NATIVE_SETTINGS_SHARED struct x70_settings_file build_overlay_settings =
    X70_SETTINGS_SECTION("dev_tools", overlay_settings_decode, overlay_settings_encode,
                         build_overlay_settings_buffer, sizeof build_overlay_settings_buffer,
                         overlay_settings_applied);

/* The OVERLAY RENDERING row was changed. */
void fujimod_overlay_preference_changed(void)
{
    FM_NativeSettingsRequestSave(&build_overlay_settings, 0);
}

static const struct FM_ActionChoiceDeclaration overlay_choices[] = {{"OFF", 0}, {"ON", 1}};
static void overlay_changed(uint32_t item, int value)
{
    (void)item;
    (void)value;
    FM_ScreenNote_chosen();
}
FM_ACTION(build_overlay, .label = "BUILD OVERLAY", .value = &build_overlay_enabled,
          FM_CHOICES(overlay_choices), .changed = overlay_changed, .settings = &build_overlay_settings,
          .assign = FM_ASSIGN_WORDED);
FM_MENU(build_overlay, VALUE(build_overlay));
/* ORDER 2 is the row's old key on the DEVTOOLS page. */
FM_MENU_ATTACH(build_overlay, IN(dev_tools), ORDER(2));

static void fujimod_settings_boot(void)
{
    x70_settings_start(&build_overlay_settings, 300);
}
FM_ON(FM_BootBackground, fujimod_settings_boot);
