#include "Lift.h"
#include "FluidMath.h"

/* Geometry and springs from Fluid Kit's lift/index.ts (MIT, Copyright (c)
 * 2026 Mikhail Mogilnikov). The caller supplies its viewport and target. */
struct Focal_FluidSpring Focal_FluidLiftSpring(void)
{
    return (struct Focal_FluidSpring){0.42f, 0.18f, 0.18f};
}

static float within_margin(float value, float size, float screen)
{
    const float margin = FOCAL_FLUID_LIFT_MARGIN;
    return fluid_max(margin, fluid_min(value, screen - margin - size));
}

struct Focal_FluidLiftLayout Focal_FluidLiftPlace(struct Focal_FluidLiftBox target,
    float preview_width, float preview_height, float menu_width, float menu_height,
    float screen_width, float screen_height, enum Focal_FluidLiftPlacement placement)
{
    const float margin = FOCAL_FLUID_LIFT_MARGIN;
    const float gap = FOCAL_FLUID_LIFT_GAP;
    struct Focal_FluidLiftLayout layout = {0};
    struct Focal_FluidLiftBox *preview = &layout.preview, *menu = &layout.menu;
    const float available_width = fluid_max(1, screen_width - 2 * margin);
    const float available_height = fluid_max(1, screen_height - 2 * margin);
    const float minimum_menu = menu_height > 0 ?
        fluid_min(menu_height, fluid_min(FOCAL_FLUID_LIFT_ROW_HEIGHT, available_height * 0.5f)) : 0;
    const float preview_space = minimum_menu > 0 ?
        fluid_max(1, available_height - gap - minimum_menu) : available_height;
    preview->width = fluid_min(preview_width, available_width);
    preview->height = fluid_min(preview_height, preview_space);
    const float center_x = target.x + target.width * 0.5f;
    preview->x = within_margin(center_x - preview->width * 0.5f, preview->width, screen_width);
    preview->y = within_margin(target.y + (target.height - preview->height) * 0.5f,
                               preview->height, screen_height);
    if (menu_height <= 0) return layout;

    menu->width = fluid_min(menu_width, available_width);
    menu->height = fluid_min(menu_height, fluid_max(1, available_height - preview->height - gap));
    layout.menu_scrolls = menu->height < menu_height;
    const float menu_left = center_x < screen_width * 0.5f ?
        preview->x : preview->x + preview->width - menu->width;
    menu->x = within_margin(menu_left, menu->width, screen_width);
    const float room_below = screen_height - margin - (preview->y + preview->height + gap);
    const float room_above = preview->y - gap - margin;
    const int above = placement == FOCAL_FLUID_LIFT_ABOVE ||
        (placement == FOCAL_FLUID_LIFT_AUTO && room_below < menu->height && room_above >= menu->height);
    if (above) {
        menu->y = fluid_max(margin, preview->y - gap - menu->height);
        preview->y = menu->y + menu->height + gap;
    } else {
        const float total = preview->height + gap + menu->height;
        preview->y = within_margin(preview->y, total, screen_height);
        menu->y = preview->y + preview->height + gap;
    }
    return layout;
}
