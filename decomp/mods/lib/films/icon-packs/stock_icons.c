/* The restyled MONOCHROME and PRO Neg. icons STOCK answers (film_stock_icons):
 * GVFF written at FM_BootSettings from lib/films/picker's shared geometry. Linked only
 * with this library, so a body without FILM ICONS packs keeps no copy. */
#include "fm_event.h"

/* lib/films/picker/include/film_icon_geometry.h; this library does not see its headers. */
struct film_icon_group;
extern const struct film_icon_group film_icon_group_stock;
void film_icon_build(const struct film_icon_group *group);

static void build_stock_icons(void)
{
    film_icon_build(&film_icon_group_stock);
}
FM_ON(FM_BootSettings, build_stock_icons);
