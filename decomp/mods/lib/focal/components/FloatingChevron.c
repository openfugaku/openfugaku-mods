/* The themed floating chevrons (‹ back, › forward) shared by live pickers,
 * popups and sheets. */
#include "FloatingChevron.h"
#include "components_internal.h"
#include "x70_icons.h"
#include "focal_ui.h"
#include <stdint.h>

/* The icon thickened by `pixels` at the floating chevron size. */
unsigned int Focal__floatingOutline(const struct Focal_Theme *theme, unsigned int icon,
                                     float pixels)
{
    if (!theme->popup_pointer_size || pixels <= 0.0f) return 0;
    unsigned int width = (unsigned int)(pixels * 24.0f * 16.0f /
                                           theme->popup_pointer_size + 0.5f);
    return x70_icons_outline_id(icon, width);
}

unsigned int Focal__floatingShadowSource(const struct Focal_Theme *theme, unsigned int icon)
{
    unsigned int source = Focal__floatingOutline(theme, icon,
        theme->back_outline_width + theme->back_shadow.spread);
    return source ? source : icon;
}

static int reflect_chevron(void *state, uint16_t layer, double now_ms)
{
    (void)state; (void)now_ms;
    Focal_reflectLayer(layer);
    return 0;
}

void Focal_FloatingChevron(struct Focal_FloatingChevronProps props)
{
    FOCAL_COMPONENT(FloatingChevron) {
        FOCAL_KEYED(props.direction) {
            const struct Focal_Theme *theme = Focal_theme();
            const unsigned short size = theme->popup_pointer_size;
            Clay_Color foreground = theme->text, outline_color = theme->back_outline_color;
            struct Focal_VectorShadow shadow = theme->back_shadow;
            if (props.style == FOCAL_CHEVRON_LIVE) {
                foreground.a *= theme->live_chevron_opacity;
                shadow.color.a *= theme->live_chevron_shadow_opacity;
                outline_color.a *= theme->live_chevron_shadow_opacity;
            }
            const int z_index = props.z_index ? props.z_index : FOCAL_ICON_SHADOW_Z;
            unsigned int source = Focal__floatingShadowSource(theme, X70_ICON_POINTER);
            unsigned int outline = outline_color.a > 0 ?
                Focal__floatingOutline(theme, X70_ICON_POINTER, theme->back_outline_width) : 0;
            if (props.direction == FOCAL_CHEVRON_FORWARD) {
                Clay_ElementId id = FOCAL_ID("reflection");
                FOCAL_LAYER(id, .layout = {.sizing = {CLAY_SIZING_FIXED(size), CLAY_SIZING_FIXED(size)}}) {
                    FOCAL_VECTOR_ICON(.id = X70_ICON_POINTER, .width = size, .height = size,
                                      .color = foreground, .shadow = &shadow,
                                      .shadow_source = source, .outline = outline,
                                      .outline_color = outline_color, .z_index = z_index);
                }
                Focal_own(id.id, 0, 0, reflect_chevron, 0);
            } else {
                FOCAL_VECTOR_ICON(.id = X70_ICON_POINTER, .width = size, .height = size,
                                  .color = foreground, .shadow = &shadow,
                                  .shadow_source = source, .outline = outline,
                                  .outline_color = outline_color, .z_index = z_index);
            }
        }
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Text and live-view chevrons",
              .description = "Back and forward chevrons use solid ink on menus and translucent ink over live view.", .height = 172) {
    (void)props;
    SDK_PREVIEW_PAGE(.padding = {36, 36, 18, 18}, .childGap = 12) {
        SDK_PREVIEW_ROW("menu", 55, .childGap = 22) {
            FOCAL_KEYED("back") FOCAL_FLOATING_CHEVRON(.direction = FOCAL_CHEVRON_BACK, .style = FOCAL_CHEVRON_TEXT);
            SDK_PREVIEW_LABEL("MENU");
            FOCAL_KEYED("forward") FOCAL_FLOATING_CHEVRON(.direction = FOCAL_CHEVRON_FORWARD, .style = FOCAL_CHEVRON_TEXT);
        }
        SDK_PREVIEW_ROW("live", 55, .childGap = 22) {
            FOCAL_KEYED("back") FOCAL_FLOATING_CHEVRON(.direction = FOCAL_CHEVRON_BACK, .style = FOCAL_CHEVRON_LIVE);
            SDK_PREVIEW_LABEL("LIVE VIEW");
            FOCAL_KEYED("forward") FOCAL_FLOATING_CHEVRON(.direction = FOCAL_CHEVRON_FORWARD, .style = FOCAL_CHEVRON_LIVE);
        }
    }
}
#endif
