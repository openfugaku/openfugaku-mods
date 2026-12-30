/* Registry shared by the X-Processor Pro and X-Processor 4 screen-overlay libraries: the passive
 * overlays, the foreground painter and the pass that runs them (contract:
 * lib/menu/include/x70_screen_overlay.h; bodies: ../README.md). Each body's overlay.c decides
 * when a pass happens and what surface the painters draw into. */
#include "x70mod.h"
#include "x70_screen_overlay.h"
#include "include/fm_screen_frames.h"
#include "registry.h"

#ifndef READ
#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))
#endif

typedef void (*screen_draw_fn)(void);
X70_SHARED static screen_draw_fn screen_overlays[X70_SCREEN_OVERLAYS];
X70_SHARED static screen_draw_fn foreground_overlays[X70_FOREGROUND_OVERLAYS];
X70_SHARED static int (*foreground_visible[X70_FOREGROUND_OVERLAYS])(void);
X70_SHARED static unsigned int screen_features[X70_SCREEN_OVERLAYS], foreground_features[X70_FOREGROUND_OVERLAYS];
static unsigned int foreground_drawing;
X70_SHARED static void (*frame_observer)(int);
/* Debug: passes run, passes with a foreground painter drawn. */
volatile unsigned int x70_screen_overlay_passes[2];

extern void x70_screen_cache_begin(void) __attribute__((weak));
extern void x70_screen_cache_end(void) __attribute__((weak));

static unsigned int visible_foregrounds(void)
{
    unsigned int i, visible = 0;
    int (*is_visible)(void);
    for (i = 0; i < X70_FOREGROUND_OVERLAYS; i++) {
        is_visible = READ(foreground_visible[i]);
        if (READ(foreground_overlays[i]) && is_visible && !x70_screen_overlay_hidden(READ(foreground_features[i])) && is_visible())
            visible |= 1u << i;
    }
    return visible;
}

int x70_menu_foreground_is_drawing(void) { return foreground_drawing != 0; }
int FM_ScreenOverlay_foregroundVisible(void) { return visible_foregrounds() != 0; }
/* Host scene qualification observes visibility even when no image code calls it. */
X70_TOOL_ENTRY(FM_ScreenOverlay_foregroundVisible);

int x70_screen_overlay_register_foreground_feature(void (*draw)(void), int (*visible)(void), unsigned int feature)
{
    unsigned int i;
    if (!draw || !visible) return -22;
    for (i = 0; i < X70_FOREGROUND_OVERLAYS; i++) {
        if (READ(foreground_overlays[i]) == draw) {
            /* Registering the same painter again refreshes its visibility. */
            WRITE(foreground_visible[i], visible);
            return 0;
        }
        if (!READ(foreground_overlays[i])) {
            WRITE(foreground_visible[i], visible);
            WRITE(foreground_features[i], feature);
            WRITE(foreground_overlays[i], draw);
            return 0;
        }
    }
    return -28;
}

int x70_screen_overlay_register_feature(void (*draw)(void), unsigned int feature)
{
    unsigned int i;
    if (!draw) return -1;
    for (i = 0; i < X70_SCREEN_OVERLAYS; i++) {
        if (READ(screen_overlays[i]) == draw) return 0;
        if (!READ(screen_overlays[i])) {
            WRITE(screen_features[i], feature);
            WRITE(screen_overlays[i], draw);
            return 0;
        }
    }
    return -1;
}

int FM_ScreenFrames_observe(void (*observer)(int finished))
{
    if (READ(frame_observer) && READ(frame_observer) != observer) return -28;
    WRITE(frame_observer, observer);
    return 0;
}

void x70_screen_overlay_run(void)
{
    unsigned int i, visible = visible_foregrounds();
    screen_draw_fn draw;
    void (*observer)(int) = READ(frame_observer);
    if (observer) observer(0);
    ++x70_screen_overlay_passes[0];
    if (x70_screen_cache_begin) x70_screen_cache_begin();
    if (!visible)
        for (i = 0; i < X70_SCREEN_OVERLAYS && (draw = READ(screen_overlays[i])); i++)
            if (!x70_screen_overlay_hidden(READ(screen_features[i]))) draw();
    if (visible) {
        ++x70_screen_overlay_passes[1];
        foreground_drawing = 1;
        for (i = 0; i < X70_FOREGROUND_OVERLAYS && (draw = READ(foreground_overlays[i])); i++)
            if (visible & (1u << i)) draw();
        foreground_drawing = 0;
    }
    if (x70_screen_cache_end) x70_screen_cache_end();
    if (observer) observer(1);
}

int x70_screen_overlay_register_foreground(void (*draw)(void), int (*visible)(void))
{ return x70_screen_overlay_register_foreground_feature(draw, visible, 0); }
int x70_screen_overlay_register(void (*draw)(void))
{ return x70_screen_overlay_register_feature(draw, 0); }
