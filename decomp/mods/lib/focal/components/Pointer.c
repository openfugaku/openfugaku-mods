#include "Pointer.h"
#include "components_internal.h"
#include "x70_icons.h"

void Focal_Pointer(struct Focal_PointerProps props)
{
    FOCAL_COMPONENT(Pointer) {
        FOCAL_FLOATING_CHEVRON(.direction = FOCAL_CHEVRON_BACK,
                               .style = FOCAL_CHEVRON_TEXT,
                               .z_index = props.z_index);
    }
}

static void plan_floating_chevron(const struct Focal_Theme *theme, unsigned int icon,
                                  void (*plan)(unsigned int id, unsigned int size))
{
    unsigned int outline = Focal__floatingOutline(theme, icon, theme->back_outline_width);
    plan(icon, theme->popup_pointer_size);
    if (outline) plan(outline, theme->popup_pointer_size);
    unsigned int shadow = x70_vectors_shadow_id(Focal__floatingShadowSource(theme, icon),
                                                theme->back_shadow.radius);
    if (shadow) plan(shadow, theme->popup_pointer_size + 2u * x70_vectors_shadow_padding(shadow));
}

void Focal_Pointer_plan(const struct Focal_Theme *theme,
                        void (*plan)(unsigned int id, unsigned int size))
{
    plan_floating_chevron(theme, X70_ICON_POINTER, plan);
    plan(X70_ICON_POINTER, theme->title_back_size);
    unsigned int shadow = x70_vectors_shadow_id(X70_ICON_POINTER, theme->title_back_shadow.radius);
    if (shadow) plan(shadow, theme->title_back_size + 2u * x70_vectors_shadow_padding(shadow));
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Return from an option panel",
              .description = "The floating back pointer attaches to the leading side of an image-size option panel.", .height = 245) {
    (void)props;
    SDK_PREVIEW_PAGE(.padding = {36, 36, 18, 18}, .childGap = 12) {
        SDK_PREVIEW_ROW("panel title", 62, .childGap = 18) {
            FOCAL_POINTER();
            SDK_PREVIEW_LABEL("IMAGE SIZE");
        }
        FOCAL_GROUP("sizes") {
            FOCAL_GROUP_ROW("large", .label = "L 3:2", .checked = 1);
            FOCAL_GROUP_ROW("medium", .label = "M 3:2");
        }
    }
}
#endif
