#ifndef FM_FOCAL_HOST_LIMITS_H
#define FM_FOCAL_HOST_LIMITS_H

/* The display host's toolkit capacities: Clay elements one pass may declare,
 * display-list items and their text bytes. Host previews use these limits
 * by default, so a screen that overflows the camera's pass fails there too.
 * Menu pages, popups and editors in all 35 languages peak at 100 elements;
 * FUJIMOD SET-UP's first screen,
 * a scroll view of every group, needs about 300. The X-T20 tab pages lay out
 * every row of the open tab (up to 32) so the viewport can scroll without a
 * relayout; with all mods the first tab has 23 rows and needs more than 384.
 * Past the limit Clay drops elements and reports an unbalanced layout.
 *
 * A generation with less mod memory sets smaller capacities in its private
 * header (target/fm_focal_host_compile.h); the toolkit state and the layout
 * arena follow them. */
#define FM_FOCAL_DEFAULT_ELEMENTS 640u
#define FM_FOCAL_DEFAULT_ITEMS 4608u
#define FM_FOCAL_DEFAULT_TEXT_BYTES 16384u

/* SDK workloads can explicitly declare a larger layout. The camera keeps
 * the default limits. Scale the display-list arena with the preview's Clay
 * budget so text and draw commands for those elements still fit. */
#if defined(__EMSCRIPTEN__) && defined(FOCAL_PREVIEW_LAYOUT_CAPACITY)
#define FM_FOCAL_ELEMENTS FOCAL_PREVIEW_LAYOUT_CAPACITY
#define FM_FOCAL_ITEMS \
    (FM_FOCAL_DEFAULT_ITEMS * FM_FOCAL_ELEMENTS / FM_FOCAL_DEFAULT_ELEMENTS)
#define FM_FOCAL_TEXT_BYTES \
    (FM_FOCAL_DEFAULT_TEXT_BYTES * FM_FOCAL_ELEMENTS / FM_FOCAL_DEFAULT_ELEMENTS)
#else
#ifndef FM_FOCAL_ELEMENTS
#define FM_FOCAL_ELEMENTS FM_FOCAL_DEFAULT_ELEMENTS
#endif
#ifndef FM_FOCAL_ITEMS
#define FM_FOCAL_ITEMS FM_FOCAL_DEFAULT_ITEMS
#endif
#ifndef FM_FOCAL_TEXT_BYTES
#define FM_FOCAL_TEXT_BYTES FM_FOCAL_DEFAULT_TEXT_BYTES
#endif
#endif

/* Layers of the host's tree, which the navigation stack's saved layer table
 * matches. */
#define FM_FOCAL_LAYERS 192u

/* The renderer's glyph and vector preparation stacks. */
#define FM_FOCAL_RENDER_STACK_BYTES 28672u

/* The stacks the frame step and key dispatch (host) and the warm present
 * (input) run on. Layout nests passes and components whose frames take 2 to
 * 6 KB each: X-E2S 1.11's FUNCTION (Fn) SETTING pages reach 26,992 bytes and
 * its menu after boot 25,592 (emulator, every focalized-ui walkthrough), so
 * the host stack holds half as much again. The input stack peaks at 156. */
#define FM_FOCAL_HOST_STACK_BYTES 40960u
#define FM_FOCAL_INPUT_STACK_BYTES 4096u

#endif
