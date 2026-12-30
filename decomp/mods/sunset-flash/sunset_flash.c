/* SUNSET FLASH: with the flash up, the background is as dark as the scene's
 * harshest highlights need to keep their color, and the flash lights the people
 * in front of it at its metered exposure. BACKGROUND moves that a little darker
 * or lighter. Autofocus looks for faces, and Auto ISO keeps the shutter fast
 * enough for people. The owner's settings are not written. */
#include "fm_action_declare.h"
#include "fm_event.h"
#include "fm_exposure_flash_background.h"
#include "fm_features.h"
#include "fm_menu_declare.h"
#include "fm_settings_sunset_flash.h"
#include "x70_settings.h"

FM_FEATURE("SUNSET FLASH");
FM_NATIVE_SETTINGS_SHARED volatile int FM_SunsetFlash_on;
FM_NATIVE_SETTINGS_SHARED volatile int FM_SunsetFlash_level = FM_SUNSET_FLASH_LEVEL_DEFAULT;

#define ON_OPTIONS(X) \
    X("OFF", 0, "off", "OFF", 0) \
    X("ON", 1, "on", "ON", 0)
/* A level's key is its place, a third of a stop darker at each. AUTO is what the scene's highlights ask for. */
#define LEVEL_OPTIONS(X) \
    X("+2/3 EV", 0, "+2/3", "+2/3 EV", 0) \
    X("+1/3 EV", 1, "+1/3", "+1/3 EV", 0) \
    X("AUTO", 2, "auto", "AUTO", 0) \
    X("-1/3 EV", 3, "-1/3", "-1/3 EV", 0) \
    X("-2/3 EV", 4, "-2/3", "-2/3 EV", 0) \
    X("-1 EV", 5, "-1", "-1 EV", 0)
#define CHOICE(text, key, name, caption, help) {text, key, help, name},
static const struct FM_ActionChoiceDeclaration on_choices[] = {ON_OPTIONS(CHOICE)};
static const struct FM_ActionChoiceDeclaration level_choices[] = {LEVEL_OPTIONS(CHOICE)};
_Static_assert(sizeof level_choices / sizeof level_choices[0] == FM_SUNSET_FLASH_LEVELS, "one choice per saved level");

enum { SLOWEST_SHUTTER = 60 };   /* 1/60 s: people who stand still are sharp in the light the flash does not give */

static struct FM_FlashStill still(void)
{
    return (struct FM_FlashStill){.on = FM_SunsetFlash_on && !FM_FEATURE_HIDDEN(),
                                  .background = FM_SUNSET_FLASH_LEVEL_DEFAULT - FM_SunsetFlash_level,
                                  .slowest_shutter = SLOWEST_SHUTTER, .faces = true, .hold_highlights = true};
}

static void start(void) { FM_Exposure_setFlashBackgroundQuery(still); }
FM_ON(FM_BootScreenOn, start);

static int decode(const char *text, int length)
{
    struct FM_SunsetFlashSettings saved;
    if (!FM_SunsetFlashDecode(text, (size_t)length, &saved)) return -22;
    FM_SunsetFlash_on = saved.on;
    FM_SunsetFlash_level = saved.level;
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    const struct FM_SunsetFlashSettings current = {FM_SunsetFlash_on, FM_SunsetFlash_level};
    return FM_SunsetFlashEncode(&current, writer);
}

static char buffer[56];
FM_NATIVE_SETTINGS_SECTION(sunset_flash_settings, WHEN_READY, "sunset_flash",
                           decode, encode, buffer, sizeof buffer, 0);

static void changed(uint32_t item, int value)
{
    (void)item;
    (void)value;
    FM_Exposure_flashBackgroundChanged();
}

FM_ACTION(sunset_flash, .label = "SUNSET FLASH", .value = &FM_SunsetFlash_on,
          FM_CHOICES(on_choices), .changed = changed, .settings = &sunset_flash_settings);
FM_ACTION(sunset_flash_level, .label = "SUNSET FLASH BACKGROUND", .value = &FM_SunsetFlash_level,
          FM_CHOICES(level_choices), .changed = changed, .settings = &sunset_flash_settings);
FM_MENU(sunset_flash, VALUE(sunset_flash));
FM_MENU(sunset_flash_level, VALUE(sunset_flash_level));
/* Bodies without PHOTOMETRY in the menu, such as the X20, have no place for the rows. */
FM_MENU_ATTACH(sunset_flash, OPTIONAL(AFTER(shooting.photometry)), ORDER(10));
FM_MENU_ATTACH(sunset_flash_level, OPTIONAL(AFTER(shooting.photometry)), ORDER(11));
