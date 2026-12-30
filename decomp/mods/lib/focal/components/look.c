/* The looks as data: one row per theme, one per text size (focal_look.h). A
 * new theme is one more row of `themes`. */
#include "focal_look.h"

#define INK(r, g, b) {r, g, b, 255}

struct look_colors {
    /* Page, the frame around a menu's list, row face, focused row. */
    Clay_Color page, frame, face, focus, hairline, shadow, section;
    /* Zero alpha draws a value in its row's ink. */
    Clay_Color text, value, muted, disabled, disclosure, title, tab;
    Clay_Color popup, popup_border, popup_line;
    /* A Q tile over the live view. */
    Clay_Color tile, tile_focus, tile_edge;
    Clay_Color red, green, blue;
    /* The line under a title; zero alpha draws none. No look has the X70 title's
     * shadow (theme->menu_title): the frame's own gray sets the title apart. */
    Clay_Color title_line;
    /* An outlined key cap; zero alpha keeps the filled cap. */
    Clay_Color key_border;
    unsigned char scrim, flat, spacing;
};

static const struct look_colors themes[FOCAL_LOOK_THEMES] = {
    [FOCAL_LOOK_DEFAULT] = {
        .page = INK(20, 20, 20), .frame = INK(30, 30, 32), .face = INK(25, 25, 25), .focus = INK(58, 58, 60),
        .hairline = INK(40, 40, 40), .shadow = INK(0, 0, 0), .section = {0},
        .text = INK(255, 255, 255), .value = INK(176, 176, 180), .muted = INK(144, 144, 150),
        .disabled = INK(120, 120, 122), .disclosure = INK(235, 235, 235), .title = INK(180, 180, 180), .title_line = {0},
        .tab = INK(160, 160, 160),
        .popup = INK(30, 30, 32), .popup_border = INK(62, 62, 66), .popup_line = INK(50, 50, 53),
        .tile = INK(54, 54, 58), .tile_focus = INK(104, 104, 108), .tile_edge = INK(0, 0, 0),
        .red = INK(185, 16, 0), .green = INK(0, 140, 50), .blue = INK(0, 104, 216),
        .scrim = 25,
    },
    [FOCAL_LOOK_FUJI_DARK] = {
        .page = INK(0, 0, 0), .frame = INK(24, 24, 26), .face = INK(0, 0, 0), .focus = INK(58, 58, 60),
        .hairline = INK(52, 53, 56), .shadow = INK(0, 0, 0), .section = INK(20, 20, 22),
        .text = INK(245, 245, 245), .value = {0}, .muted = INK(166, 169, 174),
        .disabled = INK(112, 112, 114), .disclosure = INK(245, 245, 245), .title = INK(166, 169, 174), .title_line = INK(52, 53, 56),
        .tab = INK(160, 162, 166),
        .popup = INK(14, 14, 15), .popup_border = INK(78, 80, 84), .popup_line = INK(52, 53, 56),
        .tile = INK(0, 0, 0), .tile_focus = INK(58, 58, 60), .tile_edge = INK(78, 80, 84),
        .red = INK(226, 24, 32), .green = INK(20, 176, 74), .blue = INK(24, 124, 240),
        .key_border = INK(150, 152, 156), .scrim = 120, .flat = 1, .spacing = 1,
    },
};

struct look_size {
    /* List text of a theme set solid and of a letter-spaced one; the same for a drawer. */
    unsigned char text, spaced, drawer, drawer_spaced;
    unsigned char disclosure, title, page, total, section, detail, name, description, key;
    /* The widest value; 0 keeps the row model's own bound. */
    unsigned short value_width;
    unsigned short row_height, overlay;
    float rows_per_page;
};

static const struct look_size sizes[FOCAL_LOOK_SIZES] = {
    [FOCAL_LOOK_SMALL] = {24, 24, 22, 22, 18, 21, 24, 17, 18, 19, 24, 19, 18, 300, 48, 100, 9.0f},
    [FOCAL_LOOK_NORMAL] = {32, 30, 26, 24, 22, 23, 28, 19, 20, 22, 27, 21, 21, 260, 58, 100, 7.5f},
    [FOCAL_LOOK_LARGE] = {35, 35, 28, 26, 24, 24, 31, 21, 24, 23, 29, 22, 21, 0, 58, 120, 7.5f},
};

static void group_look(struct Focal_GroupStyle *group, const struct look_colors *c,
                       const struct look_size *s, unsigned int text)
{
    group->page = c->page;
    group->group = c->face;
    group->hairline = c->hairline;
    group->shadow = c->shadow;
    group->focus = c->focus;
    group->secondary = c->muted;
    group->dim = c->disabled;
    group->flat = c->flat;
    group->label_size = (unsigned short)text;
    group->section_size = s->section;
    group->detail_size = s->detail;
    group->row_height = s->row_height;
}

void Focal_Look_apply(struct Focal_Theme *theme, unsigned int look, unsigned int size,
                      enum Focal_LookPlace place)
{
    const struct look_colors *c = &themes[look < FOCAL_LOOK_THEMES ? look : FOCAL_LOOK_DEFAULT];
    const struct look_size *s = &sizes[size < FOCAL_LOOK_SIZES ? size : FOCAL_LOOK_NORMAL];
    const int drawer = place == FOCAL_LOOK_DRAWER;
    const unsigned int text = drawer ? c->spacing ? s->drawer_spaced : s->drawer :
        c->spacing ? s->spaced : s->text;
    /* A frame stands out from a black page only around a menu's list. */
    const Clay_Color title = place != FOCAL_LOOK_MENU && c->flat ? c->page : c->frame;

    theme->background = c->page;
    theme->title_background = title;
    theme->title_text = c->title;
    theme->title_divider = c->title_line;
    theme->separator = c->flat ? c->hairline : theme->separator;
    theme->rail = c->flat ? c->frame : theme->rail;
    theme->tab_ink = c->tab;
    theme->text = c->text;
    /* The open one of several pages: a filled white button. */
    theme->row_selected = (Clay_Color)INK(230, 230, 230);
    theme->text_selected = (Clay_Color)INK(8, 8, 9);
    theme->text_disabled = c->disabled;
    theme->value_ink = c->value;
    theme->disclosure = c->disclosure;
    theme->focus_bar = c->focus;
    theme->popup_background = c->popup;
    theme->popup_border = c->popup_border;
    theme->popup_separator = c->popup_line;
    theme->popup_scrim.a = c->scrim;
    theme->q_tile_face = c->tile;
    theme->q_tile_focus = c->tile_focus;
    theme->q_tile_edge = c->tile_edge;
    theme->q_tile_flat = c->flat;
    theme->accent_red = c->red;
    theme->accent_green = c->green;
    theme->accent_blue = c->blue;
    if (c->key_border.a) {
        theme->key_action.key_border = c->key_border;
        theme->key_action.key_background = (Clay_Color){0};
        theme->key_action.key_text = c->text;
    }

    group_look(&theme->group, c, s, text);
    group_look(&theme->grouped_menu.group, c, s, text);
    theme->grouped_menu.heading = c->muted;
    theme->grouped_menu.heading_background = c->section;
    theme->grouped_menu.disclosure = c->disclosure;
    theme->grouped_menu.title.background = title;
    theme->grouped_menu.title.divider = theme->title_divider;

    theme->text_size = (unsigned short)text;
    theme->row_letter_spacing = c->spacing;
    theme->value_width_limit = drawer ? 0 : s->value_width;
    theme->disclosure_size = s->disclosure;
    theme->title_text_size = s->title;
    theme->title_page_size = s->page;
    theme->title_total_size = s->total;
    theme->title_tracking = 1;
    theme->popup_tag_size = s->detail;
    theme->picker.name_size = s->name;
    theme->picker.description_size = s->description;
    theme->key_action.text_size = s->key;
    theme->rows_per_page = s->rows_per_page;
    theme->overlay_percent = s->overlay;
    if (drawer) {
        theme->page_row_padding_left = 18;
        theme->icon_column_width = 36;
        theme->icon_vector_height = 24;
        theme->icon_vector_left = 0;
        theme->icon_size = 28;
        theme->disclosure_size = 20;
        theme->group.section_size = 16;
    }
}
