/* NEGATIVE: still JPEGs as an unconverted C-41 color negative scan, the
 * picture inverted on an orange-masked base with negative film's low-contrast
 * density curve (lib/film-negative). Inverting it the standard way (sample the
 * base, divide it out, invert, auto levels per channel, as Negative Lab Pro or
 * darktable's negadoctor do) gives back the positive.
 *
 * It is the first thing FILM BORDERS' pass does (pass.c), so the negative
 * carries every earlier effect, whether BORDERS is ON or OFF, and the frame is
 * drawn in the negative's colors: the 35MM NEGATIVE rebate becomes the clear
 * film base, as on a real strip. Design: README.md. */
#include "negative.h"

#if FM_STILL_HAS_NEGATIVE
#include "fm_action_declare.h"
#include "fm_custom_setting.h"
#include <string.h>
#include "fm_menu_declare.h"
#include "fm_still_effect_availability.h"
#include "negative_settings.h"
#include "words.h"

FM_STILL_EFFECT_ACTION_ENABLED(Negative_enabled, FM_StillEffectMode_RAW_ONLY | FM_StillEffectMode_HEIF)

#if FM_FILM_EFFECTS_RECORDS
extern const struct x70_menu_item negative_item;
#endif

static const struct FM_ActionChoiceDeclaration negative_choices[] = {{"OFF", 0}, {"ON", 1}};
static void changed(uint32_t item, int value)
{
    (void)item;
    (void)value;
    FilmEffects_changed(FM_FILM_EFFECTS_RECORD(negative));
}
FM_ACTION(negative, .label = NEGATIVE_WORD, .value = &negative_enabled,
          .enabled = Negative_enabled, .assign = FM_FILM_EFFECTS_ASSIGN,
          FM_CHOICES(negative_choices), .changed = changed, .settings = &negative_settings);
FM_MENU(negative, VALUE(negative));
FM_MENU_ATTACH(negative, IN(FM_FILM_EFFECTS_HOME), ORDER(NEGATIVE_ORDER));

static int custom_current(int *values)
{
    const int enabled = negative_enabled;
    if (enabled < 0 || enabled > 1)
        return 0;
    values[0] = enabled;
    return 1;
}

static void custom_apply(const int *values, int persist)
{
    negative_enabled = values[0];
    if (persist)
        FM_NativeSettingsRequestSave(&negative_settings, 0);
    else
        FM_NativeSettingsPublish(&negative_settings);
}

static const char *const mode_words[] = {"OFF", "ON"};
static const struct FM_CustomValue custom_values[] = {
    {"NEGATIVE", "NEGATIVE", mode_words, FM_FILM_EFFECTS_RECORD(negative), "negative"},
};
FM_CUSTOM_SETTING(negative) = {.values = custom_values, .current = custom_current, .apply = custom_apply};
#endif
