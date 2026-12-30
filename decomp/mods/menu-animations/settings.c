#include "x70mod.h"
#include "fm_features.h"
#include "settings.h"
#include "animations.generated.h"

/* Stock and FocalUI keep their normal transitions until the owner turns them off. The one exception is a body whose
 * target defines FOCAL_XT3_REDUCED_MOTION: its Focal lists land at once without this mod, so there the setting
 * starts OFF. tests/test_release_default.py names every such body. */
#if defined(FOCAL_XT3_REDUCED_MOTION) && FOCAL_XT3_REDUCED_MOTION
#define MENU_ANIMATIONS_START 0
/* What a section without `enabled` means, and the value a save leaves out: the body's start, not the schema's. */
static const settings_animations_t body_defaults = {.enabled = false};
#define SETTINGS_BASE (&body_defaults)
#else
#define MENU_ANIMATIONS_START 1
#define SETTINGS_BASE 0
#endif
X70_SHARED volatile int menu_animations_enabled = MENU_ANIMATIONS_START;

int FM_MenuAnimations_reduceMotion(void)
{
    /* A hidden feature leaves the body's own motion. */
    if (!MENU_ANIMATIONS_START && FM_FEATURE_HIDDEN()) return 1;
    return !menu_animations_enabled && !FM_FEATURE_HIDDEN();
}

static char animation_settings_buffer[128];
static int decode_animations(const char *text, int length)
{
    settings_animations_t value;
#if MENU_ANIMATIONS_START
    if (json_parse_settings_animations_with_len(text, length, &value)) return -22;
#else
    if (json_parse_settings_animations_onto(text, length, SETTINGS_BASE, &value)) return -22;
#endif
    menu_animations_enabled = value.enabled;
    return 1;
}
static int encode_animations(struct x70_json_writer *writer)
{
    settings_animations_t value;
    json_defaults_settings_animations(&value);
    value.enabled = menu_animations_enabled != 0;
    return json_emit_settings_animations(&value, SETTINGS_BASE, writer);
}
X70_SHARED struct x70_settings_file animation_settings =
    X70_SETTINGS_SECTION("animations", decode_animations, encode_animations,
                         animation_settings_buffer, sizeof animation_settings_buffer, 0);
