#ifndef FOCAL_THEME_X100VI_STYLE_H
#define FOCAL_THEME_X100VI_STYLE_H

#include "clay.h"

/* Shared immutable palette and group metrics for X100VI-derived themes. */
#define FOCAL_X100VI_TEXT_SIZE 35
#define FOCAL_X100VI_FOCUS ((Clay_Color){58, 58, 60, 255})
#define FOCAL_X100VI_FOCUS_RGBA 58, 58, 60, 255
#define FOCAL_X100VI_GROUP_HAIRLINE ((Clay_Color){40, 40, 40, 255})
#define FOCAL_X100VI_GROUP_HAIRLINE_RGBA 40, 40, 40, 255
#define FOCAL_X100VI_GROUP_SHADOW ((Clay_Color){0, 0, 0, 255})
#define FOCAL_X100VI_GROUP_SHADOW_RGBA 0, 0, 0, 255
#define FOCAL_X100VI_GROUP_STYLE(page_r, page_g, page_b, page_a, group_r, group_g, group_b, group_a, margin_, gap_, label_) \
{ \
        .page = {page_r, page_g, page_b, page_a}, .group = {group_r, group_g, group_b, group_a}, \
        .hairline = {FOCAL_X100VI_GROUP_HAIRLINE_RGBA}, .shadow = {FOCAL_X100VI_GROUP_SHADOW_RGBA}, \
        .focus = {FOCAL_X100VI_FOCUS_RGBA}, .secondary = {144, 144, 150, 255}, .dim = {92, 92, 96, 255}, \
        .swatch_border = {0, 0, 0, 255}, .swatch_highlight = {255, 255, 255, 90}, \
        .swatch_shade = {0, 0, 0, 77}, \
        .margin = margin_, .group_gap = gap_, .row_height = 58, .padding_left = 20, .padding_right = 20, \
        .disclosure_width = 44, .disclosure_right = 16, .line_gap = 12, \
        .label_size = label_, .title_size = 28, .detail_size = 23, .detail_line_height = 30, \
        .detail_gap = 8, .tall_padding_top = 14, .tall_padding_bottom = 16, \
        .section_size = 24, .section_padding_top = 6, .section_padding_bottom = 12, \
        .section_padding_left = 22, \
        .swatch_width = 160, .swatch_inset = 9, .corner_radius = 16, \
    }

#endif
