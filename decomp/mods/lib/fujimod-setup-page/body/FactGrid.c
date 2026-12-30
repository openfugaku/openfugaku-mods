/* The build: the release above its facts, two to a row, then the group's
 * other rows. */
#include "setup_page_parts.h"

#define HERO_PADDING_TOP 16u
#define HERO_PADDING_BOTTOM 12u
/* The group's first children are its facts. */
#define FACTS 4

/* A row of two facts under a hairline. */
#define FACT_ROW(name) \
    CLAY(FOCAL_ID(name), { \
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}}, \
        .border = {.color = Focal_theme()->group.hairline, \
                   .width = {.top = 1, .betweenChildren = 1}}, \
    })

static void FactGrid(const struct FM_MenuView *view)
{
    const struct Focal_Theme *theme = Focal_theme();
    const int count = view->node->child_count;
    const int facts = count < FACTS ? count : FACTS;
    int index;
    FOCAL_GROUP("about") {
        CLAY(FOCAL_ID("hero"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                       .padding = {theme->group.padding_left, theme->group.padding_right,
                                   HERO_PADDING_TOP, HERO_PADDING_BOTTOM}},
        }) {
            FM_SetupPage_release(FM_Setup_state()->build.version, SETUP_TEXT_HERO);
        }
        for (index = 0; index < facts; index += 2) FOCAL_KEYED((unsigned int)index) {
            FACT_ROW("facts") {
                FM_Menu_slot(FM_Menu_getChildId(view->id, index));
                if (index + 1 < facts) FM_Menu_slot(FM_Menu_getChildId(view->id, index + 1));
            }
        }
        for (index = facts; index < count; ++index)
            FM_Menu_slot(FM_Menu_getChildId(view->id, index));
    }
}
FM_MENU_VIEW(FactGrid);
