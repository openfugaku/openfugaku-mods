/* A look over the app's base theme, with the color settings of FUJIMOD SET-UP on top. */
#include "look.h"

#include "appearance_colors.h"

void FM_Look_build(struct Focal_Theme *theme, const struct look_key *key)
{
    const struct Focalized_ColorSettings colors = {key->rec, key->setup, key->play, key->background};
    *theme = FM_Look_base ? *FM_Look_base() : Focal_Theme_x100vi;
    Focal_Look_apply(theme, (unsigned int)key->theme, (unsigned int)key->size,
                     (enum Focal_LookPlace)key->place);
    Focalized_applyColors(theme, theme, &colors);
    /* Grays that only the looks draw with. */
    theme->focus_bar = Focalized_tint(theme->focus_bar, key->background);
    if (theme->q_tile_flat) {
        theme->q_tile_focus = Focalized_tint(theme->q_tile_focus, key->background);
        theme->q_tile_edge = Focalized_tint(theme->q_tile_edge, key->background);
    }
    theme->title_divider = Focalized_tint(theme->title_divider, key->background);
    theme->grouped_menu.heading_background = Focalized_tint(theme->grouped_menu.heading_background, key->background);
}

void (*const FM_Look_builder)(struct Focal_Theme *, const struct look_key *) = FM_Look_build;
