#include "include/x70_icons.h"

struct Focalized_TabIconMapping {
    unsigned int stock_vector;
    unsigned int icon;
    unsigned char number;
};

static const struct Focalized_TabIconMapping tab_icon_mappings[] = {
    {0xff00031bu, X70_ICON_PLAYBACK, 1},
    {0xff00031cu, X70_ICON_PLAYBACK, 2},
    {0xff00031du, X70_ICON_PLAYBACK, 3},
    {0xff000321u, X70_ICON_CAMERA, 1},
    {0xff000322u, X70_ICON_CAMERA, 2},
    {0xff000323u, X70_ICON_CAMERA, 3},
    {0xff000324u, X70_ICON_CAMERA, 4},
    {0xff000325u, X70_ICON_CAMERA, 5},
    {0xff00032bu, X70_ICON_WRENCH, 1},
    {0xff00032cu, X70_ICON_WRENCH, 2},
    {0xff00032du, X70_ICON_WRENCH, 3},
    {0xff000333u, X70_ICON_PLAYBACK, 1},
    {0xff000334u, X70_ICON_PLAYBACK, 2},
    {0xff000335u, X70_ICON_PLAYBACK, 3},
    {0xff000339u, X70_ICON_CAMERA, 1},
    {0xff00033au, X70_ICON_CAMERA, 2},
    {0xff00033bu, X70_ICON_CAMERA, 3},
    {0xff00033cu, X70_ICON_CAMERA, 4},
    {0xff00033du, X70_ICON_CAMERA, 5},
    {0xff000343u, X70_ICON_WRENCH, 1},
    {0xff000344u, X70_ICON_WRENCH, 2},
    {0xff000345u, X70_ICON_WRENCH, 3},
    {0xff00034bu, X70_ICON_PLAYBACK, 1},
    {0xff00034cu, X70_ICON_PLAYBACK, 2},
    {0xff00034du, X70_ICON_PLAYBACK, 3},
    {0xff00034eu, X70_ICON_CAMERA, 1},
    {0xff00034fu, X70_ICON_CAMERA, 2},
    {0xff000350u, X70_ICON_CAMERA, 3},
    {0xff000351u, X70_ICON_CAMERA, 4},
    {0xff000352u, X70_ICON_CAMERA, 5},
    {0xff000353u, X70_ICON_WRENCH, 1},
    {0xff000354u, X70_ICON_WRENCH, 2},
    {0xff000355u, X70_ICON_WRENCH, 3},
    {0xff000357u, X70_ICON_PLAYBACK, 1},
    {0xff000358u, X70_ICON_PLAYBACK, 2},
    {0xff000359u, X70_ICON_PLAYBACK, 3},
    {0xff00035au, X70_ICON_PLAYBACK, 1},
    {0xff00035bu, X70_ICON_PLAYBACK, 2},
    {0xff00035cu, X70_ICON_PLAYBACK, 3},
    {0xff00035du, X70_ICON_PLAYBACK, 1},
    {0xff00035eu, X70_ICON_PLAYBACK, 2},
    {0xff00035fu, X70_ICON_PLAYBACK, 3},
    {0xff000360u, X70_ICON_CAMERA, 1},
    {0xff000361u, X70_ICON_CAMERA, 2},
    {0xff000362u, X70_ICON_CAMERA, 3},
    {0xff000363u, X70_ICON_CAMERA, 4},
    {0xff000364u, X70_ICON_CAMERA, 5},
    {0xff000365u, X70_ICON_CAMERA, 1},
    {0xff000366u, X70_ICON_CAMERA, 2},
    {0xff000367u, X70_ICON_CAMERA, 3},
    {0xff000368u, X70_ICON_CAMERA, 4},
    {0xff000369u, X70_ICON_CAMERA, 5},
    {0xff00036au, X70_ICON_CAMERA, 1},
    {0xff00036bu, X70_ICON_CAMERA, 2},
    {0xff00036cu, X70_ICON_CAMERA, 3},
    {0xff00036du, X70_ICON_CAMERA, 4},
    {0xff00036eu, X70_ICON_CAMERA, 5},
    {0xff00036fu, X70_ICON_WRENCH, 1},
    {0xff000370u, X70_ICON_WRENCH, 2},
    {0xff000371u, X70_ICON_WRENCH, 3},
    {0xff000373u, X70_ICON_WRENCH, 1},
    {0xff000374u, X70_ICON_WRENCH, 2},
    {0xff000375u, X70_ICON_WRENCH, 3},
    {0xff000377u, X70_ICON_WRENCH, 1},
    {0xff000378u, X70_ICON_WRENCH, 2},
    {0xff000379u, X70_ICON_WRENCH, 3},
};

static const struct Focalized_TabIconMapping *tab_icon_find(
    unsigned int stock_vector)
{
    unsigned int i;
    for (i = 0; i < sizeof tab_icon_mappings / sizeof tab_icon_mappings[0]; ++i) {
        const struct Focalized_TabIconMapping *entry = &tab_icon_mappings[i];
        if (entry->stock_vector != stock_vector) continue;
        return entry;
    }
    return 0;
}

int x70_icons_tab_lookup(unsigned int stock_vector, unsigned int *icon,
                          unsigned char *number)
{
    const struct Focalized_TabIconMapping *entry;
    entry = tab_icon_find(stock_vector);
    if (!entry) return 0;
    if (icon) *icon = entry->icon;
    if (number) *number = entry->number;
    return 1;
}
