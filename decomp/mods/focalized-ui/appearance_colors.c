/* FujiMod's color settings in a Focal theme (appearance_colors.h). */
#include "appearance_colors.h"

#include "fujimod_setup_palette.h"

static unsigned char value(Clay_Color color)
{
    float v = color.r > color.g ? color.r : color.g;
    if (color.b > v) v = color.b;
    return (unsigned char)v;
}

Clay_Color Focalized_tint(Clay_Color gray, int background)
{
    if (background < 0) return gray;
    const struct FM_Rgb rgb = FM_Setup_tint(background, value(gray));
    return (Clay_Color){rgb.r, rgb.g, rgb.b, gray.a};
}

/* A chosen swatch is the accent, and its strip has the value of the base's. */
static void accent(Clay_Color *accent, Clay_Color *strip, Clay_Color base_accent, Clay_Color base_strip,
                   int chosen, int standard)
{
    *accent = base_accent;
    *strip = base_strip;
    if (chosen == standard) return;
    const struct FM_Rgb rgb = FM_Setup_swatch(chosen);
    *accent = (Clay_Color){rgb.r, rgb.g, rgb.b, base_accent.a};
    const float scale = (float)value(base_strip) / (float)value(*accent);
    *strip = (Clay_Color){rgb.r * scale, rgb.g * scale, rgb.b * scale, base_strip.a};
}

void Focalized_applyColors(struct Focal_Theme *theme, const struct Focal_Theme *base,
                           const struct Focalized_ColorSettings *chosen)
{
    const int hue = chosen->background;
    accent(&theme->accent_red, &theme->tab_strip_red, base->accent_red, base->tab_strip_red,
           chosen->rec, FUJIMOD_SETUP_APPEARANCE_REC_DEFAULT);
    accent(&theme->accent_blue, &theme->tab_strip_blue, base->accent_blue, base->tab_strip_blue,
           chosen->setup, FUJIMOD_SETUP_APPEARANCE_SETUP_DEFAULT);
    accent(&theme->accent_green, &theme->tab_strip_green, base->accent_green, base->tab_strip_green,
           chosen->play, FUJIMOD_SETUP_APPEARANCE_PLAY_DEFAULT);
    theme->background = Focalized_tint(base->background, hue);
    theme->rail = Focalized_tint(base->rail, hue);
    theme->rail_focused = Focalized_tint(base->rail_focused, hue);
    theme->separator = Focalized_tint(base->separator, hue);
    theme->row_selected_unfocused = Focalized_tint(base->row_selected_unfocused, hue);
    theme->title_background = Focalized_tint(base->title_background, hue);
    theme->popup_background = Focalized_tint(base->popup_background, hue);
    theme->popup_border = Focalized_tint(base->popup_border, hue);
    theme->popup_separator = Focalized_tint(base->popup_separator, hue);
    struct Focal_GroupedMenuStyle *menu = &theme->grouped_menu;
    menu->group.page = Focalized_tint(menu->group.page, hue);
    menu->group.group = Focalized_tint(menu->group.group, hue);
    menu->group.hairline = Focalized_tint(menu->group.hairline, hue);
    menu->group.focus = Focalized_tint(menu->group.focus, hue);
    menu->heading = Focalized_tint(menu->heading, hue);
    menu->disclosure = Focalized_tint(menu->disclosure, hue);
    menu->title.background = Focalized_tint(menu->title.background, hue);
    menu->title.divider = Focalized_tint(menu->title.divider, hue);
    if (hue == FUJIMOD_SETUP_APPEARANCE_BLACK) {
        const Clay_Color black = {0, 0, 0, 255};
        theme->background = theme->title_background = black;
        menu->group.page = menu->title.background = black;
    }
    theme->group.page = menu->group.page;
    theme->group.group = menu->group.group;
    theme->group.hairline = menu->group.hairline;
    theme->group.focus = menu->group.focus;
    theme->disclosure = menu->disclosure;
}
