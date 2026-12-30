#ifndef XPP_FOCAL_THEME_H
#define XPP_FOCAL_THEME_H

#include "../appearance_style.h"
#include "focal_theme_assets.h"

/* Focal retains this pointer in memo and focus records after a layout pass. */
static const struct Focal_ThemeAssets xpp_focal_theme_assets;
#define FOCAL_X100VI_MATERIAL_LOOK FOCAL_MATERIAL_GLASS
#define FOCAL_X100VI_ASSETS (&xpp_focal_theme_assets)
#define FOCAL_X100VI_TITLE_TRACKING 3
/* The X100VI look's negative confirmation tracking makes the shared window's title measure to nothing
 * (the layout then fails); the X-T20's titles are set solid. */
#define FOCAL_X100VI_CONFIRMATION_TITLE_TRACKING 0
#define FOCAL_X100VI_GROUPED_MENU FOCALIZED_GROUPED_MENU_X100VI
/* Keep the interval page's wider right heading inside the page. */
#define FOCAL_X100VI_SECTION_RIGHT 24
/* Recipe-covered setting values keep the X-T20's lighter purple text. */
#define FOCAL_X100VI_CUSTOM_SETTING_TEXT {184, 148, 255, 255}
/* The stock tab rail's geometry: seven slots centered down the screen (the six REC tabs and MY MENU, which
 * keeps its place whether or not stock lists it), the slot height that spreads the X100VI's 53-pixel tabs
 * over them ((53 * 8 + 3) / 7), and the larger stock glyphs its titles carry. The MY MENU section's strip is
 * the darker purple of its own rail entry. */
#define FOCAL_X100VI_MENU_RAIL_SLOTS XPP_FOCAL_MENU_TAB_CAPACITY
#define FOCAL_X100VI_MENU_RAIL_SLOT_HEIGHT 61
#define FOCAL_X100VI_MENU_RAIL_ICON_GROW 14
#define FOCAL_X100VI_TAB_STRIP_PURPLE {62, 37, 102, 255}
static const struct Focal_Theme xpp_focal_theme =
#include "focal_theme_x100vi.inc"
;
#undef FOCAL_X100VI_TAB_STRIP_PURPLE
#undef FOCAL_X100VI_MENU_RAIL_ICON_GROW
#undef FOCAL_X100VI_MENU_RAIL_SLOT_HEIGHT
#undef FOCAL_X100VI_MENU_RAIL_SLOTS
#undef FOCAL_X100VI_CUSTOM_SETTING_TEXT
#undef FOCAL_X100VI_SECTION_RIGHT
#undef FOCAL_X100VI_GROUPED_MENU
#undef FOCAL_X100VI_CONFIRMATION_TITLE_TRACKING
#undef FOCAL_X100VI_TITLE_TRACKING
#undef FOCAL_X100VI_ASSETS
#undef FOCAL_X100VI_MATERIAL_LOOK

#endif
