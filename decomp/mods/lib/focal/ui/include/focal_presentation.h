#ifndef FOCAL_PRESENTATION_H
#define FOCAL_PRESENTATION_H

/* Presentation: a modal layer above the page, UIKit's popover and alert.
 * A scrim over the parent, a panel with its shadow and an anchor arrow,
 * and the panel's content, which the app declares:
 *
 *   FOCAL_PRESENTATION("panel", &style, .presented = shown) {
 *       ...the panel's content...
 *   }
 *
 * The body runs while the presentation shows: from `presented` until its
 * dismissal has moved out. Presenting takes focus for `focus_id` and cancels
 * the gesture in progress; dismissing gives focus back at once. The panel
 * and anchor slide in from `closed_offset` to the right and the scrim fades
 * with them; the clock starts when the first frame showing it is presented.
 * Nothing here knows about menus. */

#include "focal_ui.h"
#include "focal_transition.h"

struct Focal_PresentationFade {
    uint16_t open_ms, close_delay_ms, close_ms;
};

struct Focal_PresentationStyle {
    /* The scrim's opacity, and a sheet's scale and drop of the page under
     * it, at full presentation. */
    struct Focal_PushStyle push;
    Clay_Color scrim_color; /* drawn at the opacity motion gives it */
    const struct Focal_LayerShadow *shadow; /* the panel's, or 0 */
    uint16_t duration_ms; /* the popover spring's; 0: the navigation spring */
    int16_t z;            /* the scrim's; shadow, panel and anchor above it */
    uint8_t cubic_bezier;
    float bezier[4]; /* x1, y1, x2, y2; used when cubic_bezier is set */
    /* Optional: the layer pushed underneath fades out over `open_ms` as it
     * opens and back in over `close_ms`, `close_delay_ms` into a close; 1
     * again once the presentation leaves. */
    struct Focal_PresentationFade underneath_fade;
};

struct Focal_PresentationProps {
    uint8_t presented;
    /* Keep taps inside or outside the panel from dismissing it. The panel's
     * own controls and BACK policy still receive input. */
    uint8_t ignore_tap_dismiss;
    /* The panel and anchor float attached to element `attach_to` (0: the
     * declaring parent) with Clay's attach points, offsets and sizes. While
     * that element is not laid out, the panel is centered on the screen
     * without its anchor. */
    uint32_t attach_to;
    /* Use the layout's root as the attachment for screen-space placement. */
    uint8_t attach_to_root;
    Clay_FloatingAttachPoints attach;
    Clay_Vector2 panel_offset, anchor_offset;
    /* A panel height of 0 fits the content; that panel draws the shadow. */
    Clay_Dimensions panel_size, anchor_size;
    Clay_Padding panel_padding;
    Clay_Color panel_background;
    Clay_BorderElementConfig panel_border;
    /* The anchor arrow, laid out centered in the anchor's box; 0 for none. */
    Focal_LayerComponent anchor;
    const void *anchor_props;
    float closed_offset; /* how far right the panel and anchor sit dismissed */
    uint32_t underneath_id; /* the layer a sheet scales and drops, or 0 */
    uint32_t focus_id;      /* the content's focus target */
    /* A move in this direction dismisses (LEFT for a popover from the
     * right); 0xff for none. */
    uint8_t dismiss_direction;
    /* BACK, the dismissing move, or a tap on the scrim, the panel (outside
     * its content's own taps) or the anchor asks the app to dismiss (declare
     * `presented` 0). Completing the dismiss pan dispatches BACK through the
     * focused chain, so the app's BACK policy decides. */
    void (*on_dismiss)(void *context);
    /* The dismissal moved out: the content is no longer declared. */
    void (*on_dismissed)(void *context);
    void *context;
    uint8_t observation_kind;
};

enum Focal_PresentationPhase {
    FOCAL_PRESENTATION_HIDDEN,
    FOCAL_PRESENTATION_PRESENTING, /* moving in, or presented */
    FOCAL_PRESENTATION_TRACKING,   /* the dismiss pan follows a finger */
    FOCAL_PRESENTATION_DISMISSING, /* moving out */
};

/* Declarations: open returns nonzero while the presentation shows; then
 * the content follows and close ends it. Layout uses this pass's style and
 * props; input and motion retain only the values needed after the pass. Its
 * state lives in the toolkit's records under `id`. */
int Focal_Presentation_open(Clay_ElementId id,
                             const struct Focal_PresentationStyle *style,
                             const struct Focal_PresentationProps *props);
void Focal_Presentation_close(void);

#define FOCAL_PRESENTATION(name, style, ...) \
    for (int focal__pres = Focal_Presentation_open(FOCAL_ID(name), (style), \
             &(struct Focal_PresentationProps){__VA_ARGS__}); \
         focal__pres; focal__pres = (Focal_Presentation_close(), 0))

static inline uint32_t Focal_Presentation_scrimID(uint32_t id)
{
    return id;
}
static inline uint32_t Focal_Presentation_shadowID(uint32_t id)
{
    return Focal_childID(id, 1);
}
static inline uint32_t Focal_Presentation_panelID(uint32_t id)
{
    return Focal_childID(id, 2);
}
static inline uint32_t Focal_Presentation_anchorID(uint32_t id)
{
    return Focal_childID(id, 3);
}

/* Read the panel's declared bounds relative to its attachment, without
 * its presentation motion. Returns 0 before the presentation exists. */
int Focal_Presentation_panelBounds(uint32_t id,
                                      Clay_BoundingBox *bounds);

/* A dismissal in motion ends now (the page it covered is leaving): the
 * content leaves and the page underneath gets back its place and scale. */
void Focal_Presentation_settle(uint32_t id);

/* 1 while the presentation under scrim element id `id` is declared. */
int Focal_Presentation_declaredAt(uint32_t id);
/* The declared presentation's motion, for tests and tools; 0 before it is
 * declared. */
const struct Focal_Transition *Focal_Presentation_motion(uint32_t id);

#endif
