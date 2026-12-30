#ifndef FOCAL_PREVIEW_H
#define FOCAL_PREVIEW_H

/* A documented component sample, compiled only into the SDK docs build.
 *
 *   #if FOCAL_PREVIEWS
 *   #include "focal_preview.h"
 *
 *   FOCAL_PREVIEW("Grouped rows", .description = "Rows in a rounded card") {
 *       FOCAL_THEME(&Focal_Theme_x100vi) {
 *           FOCAL_GROUP("rows") { ... }
 *       }
 *   }
 *   #endif
 *
 * The body is an ordinary component; `props` is its `const void *`. The
 * docs builder compiles the enclosing source with FOCAL_PREVIEWS defined and
 * renders this function at `width` by `height` (720 by 480 by default). A
 * preview inside a component's source belongs to that component; set
 * `.component` when the source name differs. */

struct Focal_PreviewInfo {
    const char *title;
    const char *description;
    const char *component;
    unsigned short width, height;
    /* SDK-only Clay capacity for a preview that lays out more than the
     * camera's default. Zero exercises the normal runtime limits. */
    unsigned short layout_capacity;
    /* The browser page draws a photograph under the preview, so glass has a
     * picture to show through. */
    unsigned char photo;
    /* Optional repository-relative artwork used in place of the default photo. */
    const char *backdrop;
    /* Semantic browser backdrop used for matched upstream comparisons. */
    const char *backdrop_kind;
    /* Space-separated action IDs consumed by Focal_Preview_nextAction during layout. */
    const char *actions;
};

/* Use the host's selected appearance, or the example's initial appearance
 * when rendering a standalone preview. */
#ifdef FOCAL_PREVIEW_COLOR_SCHEME
int Focal_Preview_dark(int initial_dark);
float Focal_Preview_mergeDistance(float example);
#else
static inline int Focal_Preview_dark(int initial_dark) { return initial_dark; }
#endif

#define FOCAL_PREVIEW_JOIN_(left, right) left##right
#define FOCAL_PREVIEW_JOIN(left, right) FOCAL_PREVIEW_JOIN_(left, right)

#if defined(FOCAL_PREVIEWS)
#ifdef FOCAL_PREVIEW_ACTION_TARGETS
#include "../preview/sdk_actions.h"
#else
static inline const char *Focal_Preview_nextAction(void) { return 0; }
#endif
#define FOCAL_PREVIEW(title_, ...) \
    FOCAL_PREVIEW_LINE(title_, __LINE__, __VA_ARGS__)
#define FOCAL_PREVIEW_LINE(title_, line, ...) \
    static const struct Focal_PreviewInfo \
        FOCAL_PREVIEW_JOIN(focal_preview_info_, line) = \
            {.title = title_, __VA_ARGS__}; \
    static void FOCAL_PREVIEW_JOIN(focal_preview_line_, line)(const void *props)
#else
#define FOCAL_PREVIEW(title_, ...) \
    __attribute__((unused)) static void \
        FOCAL_PREVIEW_JOIN(focal_preview_disabled_, __LINE__)(const void *props)
#endif

#endif
