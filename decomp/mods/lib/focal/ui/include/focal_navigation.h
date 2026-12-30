#ifndef FOCAL_NAVIGATION_H
#define FOCAL_NAVIGATION_H

/* Navigation stack: UINavigationController's push, pop and back pan. The app
 * declares how deep the stack is and which page is on top, and declares
 * only that page's content; the stack keeps the pages underneath (their
 * layers and state, retained under other ids) and moves the pages, the
 * front page's shadow and the scrim between them. Nothing here knows about
 * menus.
 *
 *   FOCAL_NAVIGATION("navigation", &style, .depth = depth,
 *                    .page_key = key, .on_back = back, .context = app) {
 *       ...the top page's content...
 *   }
 *
 * A deeper declaration pushes: the live page is kept underneath and the new
 * one slides in from the trailing edge with the 500 ms navigation spring,
 * whose clock starts when the first frame showing it is presented. A
 * shallower one pops: the live page slides out above the page underneath,
 * which is live again with its state and focus. The same depth with another
 * key replaces the top page with a push. */

#include "focal_ui.h"
#include "focal_retained.h"
#include "focal_transition.h"

/* Pages kept underneath; deeper ones keep only the nearest. */
#define FOCAL_NAVIGATION_RETAINED 8u

enum Focal_NavigationKind {
    FOCAL_NAVIGATION_STACK, /* pages slide over each other */
    FOCAL_NAVIGATION_COVER, /* an immediate cover that hides retained pages */
};

struct Focal_NavigationStyle {
    struct Focal_PushStyle push;
    /* The front page's shadow while it moves, or 0. */
    const struct Focal_LayerShadow *shadow;
    /* The page layer's background, under the app's content. */
    Clay_Color page_background;
    /* Layers the pages underneath may hold together; retaining past it
     * disposes the deepest first. 0: no limit but the tree's. */
    uint16_t retained_layers;
    enum Focal_NavigationKind kind;
};

struct Focal_NavigationProps {
    uint32_t depth;    /* pages on the stack; the root counts 1 */
    uint32_t page_key; /* the top page; another key at the same depth replaces it */
    /* The back pan completed: the app pops one page (declares depth - 1). */
    void (*on_back)(void *context);
    void *context;
};

enum Focal_NavigationPhase {
    FOCAL_NAVIGATION_REST,
    FOCAL_NAVIGATION_PUSHING,   /* the live page slides in */
    FOCAL_NAVIGATION_POPPING,   /* the leaving page slides out */
    FOCAL_NAVIGATION_TRACKING,  /* the back pan follows a finger */
    FOCAL_NAVIGATION_RETURNING, /* a released back pan springs back in */
    FOCAL_NAVIGATION_BACKING,   /* a released back pan slides out; the pop follows */
};

/* Declarations; the top page's content goes between them. The container's
 * layout grows to its parent. `style` and `props` are copied. */
int Focal_Navigation_open(Clay_ElementId id, const struct Focal_NavigationStyle *style,
                          const struct Focal_NavigationProps *props);
void Focal_Navigation_close(void);

#define FOCAL_NAVIGATION(name, style, ...) \
    for (int focal__nav = Focal_Navigation_open(FOCAL_ID(name), (style), \
             &(struct Focal_NavigationProps){__VA_ARGS__}); \
         focal__nav; focal__nav = (Focal_Navigation_close(), 0))

/* Queries use the id passed to the declaration's `name` argument. */
uint32_t Focal_Navigation_pageID(uint32_t id);
uint32_t Focal_Navigation_scrimID(uint32_t id);
uint32_t Focal_Navigation_shadowID(uint32_t id);
uint32_t Focal_Navigation_depth(uint32_t id);
uint32_t Focal_Navigation_containerID(uint32_t id);
enum Focal_NavigationPhase Focal_Navigation_phase(uint32_t id);
const struct Focal_Transition *Focal_Navigation_motion(uint32_t id);
uint32_t Focal_Navigation_leavingID(uint32_t id);
uint32_t Focal_Navigation_retainedID(uint32_t id, unsigned int slot);
unsigned int Focal_Navigation_retainedLayers(uint32_t id, unsigned int slot);

/* A pop is moving (BACK during it is ignored, as UIKit does). */
int Focal_Navigation_popping(uint32_t id);

/* The back pan: an edge pan from the live page's leading edge and a
 * horizontal pan elsewhere on it (Focal_TransitionPan_receives), attached
 * while a page is underneath. A push cancels the gesture in progress. */

#endif
