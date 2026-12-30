/* A declaration exports its row's kind under the row's name, which tools read
 * from an image's unloaded metadata. */
#include "fm_menu_kind.h"

#include <assert.h>

X70_MENU_ITEM_KIND(sound, PAGE);
X70_MENU_ITEM_KIND(volume, VALUE);
X70_MENU_COMPUTED_ROWS(sound);

int main(void)
{
    assert(FM_menu_kind_sound == FM_MenuKind_PAGE && FM_menu_kind_volume == FM_MenuKind_VALUE);
    assert(FM_menu_computed_rows_sound == 1);
    return 0;
}
