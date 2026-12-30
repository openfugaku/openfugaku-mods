#include "FullPageTitle.h"
#include "components_internal.h"

/* A full page shares the band, reserving space for its back chevron. */
void Focal_FullPageTitle(struct Focal_FullPageTitleProps props)
{
    if (!props.title) return;
    FOCAL_COMPONENT(FullPageTitle) {
        enum Focal_TitleAppearance appearance = props.appearance;
        if (appearance == FOCAL_TITLE_APPEARANCE_DEFAULT)
            appearance = FOCAL_TITLE_APPEARANCE_FULL_PAGE;
        else if (appearance == FOCAL_TITLE_APPEARANCE_LIVE)
            appearance = FOCAL_TITLE_APPEARANCE_LIVE_FULL_PAGE;
        Focal__windowTitleBar(props.title, appearance, 0, 0);
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Full-page settings titles",
              .description = "The full-page title uses distinct appearances for a settings page and a live adjustment.", .height = 175) {
    (void)props;
    SDK_PREVIEW_PAGE(.childGap = 22) {
        static const struct Focal_Row menu = {.label = {.utf8 = "IMAGE QUALITY SETTING"}};
        static const struct Focal_Row live = {.label = {.utf8 = "WHITE BALANCE SHIFT"}};
        FOCAL_KEYED("menu") FOCAL_FULL_PAGE_TITLE(.title = &menu);
        FOCAL_KEYED("live") FOCAL_FULL_PAGE_TITLE(.title = &live, .appearance = FOCAL_TITLE_APPEARANCE_LIVE);
    }
}
#endif
