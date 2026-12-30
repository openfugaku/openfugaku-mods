#ifndef FOCAL_COMPONENTS_H
#define FOCAL_COMPONENTS_H

#include "clay.h"
#include "Material.h"
#include "focal_layer_layout.h"
#include "focal_layout_text.h"
#include "focal_editor.h"
#include "focal_list_page.h"
#include "ChoiceStrip.h"
#include "ChangedDot.h"
#include "Dial.h"
#include "RowCard.h"
#include "Switch.h"

struct Focal_UI;

#define FOCAL_ROWS_SCROLLBAR_Z 37
#define FOCAL_POPUP_OUTSIDE_Z 38
#define FOCAL_POPUP_CONTENT_Z 40
#define FOCAL_POPUP_OPTIONS_Z 41
#define FOCAL_POPUP_ARROWS_Z 42
#define FOCAL_SCROLLBAR_Z 43
/* Floating icon pieces resolve after every content owner they attach to. */
#define FOCAL_ICON_SHADOW_Z 44
#define FOCAL_ICON_OUTLINE_Z 45
#define FOCAL_ICON_FOREGROUND_Z 46


enum Focal_FocusState {
    FOCAL_FOCUS_NONE,
    FOCAL_FOCUS_SELECTED,
    FOCAL_FOCUS_FOCUSED,
};

enum Focal_TitleAlignment {
    FOCAL_TITLE_ALIGN_LEFT,
    FOCAL_TITLE_ALIGN_CENTER,
};

/* A blurred silhouette under a vector icon. `spread` thickens the silhouette
 * by that many pixels before the blur, for icons that support outlines. */
struct Focal_VectorShadow {
    Clay_Color color;
    float radius, spread;
    int offset_y;
};

/* Shared cells for every key/action placement. */
struct Focal_KeyActionStyle {
    Clay_Color background, key_background, key_text;
    unsigned short left, picker_left, bottom, height, key_size, gap;
    unsigned short padding_left, padding_right, glyph_gap;
    unsigned short text_size;
    unsigned short label_size;
    /* A hint: its key cap, and the word after it. */
    unsigned short cap_height, cap_size, cap_padding, caption_size, caption_tracking;
    /* An outline around a key's cap, one pixel wide; zero alpha draws none. */
    Clay_Color key_border;
};

struct Focal_PickerStyle {
    unsigned short pitch, icon_height, symbol_width, symbol_height;
    unsigned short track_left, track_width, strip_width;
    Clay_Color name_background, name_text, strip_background, track_background, track_tick;
    unsigned short tick_width, tick_height, tick_inset, mark_height;
    unsigned short name_size, name_tracking, name_min_height;
    unsigned short name_padding_x, name_padding_y;
    unsigned short check_lane_width, card_max_width;
    unsigned short description_size, description_line_height, description_tracking;
    unsigned short description_padding_x, description_padding_y;
    unsigned char name_font, rail_font;
    Clay_Color rail_background, rail_choices, rail_title;
};

/* The live LCD slider: a track track_top below the title band, its rail
 * centered, limit marks rail_inset from the rail's ends and limit_gap from
 * the line between them; a + crosses the top mark. The knob travels the
 * track; the value badge follows it value_gap right of the track, at least
 * value_width wide and value_top below the title band. Taps and drags left of
 * touch_width reach the track. */
struct Focal_SliderStyle {
    Clay_Color rail, line, limit, knob, value_background, value_text;
    unsigned short track_top, track_width, track_length;
    unsigned short rail_width, rail_inset, limit_gap;
    unsigned short line_width, limit_length, limit_width, knob_height;
    unsigned short value_gap, value_top, value_width, value_height, value_size;
    unsigned short touch_width;
};

/* The WB SHIFT panel sits inset_right from the screen's edge, inset_top
 * below the title band: the stock map, then its caption. */
struct Focal_ShiftGridStyle {
    Clay_Color background, cursor;
    unsigned short inset_right, inset_top, width, height, caption_height;
    unsigned short cursor_size, cursor_border, text_size, tracking;
};

/* Field pages (editor.h). Sections start section_left in and end
 * section_right from the edge, headings heading_top below the title band;
 * a page without headings starts its field row line_left in and line_top
 * below the title. Field rows sit field_top below their headings; a
 * left-aligned section insets them by field_inset. section_gap separates
 * the divider from each section; the divider starts divider_top below the
 * headings' top. A field's unit follows it by unit_gap. The detail line sits
 * detail_top below the field row, detail_gap between its caption and value.
 * The wheel shows neighboring values wheel_near and wheel_far from the
 * focused field's center.
 *
 * A page of lists (Focal_EditorLists) gives every value list_pitch; a column of one field keeps
 * list_side free beside its box for the arrows, list_arrow wide, and a field among others takes its
 * widest value and list_padding at each side, list_pitch at least. */
struct Focal_ValueEditorStyle {
    unsigned short heading_top, heading_height, heading_gap;
    unsigned short heading_artwork_width, heading_artwork_text_size;
    unsigned short section_left, section_right, section_gap;
    unsigned short divider_width, divider_top, divider_height;
    unsigned short field_top, field_inset, unit_gap;
    unsigned short line_left, line_top, detail_top, detail_gap;
    unsigned short wheel_near, wheel_far;
    Clay_Color list_background, list_border, band_background, band_text;
    unsigned short list_pitch, list_side, list_padding, list_arrow;
    unsigned short head_height, band_height, band_padding, notice_height, notice_size;
};

/* Frame screens (frames.h), over the photo stock shows. The selection mark,
 * mark_size across with a mark_ring_width white ring, sits mark_inset_right
 * from the right edge and mark_top below the title band; a protected frame's
 * key, on a badge_size plate with badge_radius corners, sits badge_left in and
 * badge_top below the band. */
struct Focal_FramesStyle {
    Clay_Color ring, badge_background, badge_icon;
    unsigned short mark_size, mark_ring_width, mark_inset_right, mark_top, check_text_size;
    unsigned short badge_size, badge_radius, badge_left, badge_top, badge_icon_size;
};

/* Grouped rows (Group.h), after iOS's inset grouped lists with the X100VI
 * bevel: cards of rows margin in from the screen's edges, group_gap apart.
 * Each row is at least row_height tall: a 1 px hairline on top, a 2 px shadow
 * below and its face between them, focus colored when focused with the
 * accent stripe at its left. A row's label or title sits padding_left in; a
 * row that opens something keeps disclosure_width at its right for the
 * chevron, centered on its first line. Rows with a detail below take
 * tall_padding_top and tall_padding_bottom, the detail detail_gap under the
 * first line. A swatch is swatch_width wide and swatch_inset from the row's
 * top, right and bottom edges. */
struct Focal_GroupStyle {
    Clay_Color page, group, hairline, shadow, focus, secondary, dim;
    Clay_Color swatch_border, swatch_highlight, swatch_shade;
    unsigned short margin, group_gap, row_height, padding_left, padding_right;
    unsigned short disclosure_width, disclosure_right, line_gap;
    unsigned short label_size, title_size, detail_size, detail_line_height, detail_gap;
    unsigned short tall_padding_top, tall_padding_bottom;
    unsigned short section_size, section_padding_top, section_padding_bottom, section_padding_left;
    unsigned short swatch_width, swatch_inset, corner_radius;
    /* 1 draws rows flat: the hairline alone parts them, without the 2-pixel shadow below a face. */
    unsigned char flat;
};

struct Focal_MenuTitleStyle {
    Clay_Color background, divider;
    struct Focal_LayerShadow shadow;
};

struct Focal_GroupedMenuStyle {
    struct Focal_GroupStyle group;
    Clay_Color heading, disclosure;
    /* The band behind a section heading among the rows; zero alpha draws none. */
    Clay_Color heading_background;
    struct Focal_MenuTitleStyle title;
    unsigned short heading_height, first_heading_inset;
};

/* ChoiceStrip: one cell per option under a fixed center plate. Its artwork
 * cell is artwork_width by artwork_height, with artwork_padding around it;
 * captions have word_padding at each side. Cells are cell_gap apart. */
struct Focal_ChoiceStripStyle {
    Clay_Color selected_ink, other_ink;
    unsigned short cell_gap, word_padding;
    unsigned short artwork_padding, artwork_width, artwork_height;
    unsigned short plate_radius, plate_inset;
    unsigned short edge_fade;
    unsigned short settle_ms;
};

/* RowCard (RowCard.h): radius-cornered cards. A named row has a title line
 * named_header_height tall at name_top, its name at name_left in name_size
 * text and its trailing part trailing_right from the right, over a well
 * named_well_height tall. Chevrons are chevron_size square, chevron_inset
 * from the well's ends or title_chevron_inset from the title line's. */
struct Focal_RowCardStyle {
    unsigned short radius;
    unsigned short named_well_height, named_header_height;
    unsigned short name_left, name_top, name_size, name_gap;
    unsigned short trailing_right, trailing_top;
    unsigned short chevron_size, chevron_inset, title_chevron_inset;
};

/* Adjustment lists (AdjustmentList.h): a column width wide over live view,
 * a panel without blur, its edge a line at the right. Rows are the menu's
 * row height: an icon column icon_column wide (its icons icon_height
 * tall), then each row's control between lines line_top and line_bottom
 * from its edges and line_right from the column's. Scale rows are dials
 * (Dial.h). */
struct Focal_AdjustmentStyle {
    Clay_Color icon, icon_focused;
    unsigned short width, icon_column, icon_height, line_top, line_bottom, line_right;
};

struct Focal_Theme {
    struct Focal_MaterialOptions material;
    struct Focal_ShiftGridStyle shift_grid;
    struct Focal_ChoiceStripStyle choice_strip;
    struct Focal_RowCardStyle row_card;
    struct Focal_ValueEditorStyle value_editor;
    struct Focal_SliderStyle slider;
    struct Focal_FramesStyle frames;
    struct Focal_GroupStyle group;
    struct Focal_AdjustmentStyle adjustment;
    struct Focal_DialStyle dial;
    struct Focal_SwitchStyle switch_control;
    Clay_Color live_title_background;
    struct Focal_PickerStyle picker;
    enum Focal_TitleAlignment title_alignment;
    Clay_Color background, rail, tab_selected, accent_blue, accent_red,
               accent_green, row_selected, row_selected_unfocused, separator,
               badge, badge_glyph,
               text, text_selected, text_disabled, title_background, title_text,
               popup_background, popup_border, popup_separator, popup_scrim,
               scrollbar_color, focus_bar, picker_focus, disclosure, danger, dialog_actions;
    /* Text that says what went wrong. */
    Clay_Color error_text;
    /* A recipe or custom setting's title badge and covered value. */
    Clay_Color custom_setting, custom_setting_text;
    /* Shared by option plates, sheets and navigation pages. */
    struct Focal_LayerShadow window_shadow, dialog_shadow;
    struct Focal_KeyActionStyle key_action;
    unsigned short dialog_button_spacing;
    /* Preferred dialog width and minimum space at either screen edge. */
    unsigned short confirmation_preferred_width, confirmation_margin_horizontal;
    unsigned short confirmation_title_height;
    short confirmation_title_tracking;
    unsigned short confirmation_title_left, confirmation_title_icon_gap;
    unsigned short confirmation_line_height, confirmation_message_icon_gap;
    unsigned short confirmation_message_padding_x, confirmation_message_padding_top;
    unsigned short confirmation_message_padding_bottom, confirmation_border_width;
    struct Focal_VectorShadow back_shadow, title_back_shadow;
    Clay_Color back_outline_color;
    float live_chevron_opacity, live_chevron_shadow_opacity;
    unsigned short live_chevron_gap;
    float back_outline_width;
    Clay_Color push_sheet_scrim;
    float push_sheet_scale, push_sheet_drop, push_sheet_peek;
    /* Accent stripe shared by focused root rows and confirmation buttons. */
    unsigned short focus_stripe_width;
    /* The focus bar's opacity while focus is elsewhere: the tab rail or a popup. */
    float focus_unfocused_opacity;
    /* Rail artwork may overhang into the gutter; the list has its own edge. */
    unsigned short rail_width, list_left, tab_box_width, tab_box_overhang;
    unsigned short tab_digit_size, tab_selected_scale_percent;
    unsigned short tab_camera_size, tab_setup_size, tab_playback_size;
    unsigned short tab_my_menu_width_percent, tab_profile_glyph_scale_percent;
    Clay_Color rail_focused, tab_ink, tab_ink_focused, tab_box_ink, tab_box_ink_focused;
    Clay_Color tab_strip_red, tab_strip_blue, tab_strip_green, tab_strip_remainder;
    Clay_Color rail_gutter;
    float rail_rows_opacity;
    unsigned short icon_column_width, row_padding_left, page_row_padding_left;
    unsigned char reserve_empty_row_icon; /* keep iconless menu labels aligned with legacy pictograms */
    /* Rows' height an option sheet keeps for the focused option's
     * description (0: one row). In the padding before the next field. */
    unsigned char option_description_rows;
    unsigned short content_padding_left, content_padding_right;
    /* Row density is independent of the font and the fixed chrome bands.
     * The design height fixes the row pitch: a taller panel (the EVF's
     * 720x540) shows more rows at the same pitch instead of taller ones. */
    float rows_per_page;
    unsigned short design_height;
    /* Eight stock Fn BUTTON SETTING rows fill the page's list at this pitch. */
    unsigned short fn_setting_row_pitch;
    float q_tile_opacity;
    /* A live grid tile's face, focused face and outline, at q_tile_opacity. Zero
     * alpha keeps the raised grays (54, 104) and a black outline. */
    Clay_Color q_tile_face, q_tile_focus, q_tile_edge;
    unsigned char q_tile_flat; /* no lit top edge */
    /* A grid tile's spreadsheet coordinate, drawn inset from its top-left corner. */
    unsigned short grid_code_size, grid_code_inset_x, grid_code_inset_y;
    Clay_Color grid_code;
    unsigned short title_height, tab_height, guide_height;
    /* Font em sizes: 17, 22 and 16 px capitals in the stock Latin font. */
    unsigned short title_text_size, title_page_size, title_total_size;
    unsigned short title_padding_right, title_counter_gap;
    short title_tracking;
    /* The line under a page title's band; zero alpha draws none. */
    Clay_Color title_divider;
    /* Extra letter spacing of row labels and values (0 keeps the font's own). */
    short row_letter_spacing;
    /* The ink of a row's value while the row has no focus; the focused row's value takes the
     * row's own ink. Zero alpha draws every value in the row's ink. */
    Clay_Color value_ink;
    /* Replaces the width a row's model bounds its value to (Focal_Row's value_max_width), for a
     * text size that leaves longer captions room; 0 keeps the model's. */
    unsigned short value_width_limit;
    /* The size of text laid over a picture (playback's captions, the RAW editor's bar), percent of
     * its design; 0 reads as 100. */
    unsigned short overlay_percent;
    /* A nonzero value_column_left starts every row's value at this offset from the row's left
     * edge, left-aligned, and fits it into value_column_width; 0 right-aligns values. A body's
     * stock menu with values in a column (the X-T3's, the X-E5's) sets it. */
    unsigned short value_column_left, value_column_width;
    /* The label's clip ends this much further short of the value (of its column, where the theme has
     * one) than value_gap, so a long label condenses clear of it; 0 keeps value_gap alone. */
    unsigned short label_value_clearance;
    /* With a value column, 1 puts a row's chevron at the row's right edge, as the X-E5's stock
     * menu does, instead of right after the value. */
    unsigned char value_column_chevron_right;
    /* With value_column_chevron_right, the chevron's padding from the row's right edge; 0 keeps
     * the scrollbar track's room (scrollbar_inset + scrollbar_picked_width). A body whose stock
     * chevron stands closer to the edge (the X-E5's) sets it. */
    unsigned short value_column_chevron_inset;
    /* A focused menu row's ink (label, value and chevron) while its rows have focus, as a stock
     * menu with a light focus bar draws them dark; zero alpha keeps the rows' own inks. */
    Clay_Color focus_ink;
    /* The focus stripe's distance from a menu row's left edge; 0 puts it at the edge. */
    unsigned short focus_stripe_inset;
    /* A band this tall below a tab's rows (a stock menu's key guide line, BACK EXIT), kept out
     * of the rows' pitch; 0 leaves the rows the whole height below the title. */
    unsigned short menu_footer_height;
    unsigned short value_padding_right, chevron_width;
    unsigned short chevron_height;
    /* The square the row disclosure chevron is drawn in; the chevron is centered in it. */
    unsigned short disclosure_size;
    unsigned short scroll_arrow_width;
    unsigned short scrollbar_width, scrollbar_picked_width;
    unsigned short scrollbar_hit_width, scrollbar_min_length;
    unsigned short scrollbar_inset;
    unsigned short value_gap, list_edge_padding;
    unsigned short key_reveal_margin, row_gap;
    unsigned short value_editor_group_width_percent, value_editor_group_gap;
    unsigned short value_field_padding_horizontal, value_field_corner_radius, value_field_height;
    unsigned short accent_width, tab_separator_width, icon_size, text_size;
    /* A list row's vector artwork takes the place of stock's icon glyph: its
     * plate is icon_vector_height tall at icon_vector_left, icon_vector_top
     * inside the icon_size cell, and its width follows its own proportions. */
    unsigned short icon_vector_height, icon_vector_left, icon_vector_top;
    /* The option popup: a
     * panel from its content's width (at least popup_min_width) to the
     * screen's right edge. Options use the same viewport-derived row height
     * as menu lists. The check of the current option sits popup_check_left in;
     * labels start popup_label_left in, artwork first with popup_icon_gap
     * after it, and popup_label_right of space follows the widest label. The
     * pointer, a ‹ level with the row the popup opened from, ends
     * popup_pointer_gap left of the panel. */
    unsigned short popup_motion_duration_ms;
    unsigned short popup_border_width;
    unsigned short popup_min_width, popup_check_left;
    float checkmark_text_ratio;
    unsigned short popup_label_left, popup_label_right, popup_icon_gap;
    unsigned short popup_pointer_size, popup_pointer_gap;
    unsigned short title_back_size;
    /* Titled popup windows fill the screen height from this screen x. */
    unsigned short popup_window_left, popup_checkbox_size, popup_title_icon_gap;
    unsigned short popup_title_left, popup_window_back_gap, popup_guide_bottom;
    /* A choice's tag (the coordinate of the tile holding it), at the row's right. */
    unsigned short popup_tag_size, popup_tag_right;
    Clay_Color popup_tag;
    /* Mode token within the root title's text group. */
    unsigned short badge_width, badge_height, badge_gap;
    unsigned short badge_corner_radius, badge_glyph_size, badge_playback_size;
    unsigned short tab_gap;
    /* The app's artwork (focal_theme_assets.h); 0 draws none. */
    const struct Focal_ThemeAssets *assets;
    struct Focal_GroupedMenuStyle grouped_menu;
    const struct Focal_MenuTitleStyle *menu_title;
#ifdef FM_XPP_NATIVE_FOCAL_MENU
    /* A stock tab rail's fixed stack of slots (its tabs, then empty slots),
     * the height of one slot and the extra size its stock glyphs take. 0
     * lays out the tabs alone at the X70 tab height. */
    unsigned char menu_rail_slots;
    unsigned short menu_rail_slot_height, menu_rail_icon_grow;
    Clay_Color tab_strip_purple;
#endif
    Clay_Color tab_strip_my_menu, accent_my_menu, pin_dot_dimmed;
};

/* How far a shadow paints beyond its element's box: its falloff plus the drop. */
static inline float Focal_shadowHalo(const struct Focal_LayerShadow *shadow)
{
    int offset_y = shadow->offset_y;
    return (float)shadow->radius + shadow->spread +
        (float)(offset_y < 0 ? -offset_y : offset_y);
}

extern const struct Focal_Theme Focal_Theme_x100vi;
int Focal_Theme_scale(const struct Focal_Theme *source, unsigned int percent,
                      struct Focal_Theme *scaled);
enum Focal_FocusState Focal_FocusState_forItem(
    enum Focal_FocusScope focus_scope,
    enum Focal_FocusScope item_scope, int current);

/* One row height for lists, option popups and windows. The screen's title
 * band is excluded; font size never changes the row density. */
float Focal_Row_height(const struct Focal_Theme *theme, float screen_height);

static inline Clay_String Focal_modelString(const struct Focal_Text *text)
{
    Clay_String result = {0};
    unsigned int length = 0;
    while (length < FOCAL_TEXT_BYTES && text->utf8[length]) ++length;
    result.length = (int32_t)length;
    result.chars = text->utf8;
    return result;
}

static inline Clay_Color Focal_Theme_accent(const struct Focal_Theme *theme,
                                            unsigned char accent_kind)
{
    switch (accent_kind) {
    case FOCAL_ACCENT_RED: return theme->accent_red;
    case FOCAL_ACCENT_GREEN: return theme->accent_green;
    case FOCAL_ACCENT_PURPLE: return theme->custom_setting;
    case FOCAL_ACCENT_MY_MENU: return theme->accent_my_menu;
    default: return theme->accent_blue;
    }
}

static inline unsigned int popup_row_count(const struct Focal_Popup *popup)
{
    return popup->row_count < FOCAL_POPUP_ROWS ?
        popup->row_count : FOCAL_POPUP_ROWS;
}

/* 44 native points at the camera's pixel scale, rounded up. */
#define FOCAL_CHEVRON_TOUCH_SIZE 78u

/* The component headers come last: each declares one component and needs
 * only the shared declarations above. */
#include "AdjustmentList.h"
#include "BackButton.h"
#include "Checkbox.h"
#include "Checkmark.h"
#include "Confirmation.h"
#include "FloatingChevron.h"
#include "FocusBar.h"
#include "FullPageTitle.h"
#include "Grid.h"
#include "GridView.h"
#include "Group.h"
#include "KeyActionRow.h"
#include "KeyHint.h"
#include "ListEditor.h"
#include "ListItem.h"
#include "ListScreen.h"
#include "LivePicker.h"
#include "LiveSlider.h"
#include "OptionList.h"
#include "Pointer.h"
#include "PopupTitleBar.h"
#include "ScrollArrow.h"
#include "ShiftGrid.h"
#include "ShiftMap.h"
#include "TabRail.h"
#include "TextKeyboard.h"
#include "TitleBar.h"
#include "Value.h"
#include "ValueEditor.h"
#include "VectorIcon.h"
#include "Custom.h"
#include "Image.h"
#include "WindowTitleBar.h"

#endif
