#ifndef FOCALIZED_APPEARANCE_STYLE_H
#define FOCALIZED_APPEARANCE_STYLE_H

#include "focal_components.h"
#include "focal_theme_x100vi_style.h"

/* The same declarations initialize immutable themes and adjusted themes. */
#define FOCALIZED_GROUPED_PAGE ((Clay_Color){8, 8, 8, 255})
#define FOCALIZED_GROUPED_GROUP ((Clay_Color){22, 22, 22, 255})
enum { FOCALIZED_GROUPED_MARGIN = 0, FOCALIZED_GROUPED_GAP = 18 };
#define FOCALIZED_GROUPED_MENU_FIELDS \
    .heading = {150, 150, 150, 255}, \
    .disclosure = {235, 235, 235, 255}, \
    .title = { \
        .background = {20, 20, 20, 255}, \
        .divider = {72, 72, 76, 255}, \
        .shadow = {.color = {0, 0, 0, 255}, .radius = 16, .offset_y = 4, .spread = 2}, \
    }, \
    .heading_height = 49, .first_heading_inset = 10,

#define FOCALIZED_GROUPED_MENU_X100VI { \
    .group = FOCAL_X100VI_GROUP_STYLE(8, 8, 8, 255, 22, 22, 22, 255, \
        FOCALIZED_GROUPED_MARGIN, FOCALIZED_GROUPED_GAP, FOCAL_X100VI_TEXT_SIZE), \
    FOCALIZED_GROUPED_MENU_FIELDS \
}

/* Base appearance shared by the camera and the component preview. */
static inline struct Focal_GroupedMenuStyle Focalized_groupedMenuStyle(
    const struct Focal_Theme *theme)
{
    struct Focal_GroupedMenuStyle style = {
        .group = theme->group,
        FOCALIZED_GROUPED_MENU_FIELDS
    };
    style.group.page = FOCALIZED_GROUPED_PAGE;
    style.group.group = FOCALIZED_GROUPED_GROUP;
    style.group.hairline = FOCAL_X100VI_GROUP_HAIRLINE;
    style.group.shadow = FOCAL_X100VI_GROUP_SHADOW;
    style.group.focus = theme->focus_bar;
    style.group.margin = FOCALIZED_GROUPED_MARGIN;
    style.group.group_gap = FOCALIZED_GROUPED_GAP;
    style.group.label_size = theme->text_size;
    return style;
}

/* heading_height already includes the first heading's top inset. Later
 * headings replace that inset with the space between groups. */
static inline unsigned short Focalized_groupedHeadingGap(const struct Focal_GroupedMenuStyle *style)
{
    return style->group.group_gap - style->first_heading_inset;
}

static inline float Focalized_groupedMenuPitch(const struct Focal_Theme *theme, float screen_height)
{
    const float height = screen_height - theme->title_height;
    return theme->rows_per_page > 0.0f && height > 0.0f ?
        (float)(unsigned int)(height / theme->rows_per_page + 0.5f) : 0.0f;
}

#endif
