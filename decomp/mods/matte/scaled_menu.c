/* MATTE's page where a still is scaled down inside its own memory, called PHOTO BORDER. BORDER SIZE holds OFF, so the page
 * needs no ON/OFF row. With SHRINK TO FIT OFF the border goes around the photo. */
#include "fm_menu_declare.h"
#include "x70_settings.h"
#include "matte_mod.h"

#if FM_PICTURE_CANVAS_SCALES
#include "fm_aspect_presets.h"
#include "matte_menu.h"

#define PERCENT(number) {#number "%", number, 0, #number "_percent"}
static const struct FM_ActionChoiceDeclaration sizes[] = {
    {"OFF", 0, 0, "off"},
    PERCENT(1), PERCENT(2), PERCENT(3), PERCENT(4), PERCENT(5),
    PERCENT(6), PERCENT(7), PERCENT(8), PERCENT(9), PERCENT(10),
    PERCENT(11), PERCENT(12), PERCENT(13), PERCENT(14), PERCENT(15),
    PERCENT(16), PERCENT(17), PERCENT(18), PERCENT(19), PERCENT(20),
    PERCENT(21), PERCENT(22), PERCENT(23), PERCENT(24), PERCENT(25),
};
_Static_assert(sizeof sizes / sizeof *sizes == MATTE_BORDER_PERCENTS + 1, "OFF and every percent");

static int sizeRead(uint32_t item)
{
    (void)item;
    return Matte_enabled ? Matte_borderSetting - MATTE_BORDER_PERCENT : 0;
}

static enum FM_Result sizeWrite(uint32_t item, int value)
{
    (void)item;
    if (value < 0 || value > MATTE_BORDER_PERCENTS) return FM_Result_REJECTED;
    if (value) Matte_borderSetting = MATTE_BORDER_PERCENT + value;
    Matte_enabled = value != 0;
    return FM_Result_DONE;
}

static const struct FM_ActionChoiceDeclaration modes[] = {{"OFF", 0, 0, "off"}, {"ON", 1, 0, "on"}};

/* A ratio's value holds its two numbers; the photo's own proportions and the equal border have none. */
#define RATIO(width, height) ((width) << 16 | (height))
#define RATIO_CHOICE(width, height, label, name, ...) {label, RATIO(width, height), 0, name},
static const struct FM_ActionChoiceDeclaration ratios[] = {
    {"SAME AS PHOTO", MATTE_RATIO_AS_PHOTO, 0, "photo"},
    {"EQUAL BORDER", MATTE_RATIO_EQUAL, 0, "equal"},
    FM_ASPECT_XP4(RATIO_CHOICE)
};

static int ratioRead(uint32_t item)
{
    (void)item;
    return Matte_ratioKind == MATTE_RATIO_FIXED ? RATIO(Matte_ratioWidth, Matte_ratioHeight) : Matte_ratioKind;
}

static enum FM_Result ratioWrite(uint32_t item, int value)
{
    const int fixed = value != MATTE_RATIO_AS_PHOTO && value != MATTE_RATIO_EQUAL;
    (void)item;
    if (fixed && (!(value >> 16) || !(value & 0xffff))) return FM_Result_REJECTED;
    Matte_ratioWidth = (unsigned short)(fixed ? value >> 16 : 0);
    Matte_ratioHeight = (unsigned short)(fixed ? value : 0);
    Matte_ratioKind = fixed ? MATTE_RATIO_FIXED : value;
    return FM_Result_DONE;
}

/* The page's row shows OFF or the color. */
void Matte_pageText(struct FM_Text *out)
{
    const char *text = FM_N("OFF");
    for (unsigned int i = 0; Matte_enabled && i < sizeof colors / sizeof *colors; ++i)
        if (colors[i].value == Matte_colorSetting) text = colors[i].caption;
    copyText(out->utf8, sizeof out->utf8, text);
}

FM_ACTION(photo_border_color, .label = "BORDER COLOR", .value = &Matte_colorSetting,
          FM_CHOICES(colors), .settings = &Matte_settings);
FM_ACTION(photo_border_size, .label = "BORDER SIZE", .read = sizeRead, .write = sizeWrite,
          FM_CHOICES(sizes), .settings = &Matte_settings);
FM_ACTION(photo_border_shrink, .label = "SHRINK TO FIT", .value = &Matte_shrinkSetting,
          FM_CHOICES(modes), .settings = &Matte_settings);
FM_ACTION(photo_border_ratio, .label = "BORDER ASPECT RATIO", .read = ratioRead, .write = ratioWrite,
          FM_CHOICES(ratios), .settings = &Matte_settings);

FM_MENU(photo_border, PAGE("PHOTO BORDER", TEXT(Matte_pageText)));
/* Right after IMAGE QUALITY, whose saved size it changes. */
FM_MENU_ATTACH(photo_border, AFTER(shooting.image_quality), ORDER(20));
FM_MENU(photo_border_color, VALUE(photo_border_color));
FM_MENU_ATTACH(photo_border_color, IN(photo_border), ORDER(10));
FM_MENU(photo_border_size, VALUE(photo_border_size));
FM_MENU_ATTACH(photo_border_size, IN(photo_border), ORDER(11));
FM_MENU(photo_border_shrink, VALUE(photo_border_shrink));
FM_MENU_ATTACH(photo_border_shrink, IN(photo_border), ORDER(12));
FM_MENU(photo_border_ratio, VALUE(photo_border_ratio));
FM_MENU_ATTACH(photo_border_ratio, IN(photo_border), ORDER(13));
#endif
