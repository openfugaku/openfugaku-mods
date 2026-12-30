/* DATE STAMP for X70 1.10: a point-and-shoot style date imprinted in the
 * corner of still JPEGs. A DATE STAMP page on the FILM EFFECTS page holds ON,
 * STYLE, FORMAT and CORNER; the camera clock supplies the date.
 *
 * The pass is lib/still-passes' stamp pass, ordered after every other pass
 * (halation, light leaks, borders), so the digits sit on top of grain and
 * every decoration. It draws seven-segment digits into the developed plane
 * (stamp.c: JPEG only, the RAF's sensor data is never touched). Custom
 * settings carry the rows only when SETTING CONTROL says so; it starts
 * GLOBAL. OFF returns before the clock or the plane is read. */
#include "fm_event.h"
#include "fm_action_declare.h"
#include "fm_still_effect_availability.h"
#include "fm_menu_declare.h"
#include "fm_features.h"
#include "x70mod.h"
#include "api.h"
#include "x70_menu.h"
#include "fm_still_exr2.h"
#include "x70_still_passes.h"
#include "fm_look_order.h"
#include "drivers/rtc/calendar_context.h"
#include "pass.h"
#include "film_effects.h"
#include "fm_custom_setting.h"
#include "fm_picture_effects.h"

/* FILM BORDERS > NEGATIVE (film-borders, optional) negates the plane earlier
 * in the chain. When it negated this capture's plane, the imprint is drawn in
 * the negative's own colors: a date back exposes the film, so the stamp
 * inverts back to its style's colors with the picture. */
extern unsigned int negative_last_status __attribute__((weak));
#define NEGATIVE_WITH_CORE1 0       /* negative_last_status: the plane was negated */
#define NEGATIVE_CPU0_ALONE 3
#define NEGATIVE_CANCELED_CORE1 4

bool FM_DateStampOnNegative(void)
{
    unsigned int status;
    if (!&negative_last_status)
        return false;
    status = negative_last_status;
    return status == NEGATIVE_WITH_CORE1 || status == NEGATIVE_CPU0_ALONE || status == NEGATIVE_CANCELED_CORE1;
}
void calendar_read_wrapper(struct calendar_fields *fields);

X70_SHARED volatile int date_stamp_on, date_stamp_style, date_stamp_format, date_stamp_corner;

/* Last shot, for tests: status 0 drawn, 1 geometry refused, 2 clock invalid,
 * 3 plane unusable, 6 the plane already carries this capture's stamp. */
X70_SHARED volatile unsigned int date_stamp_shots, date_stamp_last_status;
X70_SHARED struct stamp_box date_stamp_last_box;

#include "settings.h"

/* ---- Menu: FILM EFFECTS > DATE STAMP > ON, STYLE, FORMAT, CORNER. ---- */

static const struct FM_ActionChoiceDeclaration on_choices[] = {{"OFF", 0}, {"ON", 1}};
static const struct FM_ActionChoiceDeclaration style_choices[] = {
    {"ORANGE LED", STAMP_ORANGE_LED}, {"WHITE", STAMP_WHITE}, {"YELLOW", STAMP_YELLOW}
};
static const struct FM_ActionChoiceDeclaration format_choices[] = {
    {"'YY MM DD", STAMP_YMD}, {"DD MM 'YY", STAMP_DMY}, {"MM DD 'YY", STAMP_MDY}, {"TIME", STAMP_TIME}
};
static const struct FM_ActionChoiceDeclaration corner_choices[] = {
    {"BOTTOM RIGHT", STAMP_RIGHT}, {"BOTTOM LEFT", STAMP_LEFT}
};

void DateStamp_pageText(struct FM_Text *out)
{
    FilmEffects_text(out, date_stamp_on ? "ON" : "OFF");
}

FM_STILL_EFFECT_ACTION_ENABLED(DateStamp_stillEffectEnabled,
                              FM_StillEffectMode_RAW_ONLY | FM_StillEffectMode_HEIF)
FM_STILL_EFFECT_MENU_STATUS(DateStamp_pageStatus,
                            FM_StillEffectMode_RAW_ONLY | FM_StillEffectMode_HEIF)

FM_ACTION(date_stamp_on, .label = "STAMP", .value = &date_stamp_on,
          .enabled = DateStamp_stillEffectEnabled,
          FM_CHOICES(on_choices), .settings = &date_stamp_settings);
FM_ACTION(date_stamp_style, .label = "STYLE", .value = &date_stamp_style,
          .enabled = DateStamp_stillEffectEnabled,
          FM_CHOICES(style_choices), .settings = &date_stamp_settings);
FM_ACTION(date_stamp_format, .label = "FORMAT", .value = &date_stamp_format,
          .enabled = DateStamp_stillEffectEnabled,
          FM_CHOICES(format_choices), .settings = &date_stamp_settings);
FM_ACTION(date_stamp_corner, .label = "CORNER", .value = &date_stamp_corner,
          .enabled = DateStamp_stillEffectEnabled,
          FM_CHOICES(corner_choices), .settings = &date_stamp_settings);

FM_MENU(date_stamp, PAGE("DATE STAMP", TEXT(DateStamp_pageText), STATUS(DateStamp_pageStatus)));
FM_MENU_ATTACH(date_stamp, IN(film_effects), ORDER(14));
FM_MENU(date_stamp_on, VALUE(date_stamp_on));
FM_MENU_ATTACH(date_stamp_on, IN(date_stamp), ORDER(10));
FM_MENU(date_stamp_style, VALUE(date_stamp_style));
FM_MENU_ATTACH(date_stamp_style, IN(date_stamp), ORDER(11));
FM_MENU(date_stamp_format, VALUE(date_stamp_format));
FM_MENU_ATTACH(date_stamp_format, IN(date_stamp), ORDER(12));
FM_MENU(date_stamp_corner, VALUE(date_stamp_corner));
FM_MENU_ATTACH(date_stamp_corner, IN(date_stamp), ORDER(13));

/* DATE STAMP as a custom setting (lib/custom-settings): STAMP, STYLE, FORMAT
 * and CORNER as the menu's indices. SETTING CONTROL starts it GLOBAL. */
static const char *const custom_switch[] = {"OFF", "ON"};
static const char *const custom_styles[] = {"ORANGE LED", "WHITE", "YELLOW"};
static const char *const custom_formats[] = {"'YY MM DD", "DD MM 'YY", "MM DD 'YY", "TIME"};
static const char *const custom_corners[] = {"BOTTOM RIGHT", "BOTTOM LEFT"};
/* The records the build wrote for the rows. */
extern const struct x70_menu_item date_stamp_on_item, date_stamp_style_item, date_stamp_format_item,
    date_stamp_corner_item;
static const struct FM_CustomValue custom_values[] = {
    {"DATE STAMP", "DATE STAMP", custom_switch, &date_stamp_on_item, "date_stamp_on"},
    {"DATE STAMP STYLE", "STAMP STYLE", custom_styles, &date_stamp_style_item, "date_stamp_style"},
    {"DATE STAMP FORMAT", "STAMP FORMAT", custom_formats, &date_stamp_format_item,
     "date_stamp_format"},
    {"DATE STAMP CORNER", "STAMP CORNER", custom_corners, &date_stamp_corner_item,
     "date_stamp_corner"},
};
FM_CUSTOM_SETTING(date_stamp) = {.values = custom_values, .current = custom_current, .apply = custom_apply};

/* ---- The shot. ---- */

/* A combined photo's own time, in place of the camera's clock. */
static struct stamp_clock finish_clock;
static bool finishing;

void FM_DateStampReadClock(struct stamp_clock *clock)
{
    if (finishing) {
        *clock = finish_clock;
        return;
    }
    struct calendar_fields now = {0};
    calendar_read_wrapper(&now);
    *clock = (struct stamp_clock){now.year, now.month, now.day, now.hour, now.minute};
}

static const void *latch(const FM_StillShot *shot)
{
    static int settings;
    finishing = false;
    if (shot->encoded_again && date_stamp_on == 1)
        date_stamp_last_status = 6;
    settings = FM_DateStampValue(shot->origin);
    return settings ? &settings : NULL;
}

static void answer_effects(const struct FM_PictureEffectsAsked *asked)
{
    int value = FM_FEATURE_HIDDEN() ? 0 : FM_DateStampValue(FM_STILL_CAPTURE);
    if (value > 0)
        *asked->settings |= (unsigned int)value << FM_PICTURE_EFFECTS_STAMP;
}
FM_ON(FM_PictureEffectsAsked, answer_effects);

static const void *finish(const struct FM_PictureEffectsFinish *photo)
{
    static int settings;
    settings = (int)FM_PictureEffects_field(photo->settings, FM_PICTURE_EFFECTS_STAMP, 6);
    finishing = true;
    finish_clock = (struct stamp_clock){(unsigned char)(photo->taken->year % 100u), photo->taken->month, photo->taken->day, photo->taken->hour,
                                  photo->taken->minute};
    return settings ? &settings : NULL;
}

FM_STILL_PASS(stamp, FM_FEATURE_KEY, FM_LOOK_STAMP, .pass = &FM_DateStampPass, .latch = latch, .combined = finish);

FM_FEATURE("DATE STAMP");
