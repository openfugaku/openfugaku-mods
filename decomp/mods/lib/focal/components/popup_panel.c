#include "components_internal.h"

#include "focal_control.h"

/* The screen a popup panel is placed in, and the margin it keeps from every
 * edge. A panel whose anchor is not laid out opens at this margin. */
enum { PANEL_SCREEN_WIDTH = 720, PANEL_SCREEN_HEIGHT = 480, PANEL_MARGIN = 8 };
enum { PANEL_CORNER_RADIUS = 16, PANEL_CLOSED_OFFSET = 24 };

static float clampToScreen(float value, float size, float screen)
{
    if (value > screen - PANEL_MARGIN - size) value = screen - PANEL_MARGIN - size;
    if (value < PANEL_MARGIN) value = PANEL_MARGIN;
    return value;
}

struct Focal_PopupPanel Focal__popupPanel(struct Focal_PopupPanelRequest request)
{
    Clay_BoundingBox anchor;
    const float top = clampToScreen(
        request.anchor && Focal_Layer_bounds(request.anchor, &anchor) ? anchor.y : PANEL_MARGIN,
        request.height, PANEL_SCREEN_HEIGHT);
    const float left = clampToScreen(request.left, request.width, PANEL_SCREEN_WIDTH);
    struct Focal_PopupPanel panel = {
        .style = {.push = {.underneath_scale = 1.0f}, .z = FOCAL_POPUP_OUTSIDE_Z},
        .presentation = {
            .presented = request.presented, .attach_to_root = 1,
            .attach = {.element = CLAY_ATTACH_POINT_LEFT_TOP,
                       .parent = CLAY_ATTACH_POINT_LEFT_TOP},
            .panel_offset = {left, top}, .panel_size = {request.width, request.height},
            .closed_offset = PANEL_CLOSED_OFFSET, .dismiss_direction = 0xff,
            .focus_id = request.focus_id,
            .on_dismiss = request.on_dismiss, .on_dismissed = request.on_dismissed,
            .context = request.context,
        },
        .material = Focal_Material_surface(request.theme->material, FOCAL_SURFACE_POPUP),
        .corners = Focal_Material_corners(request.theme->material, PANEL_CORNER_RADIUS),
    };
    panel.corners.topLeft = panel.corners.bottomLeft = 0;
    return panel;
}
