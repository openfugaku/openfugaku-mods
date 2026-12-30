/* The OVERLAY RENDERING Dev Tools row of lib/screen-cache on X-Processor Pro bodies;
 * the cache itself is ../no_retention.c. */
#include "x70mod.h"
#include "x70_screen_cache.h"
#include "x70_menu.h"
#ifdef XPP_SCREEN_CACHE_RENDERING_ICON
#include "xpp_icons.h"
XPP_ICON_EXTERN(fm_stock_icon_overlay_rendering);
#endif

extern const struct x70_menu_item dev_tools_item;
extern void fujimod_overlay_preference_changed(void) __attribute__((weak));
static unsigned int count(const struct x70_menu_item *item) { (void)item; return 3; }
static const char *label(const struct x70_menu_item *item, unsigned int index)
{
    static const char *labels[] = { "COMPOSITOR", "COPY", "OFF" };
    (void)item;
    return index < 3 ? labels[index] : "";
}
static int current(const struct x70_menu_item *item) { (void)item; return x70_screen_cache_mode; }
int x70_screen_cache_set_mode(enum x70_screen_cache_mode mode)
{
    if ((unsigned int)mode > X70_SCREEN_CACHE_OFF) return -1;
    x70_screen_cache_mode = mode;
    if (fujimod_overlay_preference_changed) fujimod_overlay_preference_changed();
    x70_menu_redraw();
    return 0;
}
static void apply(const struct x70_menu_item *item, unsigned int index)
{
    (void)item;
    x70_screen_cache_set_mode(index);
}
/* Show the current choice's full label. */
static const struct x70_menu_choices choices = { .count = count, .label = label, .current = current, .apply = apply };
X70_MENU_ITEM(screen_overlay_rendering_item, VALUE) = { .parent_item = &dev_tools_item, .key = 4,
    .label = "OVERLAY RENDERING",
#ifdef XPP_SCREEN_CACHE_RENDERING_ICON
    .icon_resource = XPP_ICON_WORD(fm_stock_icon_overlay_rendering),
#endif
    .dynamic_choices = &choices, .choice_capacity = 3 };
