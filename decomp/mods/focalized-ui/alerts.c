/* Stock's alerts sit on live view without a plate: the state's artwork and
 * ON under it, side by side in the banner column's alert row. */
#include "alerts.h"

#include "focal_banners.h"
#include "focal_components.h"

#define ALERT_MS 5000
/* Larger than stock's 36-unit indicators so the state reads at a glance. */
#define ALERT_ART 72
#define ALERT_ON_FONT 20
#define ALERT_ON_GAP 4

/* Stock's status artwork carries its place's colors; the banner leaves them
 * untinted. */
static const Clay_Color alert_ink = {255, 255, 255, 255};

struct Focalized_AlertProps {
    unsigned int artwork;
};

static void alert_banner(const void *opaque)
{
    const struct Focalized_AlertProps *props = opaque;
    FOCAL_COMPONENT(Focalized_Alert) {
        CLAY(FOCAL_ID("alert"), {
            .layout = {
                .sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)},
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .childGap = ALERT_ON_GAP,
                .childAlignment = {.x = CLAY_ALIGN_X_CENTER},
            },
        }) {
            FOCAL_VECTOR_ICON(.id = props->artwork, .width = ALERT_ART,
                              .height = ALERT_ART, .color = alert_ink);
            CLAY_TEXT(CLAY_STRING("ON"), CLAY_TEXT_CONFIG({
                .fontSize = ALERT_ON_FONT, .textColor = alert_ink,
                .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
    }
}

void Focalized_alertRaise(const char *topic, unsigned int artwork)
{
    const struct Focalized_AlertProps props = {artwork};
    const struct Focal_Banner banner = {
        .topic = topic,
        .placement = FOCAL_BANNER_ALERTS,
        .duration_ms = ALERT_MS,
        .component = alert_banner,
        .props = &props,
        .props_bytes = sizeof props,
    };
    (void)Focal_bannerRaise(&banner);
}
