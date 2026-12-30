/* A page of the menu tree on the navigation stack: its title over its rows. */
#include "MenuStack.h"

#include "BackButton.h"
#include "FullPageTitle.h"
#include "focal_components.h"
#include "focal_ui.h"
#include "menu_observation.h"

/* The back button asks for BACK as the key does. */
static void Focalized_MenuListPage_backTapped(void *context)
{
    struct Focal_Event event = {.kind = FOCAL_BACK, .time_ms = Focal_nowMs()};
    (void)context;
    (void)Focal_dispatchCurrent(&event);
}

__attribute__((weak)) int Focalized_titledByFocus(const struct FM_MenuNode *node)
{
    (void)node;
    return 0;
}

void MenuListPage(struct MenuPageProps props)
{
    FOCAL_COMPONENT(MenuListPage) {
        struct FM_MenuNode node;
        if (!Focalized_resolveNode(props.id, &node)) return;
        /* A pushed page has no tabs. */
        Focalized_MenuObservation_tabs(0, 0, 0, 0);
        const struct Focal_Theme *theme = Focal_theme();
        CLAY(FOCAL_ID("page"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
            .backgroundColor = theme->group.page,
        }) {
            struct Focal_Row title = {0};
            struct FM_MenuNode shown;
            /* The title names the page with the icon of the row that opens
             * it. */
            if (Focalized_titledByFocus(&node) &&
                props.focused != FM_MENU_NONE &&
                Focalized_resolveNode(props.focused, &shown)) {
                Focal_textSet(&title.label, shown.label.utf8);
                Focalized_menuNodeIcon(&title, &shown);
            } else {
                Focal_textSet(&title.label, FM_MenuNode_title(&node));
                Focalized_menuNodeIcon(&title, &node);
            }
            Focalized_MenuObservation_title(FM_MenuNode_title(&node));
            CLAY(FOCAL_ID("title"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                      CLAY_SIZING_FIXED(theme->title_height)},
                           .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                .backgroundColor = theme->group.page,
            }) {
                /* A tree page keeps the band where it is laid out, so its
                 * shadow falls behind the rows and the focused row's face
                 * stays flat, as the body's own screen leaves it. */
                FOCAL_FULL_PAGE_TITLE(.title = &title,
#ifdef FM_XPP_NATIVE_FOCAL_MENU
                                      .appearance = FOCAL_TITLE_APPEARANCE_PAGE_BAND);
#else
                                      .appearance = FOCAL_TITLE_APPEARANCE_FULL_PAGE);
#endif
            }
            FOCAL_BACK_BUTTON(.on_back = props.follow_page_focus ? props.back :
                Focalized_MenuListPage_backTapped, .context = props.context);
            /* The opening link supplies the title; its target owns the rows. */
            props.id = node.id;
            MENU_ROWS(.page = props, .full_page = 1,
                      .follow_page_focus = props.follow_page_focus, .preview = props.preview);
        }
    }
}
