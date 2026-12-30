#ifndef FOCAL_GROUP_H
#define FOCAL_GROUP_H

/* Grouped rows (struct Focal_GroupStyle): a group is a card of rows; a
 * section heading names the groups after it. Each macro takes the instance's
 * name, then its props as designated initializers:
 *
 *   FOCAL_SECTION("appearance", .title = "Appearance");
 *   FOCAL_GROUP("colors") {
 *       FOCAL_GROUP_ROW("rec", .label = "REC COLOR", .swatch = &red);
 *   }
 *
 * Names identify a group among its siblings and a row within its group. */

#include "clay.h"
#include "focal_ui.h"
#include <stdint.h>

struct Focal_GroupStyle;
struct Focal_Row;

struct Focal_GroupProps {
    const struct Focal_GroupStyle *style;
    /* A recycled row is the visible fragment of a group. Its gap is
     * supplied by the section heading's list cell. */
    unsigned char fragment;
    /* Corners rounded by the style's corner_radius, without the bevel: a
     * status card rather than a list of rows. */
    unsigned char rounded;
};

/* Declarations: the rows go between open and close. */
void Focal_Group_open(struct Focal_GroupProps props);
void Focal_Group_close(void);

#define FOCAL_GROUP(name, ...) \
    FOCAL_KEYED(name) \
        for (int focal__group = (Focal_Group_open((struct Focal_GroupProps){__VA_ARGS__}), 1); \
             focal__group; Focal_Group_close(), focal__group = 0)

struct Focal_GroupRowProps {
    /* A menu row supplies its leading icon and its value with artwork. */
    const struct Focal_Row *menu_row;
    const struct Focal_GroupStyle *style;
    Clay_Color disclosure;
    /* A setting's name, or a card's title; one of the two. */
    const char *label, *title;
    /* The current value, at the right of the first line. */
    const char *value;
    /* Secondary text below the first line, wrapped to the row. */
    const char *detail;
    /* A color well at the right instead of a value. */
    const Clay_Color *swatch;
    /* Icons (x70_icons.h ids; 0 for none) at the right of the first line,
     * before the value, in the text color. */
    uint32_t icons[2];
    /* A check before the label: the list's chosen row. */
    unsigned char checked;
    /* The detail says what went wrong, in the error text color. */
    unsigned char warning;
    unsigned char opens, disabled, focused;
    unsigned char page_row; /* use the full page's label and icon spacing */
    uint32_t highlight; /* retained menu focus layer, or 0 */
    /* A menu row's ink while it has focus (the theme's focus_ink), or alpha 0 for its own. */
    Clay_Color ink;
    unsigned char accent; /* enum Focal_AccentKind of the focus stripe */
    unsigned char unstriped; /* focus shows the face alone, as pushed pages do */
};

/* The bevel and content face inside a vertically laid out row. */
void Focal_GroupRow_openFace(const struct Focal_GroupStyle *style, Clay_Color color);
void Focal_GroupRow_closeFace(const struct Focal_GroupStyle *style);
void Focal_GroupRow(struct Focal_GroupRowProps props);
void Focal_GroupRow_highlight(uint32_t id, float opacity, int stripe);
/* The chevron at the right of a row that opens a screen, for content laid
 * out like a group row: in `ink`, or with alpha 0 in the theme's own color. */
void Focal_GroupDisclosure(Clay_Color ink);
#define FOCAL_GROUP_ROW(name, ...) \
    FOCAL_KEYED(name) Focal_GroupRow((struct Focal_GroupRowProps){__VA_ARGS__})

struct Focal_SectionProps {
    const struct Focal_GroupStyle *style;
    Clay_Color color;
    const char *title;
};

void Focal_Section(struct Focal_SectionProps props);
#define FOCAL_SECTION(name, ...) \
    FOCAL_KEYED(name) Focal_Section((struct Focal_SectionProps){__VA_ARGS__})

#endif
