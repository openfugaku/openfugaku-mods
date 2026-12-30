#include "../../targets/xt20-211.h"
/* Preserve every theme value while replacing preparation-time mutation. */
#include "../xpp/theme.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    struct Focal_Theme expected = Focal_Theme_x100vi;
    expected.assets = &xpp_focal_theme_assets;
    expected.grouped_menu = Focalized_groupedMenuStyle(&expected);
    expected.value_editor.section_right = 24;
    expected.custom_setting_text = (Clay_Color){184, 148, 255, 255};
    expected.confirmation_title_tracking = 0;
    expected.menu_rail_slots = 7;
    expected.menu_rail_slot_height = (unsigned short)((expected.tab_height * 8u + 3u) / 7u);
    expected.menu_rail_icon_grow = 14;
    expected.tab_strip_purple = (Clay_Color){62, 37, 102, 255};
    assert(memcmp(&expected, &xpp_focal_theme, sizeof expected) == 0);
    assert(xpp_focal_theme.assets == &xpp_focal_theme_assets);
    assert(xpp_focal_theme.grouped_menu.group.label_size == xpp_focal_theme.text_size);
    assert(xpp_focal_theme.grouped_menu.group.margin == 0);
    assert(xpp_focal_theme.value_editor.section_right == 24);
    assert(xpp_focal_theme.custom_setting_text.a == 255);
    assert(Focal_Theme_x100vi.custom_setting_text.a == 0);
    assert(Focal_Theme_x100vi.value_editor.section_right == 3);
    assert(Focal_Theme_x100vi.group.margin == 16);
    assert(Focal_Theme_x100vi.group.group_gap == 14);
    assert(Focal_Theme_x100vi.group.label_size == 30);
    assert(Focalized_groupedMenuPitch(&xpp_focal_theme, 480) ==
           Focalized_groupedMenuPitch(&expected, 480));
    assert(Focalized_groupedMenuPitch(&xpp_focal_theme, 720) ==
           Focalized_groupedMenuPitch(&expected, 720));
    puts("XT20 immutable theme matches the complete prepared theme");
    return 0;
}
