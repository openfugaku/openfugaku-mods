#ifndef FOCAL_FOCUS_H
#define FOCAL_FOCUS_H

/* Focus groups, after tvOS's
 * focus engine. Elements declare themselves focusable (`.focusable = true`,
 * which lays out an FOCAL_DL_FOCUS region); a focus group is a container
 * layer whose focusable elements, in its layer and its inline sublayers,
 * are its members. A nested group's members are its own; the nested group
 * takes part as a whole, through `preferred` and `neighbors`. A
 * directional key that the focused member's `on_event` leaves reaches the
 * group, which focuses the nearest member in that direction (one in line
 * with the focused member first), wraps when it may, or passes focus to
 * the group's neighbor on that side. Focus is the toolkit's (Focal_focus):
 * a member has the group's layer and its own element, and draws itself
 * focused by asking Focal_focused during layout.
 *
 * A touch focuses too: when a recognizer wins a touch on a member, the
 * member takes focus (without scrolling) before the recognizer acts,
 * whether the recognizer is the group's own tap, the member's, or one on
 * something inside it (a dial's drag). A recognizer around the member, a
 * scroll view's pan, leaves focus where it is. Apps never move focus to
 * follow a touch.
 *
 * Focus given to a group itself, Focal_focus(group, group), enters it once
 * it is laid out: at the remembered member, else `preferred`, else the
 * first. Focus on a member that is no longer laid out enters it the same
 * way. Nothing here knows about menus. */

#include "focal_ui.h"

enum Focal_FocusDial {
    FOCAL_FOCUS_DIAL_NONE,
    FOCAL_FOCUS_DIAL_ROWS,    /* a detent toward the larger number moves DOWN */
    FOCAL_FOCUS_DIAL_COLUMNS, /* a detent toward the larger number moves RIGHT */
    FOCAL_FOCUS_DIAL_ORDER,   /* a detent toward the larger number moves to the
                               * next member in declaration order */
};

struct Focal_FocusGroupProps {
    /* What takes focus when a move leaves the group's edge, by enum
     * Focal_Direction: another group, or an owned layer such as a lazy
     * list (by element id); 0 lets the move go on up the chain. */
    uint32_t neighbors[4];
    /* The member, or an owned layer inside the group, that takes focus on
     * entry when none is remembered, or when the focused member goes;
     * 0: the first member. */
    uint32_t preferred;
    /* A move past the last member wraps to the first. */
    uint8_t wraps;
    /* Members flow in rows, as text does: LEFT and RIGHT stay in the
     * focused member's row, and past its end go on to the previous or next
     * member in declaration order (RIGHT from a row's last member reaches
     * the next row's first). With `wraps`, the last member goes on to the
     * first and back. */
    uint8_t flows;
    /* A tap on a member without focus only focuses it; a tap on the focused
     * member selects it. */
    uint8_t tap_focuses_first;
    /* The dial moves focus between members (enum Focal_FocusDial). */
    uint8_t dial;
    /* Declared while nothing has focus, the group takes it. */
    uint8_t takes_focus;
    /* Laid out at the focused member's size and moved to it, above the
     * members (an outline or a translucent highlight); 0 for none. It is
     * laid out again when its revision or size changes. */
    Focal_LayerComponent focus_decoration;
    uint32_t focus_decoration_revision;
    /* Focus arrived at `member` (a member element, or an owned layer the
     * group entered), or left the group (0). */
    void (*on_focus)(void *context, uint32_t member);
    /* A move is about to leave the edge toward `direction`. Return nonzero
     * when the app handled it (focus stays unless it moved it); 0 for none. */
    int (*leave)(void *context, uint8_t direction);
    /* An event at the group before it moves focus, selects or passes the
     * event on: `member` is the focused member, or 0 when focus is on a
     * layer inside the group (a nested group). Nonzero takes the event. A
     * member's own keys (a value it steps) go here. */
    int (*on_event)(void *context, uint32_t member, const struct Focal_Event *event);
    /* ACTIVATE on a member, or a tap on one or on something inside it. */
    void (*on_select)(void *context, uint32_t member);
    void *context;
};

/* What the focus decoration receives as props. */
struct Focal_FocusDecoration {
    const struct Focal_FocusGroupProps *group;
    uint32_t member;
};

/* The group's FOCAL_STATE record. */
struct Focal_FocusGroup {
    struct Focal_FocusGroupProps props;
    uint32_t id;
    uint32_t remembered; /* the member focused last */
    uint32_t focused;    /* the member with focus now, as last reported; 0 */
    uint8_t touched_focused; /* the last touch landed on the focused member */
    struct Focal_FocusDecoration decoration;
    const struct Focal_Theme *theme; /* current where the group was declared */
};

/* Declarations: the members go between open and close. The declaration's
 * layout is the group layer's. `props` is copied. Returns 0 when state
 * allocation fails; the element still opens and must be closed. */
struct Focal_FocusGroup *Focal_FocusGroup_open(
    Clay_ElementId id, const struct Focal_FocusGroupProps *props,
    Clay_LayoutConfig layout);
void Focal_FocusGroup_close(void);

#define FOCAL_FOCUS_GROUP(id, props, ...) \
    for (int Focal_FocusGroup_latch = (Focal_FocusGroup_open(\
             id, props, (Clay_LayoutConfig){__VA_ARGS__}), 1); \
         Focal_FocusGroup_latch; \
         Focal_FocusGroup_close(), Focal_FocusGroup_latch = 0)

/* Give focus to `target`: a group focuses its remembered or preferred
 * member, any other owned layer takes it as itself. Return 0 when `target`
 * is not in the tree. Not during a pass. */
int Focal_focusEnter(uint32_t target);

/* The screen box of `member` of the group `group` as it was last laid out,
 * whether or not it has focus. Returns 0 when it is not drawn. */
int Focal_FocusGroup_memberBounds(uint32_t group, uint32_t member, Clay_BoundingBox *out);

/* The screen box of the focus group member that has focus, as it was last
 * laid out. Returns 0 when focus is not on a group's member. */
int Focal_focusedBounds(Clay_BoundingBox *out);

/* The member with focus, or, while focus is outside the group (on a
 * presentation one of its members opened), the member focus returns to:
 * what such a group keeps drawn as focused beneath the presentation. 0 for
 * none. */
static inline uint32_t Focal_FocusGroup_current(const struct Focal_FocusGroup *group)
{
    return group->focused ? group->focused : group->remembered;
}

/* The element id of a group's focus decoration layer. */
static inline uint32_t Focal_FocusDecoration_id(const struct Focal_FocusGroup *group)
{
    return Focal_childID(group->id, 0);
}

#endif
