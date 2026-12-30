#include "../../targets/xt20-211.h"
/* THEME and TEXT SIZE over the X-T20's base theme: the values of each look,
 * and an address that changes exactly when the look does. */
#include "../xpp/theme.h"
#include "../look.h"
#include "fujimod_setup_appearance.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

volatile int fujimod_setup_appearance_rec;
volatile int fujimod_setup_appearance_setup = FUJIMOD_SETUP_APPEARANCE_SETUP_DEFAULT;
volatile int fujimod_setup_appearance_play = FUJIMOD_SETUP_APPEARANCE_PLAY_DEFAULT;
volatile int fujimod_setup_appearance_background = FUJIMOD_SETUP_APPEARANCE_GRAY;
volatile int fujimod_setup_appearance_theme;
volatile int fujimod_setup_appearance_text_size = FOCAL_LOOK_NORMAL;

const struct Focal_Theme *FM_Look_base(void) { return &xpp_focal_theme; }

static int is(Clay_Color c, int r, int g, int b) { return c.r == r && c.g == g && c.b == b && c.a == 255; }
static int pitch(const struct Focal_Theme *t) { return (int)Focalized_groupedMenuPitch(t, 480); }

static const struct Focal_Theme *look(int theme, int size, enum Focal_LookPlace place)
{
    fujimod_setup_appearance_theme = theme;
    fujimod_setup_appearance_text_size = size;
    return FM_Look_theme(place);
}

int main(void)
{
    static const int text[2][3] = {{24, 32, 35}, {24, 30, 35}}, drawer[2][3] = {{22, 26, 28}, {22, 24, 26}};
    for (int theme = 0; theme < 2; ++theme) for (int size = 0; size < 3; ++size) {
        const struct Focal_Theme *t = look(theme, size, FOCAL_LOOK_MENU);
        assert(t->text_size == text[theme][size] && t->grouped_menu.group.label_size == text[theme][size]);
        assert(pitch(t) == (size == FOCAL_LOOK_SMALL ? 48 : 58));
        assert((int)Focal_Row_height(t, 480) == (size == FOCAL_LOOK_SMALL ? 48 : 57));
        /* What belongs to the body stays the body's. */
        assert(t->assets == xpp_focal_theme.assets && t->title_height == xpp_focal_theme.title_height);
        assert(t->menu_rail_slots == 7 && t->list_left == xpp_focal_theme.list_left);
        assert(look(theme, size, FOCAL_LOOK_DRAWER)->text_size == drawer[theme][size]);
    }

    const struct Focal_Theme *t = look(FOCAL_LOOK_DEFAULT, FOCAL_LOOK_NORMAL, FOCAL_LOOK_MENU);
    assert(is(t->value_ink, 176, 176, 180) && is(t->focus_bar, 58, 58, 60) && !t->row_letter_spacing);
    assert(is(t->accent_red, 185, 16, 0) && is(t->accent_green, 0, 140, 50) && !t->title_divider.a);
    assert(!t->group.flat && t->key_action.key_background.a && !t->key_action.key_border.a);

    assert(is(t->q_tile_face, 54, 54, 58) && is(t->q_tile_focus, 104, 104, 108) && !t->q_tile_flat);

    const struct Focal_Theme *dark = look(FOCAL_LOOK_FUJI_DARK, FOCAL_LOOK_NORMAL, FOCAL_LOOK_MENU);
    assert(dark != t);
    assert(is(dark->background, 0, 0, 0) && is(dark->grouped_menu.group.group, 0, 0, 0));
    assert(is(dark->rail, 24, 24, 26) && is(dark->title_background, 24, 24, 26));
    assert(is(dark->grouped_menu.group.hairline, 52, 53, 56) && is(dark->grouped_menu.heading_background, 20, 20, 22));
    assert(is(dark->text, 245, 245, 245) && !dark->value_ink.a && dark->row_letter_spacing == 1);
    assert(is(dark->accent_red, 226, 24, 32) && is(dark->accent_green, 20, 176, 74));
    assert(is(dark->q_tile_face, 0, 0, 0) && is(dark->q_tile_edge, 78, 80, 84) && dark->q_tile_flat);
    assert(dark->group.flat && !dark->key_action.key_background.a && dark->key_action.key_border.a);
    /* The same look answers with the same address; playback's title is the page's black. */
    assert(FM_Look_theme(FOCAL_LOOK_MENU) == dark);
    assert(is(FM_Look_theme(FOCAL_LOOK_PLAYBACK)->title_background, 0, 0, 0));

    /* A color setting that was changed wins over the theme's accent; a tint keeps black black. */
    fujimod_setup_appearance_rec = 2;
    fujimod_setup_appearance_background = 4;
    t = FM_Look_theme(FOCAL_LOOK_MENU);
    assert(is(t->accent_red, 214, 160, 0) && is(t->accent_green, 20, 176, 74) && is(t->background, 0, 0, 0));
    assert(!is(t->rail, 24, 24, 26));
    /* Every gray a body tints, tinted here too: the unfocused row, headings and arrows with it. */
    const Clay_Color tinted[] = {t->row_selected_unfocused, t->grouped_menu.heading, t->grouped_menu.disclosure,
                                 t->disclosure, t->title_divider, t->focus_bar, t->group.hairline};
    for (unsigned int i = 0; i < sizeof tinted / sizeof tinted[0]; ++i)
        assert(tinted[i].r != tinted[i].b && tinted[i].a == 255);
    assert(!is(t->q_tile_focus, 58, 58, 60) && !is(t->q_tile_edge, 78, 80, 84) && is(t->q_tile_face, 0, 0, 0));
    fujimod_setup_appearance_rec = 0;
    fujimod_setup_appearance_background = FUJIMOD_SETUP_APPEARANCE_GRAY;

    /* Values from a newer file read as the first theme at the normal size. */
    t = look(9, 9, FOCAL_LOOK_MENU);
    assert(t->text_size == 32 && is(t->accent_red, 185, 16, 0) && FM_Look_size() == FOCAL_LOOK_NORMAL);
    puts("XT20 looks match");
    return 0;
}
