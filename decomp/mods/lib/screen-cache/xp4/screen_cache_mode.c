/* The OVERLAY RENDERING Dev Tools row of lib/screen-cache on the X-Processor 4 (X-T3). The cache
 * itself is ../no_retention.c, where COMPOSITOR draws exactly as COPY does; the row therefore
 * offers only COPY and OFF, and a saved COMPOSITOR reads back as COPY. */
#include "x70mod.h"
#include "x70_screen_cache.h"
#include "x70_menu.h"

extern const struct x70_menu_item dev_tools_item;
extern void fujimod_overlay_preference_changed(void) __attribute__((weak));

#define CHOICE_COUNT 2

int x70_screen_cache_set_mode(enum x70_screen_cache_mode mode)
{
    if ((unsigned int)mode > X70_SCREEN_CACHE_OFF) return -1;
    x70_screen_cache_mode = mode;
    if (fujimod_overlay_preference_changed) fujimod_overlay_preference_changed();
    x70_menu_redraw();
    return 0;
}

static unsigned int rendering_count(const struct x70_menu_item *item)
{
    (void)item;
    return CHOICE_COUNT;
}

static const char *rendering_label(const struct x70_menu_item *item, unsigned int index)
{
    static const char *const labels[CHOICE_COUNT] = {"COPY", "OFF"};
    (void)item;
    return index < CHOICE_COUNT ? labels[index] : "";
}

static int rendering_current(const struct x70_menu_item *item)
{
    (void)item;
    return x70_screen_cache_mode == X70_SCREEN_CACHE_OFF;
}

static void rendering_apply(const struct x70_menu_item *item, unsigned int index)
{
    (void)item;
    if (index < CHOICE_COUNT)
        x70_screen_cache_set_mode(index ? X70_SCREEN_CACHE_OFF : X70_SCREEN_CACHE_COPY);
}

static const struct x70_menu_choices rendering_choices = {
    .count = rendering_count, .label = rendering_label,
    .current = rendering_current, .apply = rendering_apply,
};

X70_MENU_ITEM(screen_overlay_rendering_item, VALUE) = {
    .parent_item = &dev_tools_item, .key = 4, .label = "OVERLAY RENDERING",
    .dynamic_choices = &rendering_choices, .choice_capacity = CHOICE_COUNT,
};
