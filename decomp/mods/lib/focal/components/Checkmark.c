/* Current-value checks share their row-relative size and menu accent. */
#include "Checkmark.h"
#include "components_internal.h"
#include "x70_icons.h"
#include <stdint.h>

struct Focal_CheckmarkStyle Focal_Checkmark_style(
    const struct Focal_Theme *theme, unsigned int text_size,
    unsigned char accent_kind, enum Focal_CheckmarkTone tone)
{
    float scaled_size = (float)text_size * theme->checkmark_text_ratio;
    unsigned int size = (unsigned int)(scaled_size + 0.5f);
    if (text_size && !size) size = 1;
    return (struct Focal_CheckmarkStyle){
        .size = size,
        .color = tone == FOCAL_CHECKMARK_CONTRAST ? theme->text :
            Focal_Theme_accent(theme, accent_kind),
    };
}

void Focal_Checkmark(struct Focal_CheckmarkProps props)
{
    FOCAL_COMPONENT(Checkmark) {
        const struct Focal_Theme *theme = Focal_theme();
        const struct Focal_CheckmarkStyle style =
            Focal_Checkmark_style(theme,
                props.text_size ? props.text_size : theme->text_size,
                props.accent, props.tone);
        CLAY(FOCAL_ID("mark"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(style.size),
                                  CLAY_SIZING_FIXED(style.size)}},
            .backgroundColor = style.color,
            .image = {.imageData = (void *)(uintptr_t)X70_ICON_CHECK},
        }) {}
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Selected settings",
              .description = "An accent checkmark marks the saved option, and a contrast checkmark sits on a filled selection.", .height = 160) {
    (void)props;
    SDK_PREVIEW_PAGE(.padding = {36, 36, 18, 18}, .childGap = 12) {
        SDK_PREVIEW_ROW("saved", 48, .childGap = 16) {
            FOCAL_CHECKMARK(.text_size = 32, .accent = FOCAL_ACCENT_BLUE);
            SDK_PREVIEW_LABEL("FINE");
        }
        CLAY(FOCAL_ID("selected"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(48)},
                       .padding = {14, 14, 0, 0}, .childGap = 16,
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = Focal_Theme_accent(Focal_theme(), FOCAL_ACCENT_GREEN),
        }) {
            FOCAL_CHECKMARK(.text_size = 32, .tone = FOCAL_CHECKMARK_CONTRAST,
                            .accent = FOCAL_ACCENT_GREEN);
            SDK_PREVIEW_LABEL("NORMAL");
        }
    }
}
#endif
